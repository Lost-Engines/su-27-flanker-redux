#include <cstdlib>
#include <iostream>
#include "render/flight_view.h"

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 5 && argc != 7 && argc != 8 && argc != 9) {
      throw std::invalid_argument{"usage: flanker_render_flight ASSETS MISSION TICKS OUTPUT.ppm [HEAD_X_STEPS HEAD_Y_STEPS [NAVIGATION_MODE [CAMERA]]]"};
    }
    flanker::game_data const data{argv[1]};
    auto const mission{flanker::decode_mission(flanker::read_file(argv[2]))};
    flanker::flight::player player{data, mission};
    flanker::flight_view view{data};
    int const ticks{std::stoi(argv[3])};
    if(ticks < 1 || ticks > 100000) {
      throw std::invalid_argument{"ticks must be 1 through 100000"};
    }
    int const navigation{argc >= 8 ? std::stoi(argv[7]) : 0};
    if(navigation < 0 || navigation > 3) {
      throw std::invalid_argument{"navigation mode must be 0 through 3"};
    }
    int const camera{argc >= 9 ? std::stoi(argv[8]) : 0};
    if(camera < 0 || camera > 3) {
      throw std::invalid_argument{"camera must be 0 cockpit, 1 outside, 2 tower or 3 chase"};
    }
    view.select(static_cast<flanker::flight_camera>(camera));
    flanker::framebuffer target;
    for(int tick{0}; tick < ticks; ++tick) {
      if(tick < navigation) {
        player.action(flanker::flight::player_action::navigation_mode);
      }
      player.main_tick();
      for(int i{0}; i < 8; ++i) {
        player.movement_step();
      }
      if(camera && tick % 4 == 0) {
        view.draw(target, player.telemetry(), player.ticks());
      }
    }
    if(argc >= 7) {
      view.look(std::stoi(argv[5]), std::stoi(argv[6]));
    }
    view.draw(target, player.telemetry(), player.ticks());
    target.save_ppm(argv[4], view.palette());
    std::filesystem::path raw{argv[4]};
    raw.replace_extension("raw");
    target.save_indices(raw);
    auto const p{player.telemetry()};
    std::cout << "tick " << player.ticks() << ", speed " << p.speed << ", altitude " << p.altitude_metres << " metres\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
