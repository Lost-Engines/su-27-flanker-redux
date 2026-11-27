#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "audio/mission_audio.h"
#include "dos_demo_trajectory.h"
#include "platform/opengl_scene.h"
#include "platform/settings.h"
#include "render/flight_view.h"
#include "resources/recording.h"

namespace {
// The DOS capture supplies one timing entry per VGA refresh, at 9801/140 Hz.
constexpr int refresh_numerator{9801}, refresh_denominator{140}, sample_rate{11025};

struct capture_options {
  flanker::point2s size{640, 480};
  int fragment_multiplier{flanker::default_damage_fragment_multiplier};
  char const *audio_file{};
  bool complete{};
};
capture_options options(int argc, char const *const *argv) {
  capture_options result;
  for(int i{3}; i < argc; ++i) {
    std::string_view const arg{argv[i]};
    if(arg == "--complete") {
      result.complete = true;
    } else if(arg == "--damage-fragment-multiplier" && i + 1 < argc) {
      result.fragment_multiplier = flanker::parse_damage_fragment_multiplier(argv[++i]);
    } else if(arg == "--resolution" && i + 1 < argc) {
      auto const size{flanker::parse_resolution(argv[++i])};
      if(!size) {
        throw std::invalid_argument{"capture needs an explicit WIDTHxHEIGHT"};
      }
      result.size = *size;
    } else if(arg == "--audio-u8" && i + 1 < argc) {
      result.audio_file = argv[++i];
    } else {
      throw std::invalid_argument{"unknown or incomplete capture option: " + std::string{arg}};
    }
  }
  return result;
}

struct capture_gl {
  flanker::glfw_runtime glfw;
  static GLFWwindow *create_context() {
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    auto *const context{glfwCreateWindow(64, 64, "Redux capture", nullptr, nullptr)};
    if(!context) {
      throw std::runtime_error{"cannot create the OpenGL capture context"};
    }
    glfwMakeContextCurrent(context);
    return context;
  }
  std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> context{create_context(), glfwDestroyWindow};
  flanker::opengl_scene scene;
};

class capture_audio {
public:
  capture_audio(char const *path, flanker::game_data const &data, int sound)
    : output{path, std::ios::binary | std::ios::out}, mixer{data, sound} {
    output.exceptions(std::ios::badbit | std::ios::failbit);
  }
  void frame(flanker::simulation::mission_runtime &run, std::span<flanker::simulation::runtime_event const> events) {
    mixer.update(run.presentation_state(), events, false);
    phase += sample_rate * refresh_denominator;
    auto const count{phase / refresh_numerator};
    phase %= refresh_numerator;
    std::array<uint8_t, (sample_rate * refresh_denominator + refresh_numerator - 1) / refresh_numerator> buffer;
    mixer.render(std::span{buffer}.first(static_cast<size_t>(count)));
    output.write(reinterpret_cast<char const *>(buffer.data()), count);
  }
  void finish() { output.close(); }
private:
  std::ofstream output;
  flanker::audio::mission_audio mixer;
  int phase{refresh_numerator / 2};
};
}

int main(int const argc, char const *const *const argv) {
  try {
    if(argc < 3) {
      throw std::invalid_argument{"usage: flanker_render_dos_demo ASSETS FRAME_STEPS.txt [--resolution WIDTHxHEIGHT] [--damage-fragment-multiplier N] [--audio-u8 FILE] [--complete] | ASSETS --print-settings | ASSETS --print-detail-distance"};
    }
    // Showcase captures use the same defaults as a fresh game installation.
    flanker::game_settings const settings;
    auto const capture{options(argc, argv)};
    auto const graphics{std::format("{}, {}x detail distance, mirrors {}, scenery detail {}, {}x damage fragments",
      settings.smooth ? "Smooth OpenGL" : "Flat software", settings.detail_distance, settings.mirrors ? "on" : "off", settings.detail, capture.fragment_multiplier)};
    if(argc == 3 && std::string_view{argv[2]} == "--print-detail-distance") {
      std::cout << settings.detail_distance << "x\n";
      return EXIT_SUCCESS;
    }
    if(std::string_view{argv[2]} == "--print-settings") {
      std::cout << graphics << '\n';
      return EXIT_SUCCESS;
    }
    std::ifstream steps{argv[2]};
    if(!steps) {
      throw std::runtime_error{"cannot open DOS frame timing file"};
    }
#ifdef _WIN32
    if(_setmode(_fileno(stdout), _O_BINARY) == -1) {
      throw std::runtime_error{"cannot open binary frame output"};
    }
#endif
    flanker::game_data data{argv[1], false, settings.smooth};
    data.select_terrain(true, settings.smooth, true);
    flanker::flight_view view{data};
    view.detail_distance = settings.detail_distance;
    auto const demo{flanker::load_dos_demo(argv[1])};
    int64_t const end_tick{flanker::decode_recording(demo.recording).end_tick};
    flanker::simulation::mission_runtime run{data, demo, true, static_cast<uint8_t>(settings.detail), {}, capture.fragment_multiplier};
    run.presentation_state().put<uint8_t>(0x4645d0, settings.mirrors ? 3 : 0);
    flanker::framebuffer frame{capture.size[0], capture.size[1]};
    std::optional<capture_gl> gl;
    if(settings.smooth) {
      frame.backend = &gl.emplace().scene;
    }
    std::optional<capture_audio> audio;
    if(capture.audio_file) {
      audio.emplace(capture.audio_file, data, settings.sound);
    }
    std::vector<uint32_t> rgba;
    uint64_t trajectory{flanker::dos_demo_reference::initial_hash};
    flanker::dos_demo_reference::sample_player(run, trajectory);
    std::cerr << std::format("Recording Redux at {}x{}, {}\n", frame.width, frame.height, graphics);
    int current{0};
    int previous{-1};
    while(steps >> std::ws && !steps.eof()) {
      int clock{};
      if(!(steps >> clock) || clock < 0 || clock > end_tick * 8 || clock < previous) {
        throw std::runtime_error{"DOS frame timings must be ordered substeps within the recording"};
      }
      // Redux advances the mission tick on the first of its eight substeps.
      int const wanted{std::max(0, clock - 7)};
      bool const draw_frame{rgba.empty() || current < wanted};
      while(current < wanted) {
        auto const tick{run.ticks()};
        run.step();
        ++current;
        if(run.ticks() != tick) {
          flanker::dos_demo_reference::sample_player(run, trajectory);
        }
      }
      auto const events{run.take_events()};
      for(auto const &event : events) {
        view.event(event);
      }
      if(audio) {
        audio->frame(run, events);
      }
      if(draw_frame) {
        view.draw(frame, run);
        frame.rgba(view.palette(), rgba);
      }
      if(std::fwrite(rgba.data(), sizeof(uint32_t), rgba.size(), stdout) != rgba.size()) {
        throw std::runtime_error{"could not write a video frame"};
      }
      previous = clock;
    }
    if(steps.bad() || previous < 0) {
      throw std::runtime_error{"could not read frame timings"};
    }
    if(capture.complete && run.ticks() != end_tick) {
      throw std::runtime_error{"frame timings ended before the recording"};
    }
    if(run.ticks() == end_tick && trajectory != flanker::dos_demo_reference::complete_trajectory) {
      throw std::runtime_error{"player trajectory differs from the DOS recording"};
    }
    if(std::fflush(stdout) != 0) {
      throw std::runtime_error{"could not flush video frames"};
    }
    if(audio) {
      audio->finish();
    }
    std::cerr << run.ticks() + 1 << " mission states, player trajectory " << std::hex << trajectory << '\n';
    return EXIT_SUCCESS;
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
