#include <cstdlib>
#include <iostream>
#include "render/flight_view.h"

int main(int argc, char **argv) {
  using flanker::decode_mission;
  using flanker::flight_camera;
  using flanker::flight_view;
  using flanker::format_error;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::read_file;
  try {
    if(argc < 5 || argc > 10) {
      throw std::invalid_argument{"usage: flanker_render_mission ASSETS MISSION TICKS OUTPUT.ppm [CAMERA [COMBAT_MODE [MIRRORS [HEAD_X [HEAD_Y]]]]]"};
    }
    game_data const data{argv[1]};
    auto const mission{decode_mission(read_file(argv[2]))};
    flanker::simulation::mission_runtime runtime{data, mission};
    flight_view view{data};
    int const ticks{std::stoi(argv[3])};
    int const camera{argc > 5 ? std::stoi(argv[5]) : 0};
    int const mode{argc > 6 ? std::stoi(argv[6]) : 0};
    if(ticks < 1 || ticks > 100000 || camera < 0 || camera > 8 || mode < 0 || mode > 5) {
      throw std::invalid_argument{"invalid capture tick, camera or combat mode"};
    }
    view.select(static_cast<flight_camera>(camera));
    if(mode) {
      runtime.presentation_state().put(0x481d2c, mode);
      runtime.command(64);
    }
    framebuffer target;
    size_t actors{0};
    size_t effects{0};
    size_t placements{0};
    for(int tick{0}; tick < ticks; ++tick) {
      try {
        for(int i{0}; i < 8; ++i) {
          runtime.step();
        }
        if(tick % 4 == 0 || tick == ticks - 1) {
          auto const scene{runtime.scene()};
          actors = std::max(actors, scene.actors.size());
          effects = std::max(effects, scene.late.size());
          placements = std::max(placements, scene.placements.size());
          view.draw(target, runtime);
        }
        runtime.take_events();
      } catch(std::exception const &error) {
        throw format_error{"tick " + std::to_string(tick) + ": " + error.what()};
      }
    }
    if(argc > 7) {
      runtime.presentation_state().put<uint8_t>(0x4645d0, std::stoi(argv[7]) ? 3 : 0);
    }
    for(int axis{0}; axis < 2; ++axis) {
      int const n{argc > 8 + axis ? std::stoi(argv[8 + axis]) : 0};
      if(n < -8 || n > 8) {
        throw std::invalid_argument{"head steps must be -8 through 8"};
      }
      for(int j{0}; j < std::abs(n); ++j) {
        runtime.key(static_cast<uint32_t>(axis ? (n > 0 ? 0x48 : 0x50) : (n > 0 ? 0x4d : 0x4b)));
      }
    }
    view.draw(target, runtime);
    target.save_ppm(argv[4], view.palette());
    auto const p{runtime.telemetry()};
    std::cout << "tick " << runtime.ticks() << ", speed " << p.speed << ", altitude " << p.altitude_metres << " m; scene maxima " << actors << " actors, " << effects << " effects, " << placements << " changed cells\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
