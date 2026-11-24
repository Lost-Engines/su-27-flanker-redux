#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "dos_demo_trajectory.h"
#include "render/flight_view.h"
#include "resources/recording.h"

int main(int const argc, char const *const *const argv) {
  try {
    bool const require_complete{argc == 4 && std::string_view{argv[3]} == "--complete"};
    if(argc != 3 && !require_complete) {
      throw std::invalid_argument{"usage: flanker_render_dos_demo ASSETS FRAME_STEPS.txt [--complete] | ASSETS --print-detail-distance"};
    }
    flanker::game_data data{argv[1]};
    data.select_terrain(true, false, true);
    flanker::flight_view view{data};
    if(argc == 3 && std::string_view{argv[2]} == "--print-detail-distance") {
      std::cout << view.detail_distance << "x\n";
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
    auto const demo{flanker::load_dos_demo(argv[1])};
    int64_t const end_tick{flanker::decode_recording(demo.recording).end_tick};
    flanker::simulation::mission_runtime run{data, demo, true};
    flanker::framebuffer frame{640, 480};
    std::vector<uint32_t> rgba;
    uint64_t trajectory{flanker::dos_demo_reference::initial_hash};
    flanker::dos_demo_reference::sample_player(run, trajectory);
    std::cerr << "Recording Redux at " << view.detail_distance << "x detail distance\n";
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
        for(auto const &event : run.take_events()) {
          view.event(event);
        }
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
    if(require_complete && run.ticks() != end_tick) {
      throw std::runtime_error{"frame timings ended before the recording"};
    }
    if(run.ticks() == end_tick && trajectory != flanker::dos_demo_reference::complete_trajectory) {
      throw std::runtime_error{"player trajectory differs from the DOS recording"};
    }
    if(std::fflush(stdout) != 0) {
      throw std::runtime_error{"could not flush video frames"};
    }
    std::cerr << run.ticks() + 1 << " mission states, player trajectory " << std::hex << trajectory << '\n';
    return EXIT_SUCCESS;
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
