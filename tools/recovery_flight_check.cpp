#include <cstdlib>
#include <iostream>
#include "simulation/mission_runtime.h"

int main(int argc, char **argv) {
  using flanker::decode_mission;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_recovery_flight_check ASSETS MISSION"};
    }
    game_data data{argv[1]};
    auto scenario{decode_mission(read_file(argv[2]))};
    scenario.header[14] |= 4;
    flanker::simulation::mission_runtime live{data, scenario};
    auto const advance{[&](int ticks){
      for(int i{0}; i < ticks * 8; ++i) {
        live.step();
      }
      live.take_events();
    }};
    advance(256);
    if(!live.player_present() || live.can_recover()) {
      throw format_error{"unexpected recovery availability before ejection"};
    }
    live.key(0x1d);
    live.key(0x12);
    live.key(0x92);
    live.key(0x9d);
    advance(8);
    if(!live.can_recover()) {
      throw format_error{"recovery was not enabled after ejection"};
    }
    live.recover();
    advance(8);
    if(live.can_save_recording()) {
      throw format_error{"recovery incorrectly offered an incomplete flight recording"};
    }
    if(live.world().get(0x481dd3) <= 0 || (live.world().get<uint16_t>(0x463820) & 32768) || !(live.world().get<uint32_t>(0x481dd7) & 0x8000)) {
      throw format_error{"replacement player did not become active"};
    }
    advance(256);
    flanker::simulation::mission_runtime loaded{data, live.saved_mission()};
    for(int i{0}; i < 64 * 8; ++i) {
      loaded.step();
    }
    if(!loaded.player_present()) {
      throw format_error{"saved recovered aircraft was lost"};
    }
    std::cout << "Ejection, recovery, continued flight, save and reload passed\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
