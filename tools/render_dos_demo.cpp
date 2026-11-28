#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "audio/mission_audio.h"
#include "demo_trajectory.h"
#include "platform/command_line.h"
#include "platform/opengl_scene.h"
#include "platform/settings.h"
#include "render/flight_view.h"
#include "resources/recording.h"

namespace {
constexpr int sample_rate{11025};
struct frame_rate {
  int numerator, denominator;
};
// DOS timings come from the captured VGA refresh. The Windows game advances
// at 16 Hz; four Redux frames per tick preserve its interpolation and duration.
constexpr frame_rate dos_refresh{9801, 140}, windows_refresh{64, 1};

struct capture_options {
  std::string assets;
  std::string steps_file;
  std::optional<std::string> audio_file;
  flanker::point2s size{640, 480};
  int fragment_multiplier{flanker::default_damage_fragment_multiplier};
  bool complete{};
  bool windows{};
  bool print_settings{};
  bool print_distance{};
  bool help{};
};

capture_options options(int argc, char const *const *argv) {
  capture_options capture;
  boost::program_options::options_description cli{"Options", 100};
  cli.add_options()
    ("help", boost::program_options::bool_switch(&capture.help), "Show these options")
    ("resolution", boost::program_options::value<std::string>()->value_name("WIDTHxHEIGHT")->notifier([&](std::string const &value){
      auto const size{flanker::parse_resolution(value)};
      if(!size) throw std::invalid_argument{"capture needs an explicit WIDTHxHEIGHT"};
      capture.size = *size;
    }), "Output frame size in pixels (default 640x480)")
    ("audio-u8", boost::program_options::value<std::string>()->value_name("FILE")->notifier([&](std::string const &file){capture.audio_file = file;}),
      "Write unsigned 8-bit mono audio to FILE")
    ("demo-win", boost::program_options::bool_switch(&capture.windows), "Render the complete October Windows demo at 64 fps")
    ("complete", boost::program_options::bool_switch(&capture.complete), "Require timings through the end of the demo")
    ("print-settings", boost::program_options::bool_switch(&capture.print_settings), "Print capture settings and exit")
    ("print-detail-distance", boost::program_options::bool_switch(&capture.print_distance), "Print the detail distance and exit");
  flanker::add_damage_fragment_option(cli, capture.fragment_multiplier);
  boost::program_options::options_description inputs;
  inputs.add_options()
    ("assets", boost::program_options::value<std::string>(&capture.assets), "Bundled game resources")
    ("timings", boost::program_options::value<std::string>(&capture.steps_file), "DOS frame timings");
  boost::program_options::options_description all;
  all.add(cli).add(inputs);
  boost::program_options::positional_options_description positional;
  positional.add("assets", 1).add("timings", 1);
  flanker::parse_command_line(argc, argv, all, positional);
  if(capture.help) {
    std::cout << "flanker_render_dos_demo ASSETS FRAME_STEPS.txt [options]\n"
      << "flanker_render_dos_demo ASSETS --demo-win [options]\n"
      << "flanker_render_dos_demo ASSETS --print-settings | --print-detail-distance\n" << cli;
  } else if((capture.print_settings && capture.print_distance) ||
      (!capture.steps_file.empty() && (capture.print_settings || capture.print_distance))) {
    throw std::invalid_argument{"choose a timings file, --print-settings or --print-detail-distance"};
  } else if(capture.windows && !capture.steps_file.empty()) {
    throw std::invalid_argument{"the Windows demo uses its native mission clock and takes no DOS timings file"};
  } else if(capture.assets.empty() || (!capture.windows && capture.steps_file.empty() && !capture.print_settings && !capture.print_distance)) {
    throw std::invalid_argument{"supply ASSETS and a frame timing file or a settings query (see --help)"};
  }
  return capture;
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
  capture_audio(std::string const &path, flanker::game_data const &data, int sound, frame_rate refresh)
    : output{path, std::ios::binary | std::ios::out}, mixer{data, sound}, refresh{refresh},
      phase{refresh.numerator / 2}, buffer(static_cast<size_t>((sample_rate * refresh.denominator + refresh.numerator - 1) / refresh.numerator)) {
    output.exceptions(std::ios::badbit | std::ios::failbit);
  }
  void frame(flanker::simulation::mission_runtime &run, std::span<flanker::simulation::runtime_event const> events) {
    mixer.update(run.presentation_state(), events, false);
    phase += sample_rate * refresh.denominator;
    auto const count{phase / refresh.numerator};
    phase %= refresh.numerator;
    mixer.render(std::span{buffer}.first(static_cast<size_t>(count)));
    output.write(reinterpret_cast<char const *>(buffer.data()), count);
  }
  void finish() { output.close(); }
private:
  std::ofstream output;
  flanker::audio::mission_audio mixer;
  frame_rate refresh;
  int phase;
  std::vector<uint8_t> buffer;
};
}

int main(int const argc, char const *const *const argv) {
  try {
    // Showcase captures use the same defaults as a fresh game installation.
    flanker::game_settings const settings;
    auto const capture{options(argc, argv)};
    if(capture.help) return EXIT_SUCCESS;
    auto const graphics{std::format("{}, {}x detail distance, mirrors {}, scenery detail {}, {}x damage fragments",
      settings.smooth ? "Smooth OpenGL" : "Flat software", settings.detail_distance, settings.mirrors ? "on" : "off", settings.detail, capture.fragment_multiplier)};
    if(capture.print_distance) {
      std::cout << settings.detail_distance << "x\n";
      return EXIT_SUCCESS;
    }
    if(capture.print_settings) {
      std::cout << graphics << '\n';
      return EXIT_SUCCESS;
    }
    std::ifstream steps;
    if(!capture.windows) {
      steps.open(capture.steps_file);
      if(!steps) throw std::runtime_error{"cannot open DOS frame timing file"};
    }
#ifdef _WIN32
    if(_setmode(_fileno(stdout), _O_BINARY) == -1) {
      throw std::runtime_error{"cannot open binary frame output"};
    }
#endif
    flanker::game_data data{capture.assets, false, settings.smooth};
    auto const edition{capture.windows ? flanker::demo_edition::windows : flanker::demo_edition::dos};
    data.select_terrain(true, settings.smooth, edition);
    flanker::flight_view view{data};
    view.detail_distance = settings.detail_distance;
    auto const demo{flanker::load_demo(capture.assets, edition)};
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
      audio.emplace(*capture.audio_file, data, settings.sound, capture.windows ? windows_refresh : dos_refresh);
    }
    std::vector<uint32_t> rgba;
    uint64_t trajectory{flanker::demo_reference::initial_hash};
    flanker::demo_reference::sample_player(run, trajectory);
    std::cerr << std::format("Recording Redux at {}x{}, {}\n", frame.width, frame.height, graphics);
    int current{0};
    int previous{-1};
    int frames{0};
    for(;;) {
      int clock{};
      if(capture.windows) {
        constexpr int frames_per_tick{windows_refresh.numerator / 16};
        if(frames >= (end_tick + 1) * frames_per_tick) break;
        clock = std::min<int>(frames * (8 / frames_per_tick), static_cast<int>(end_tick * 8));
      } else {
        if(!(steps >> std::ws) || steps.eof()) break;
        if(!(steps >> clock) || clock < 0 || clock > end_tick * 8 || clock < previous) {
          throw std::runtime_error{"DOS frame timings must be ordered substeps within the recording"};
        }
      }
      ++frames;
      // Redux advances the mission tick on the first of its eight substeps.
      int const wanted{std::max(0, clock - 7)};
      bool const draw_frame{rgba.empty() || current < wanted};
      while(current < wanted) {
        auto const tick{run.ticks()};
        run.step();
        ++current;
        if(run.ticks() != tick) {
          flanker::demo_reference::sample_player(run, trajectory);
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
    if((capture.complete || capture.windows) && run.ticks() != end_tick) {
      throw std::runtime_error{"frame timings ended before the recording"};
    }
    auto const expected{capture.windows ? flanker::demo_reference::windows_trajectory : flanker::demo_reference::dos_trajectory};
    if(run.ticks() == end_tick && trajectory != expected) {
      throw std::runtime_error{"player trajectory differs from the original recording"};
    }
    if(std::fflush(stdout) != 0) {
      throw std::runtime_error{"could not flush video frames"};
    }
    if(audio) {
      audio->finish();
    }
    std::cerr << frames << " frames, " << run.ticks() + 1 << " mission states";
    std::cerr << ", player trajectory " << std::hex << trajectory;
    std::cerr << '\n';
    return EXIT_SUCCESS;
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
