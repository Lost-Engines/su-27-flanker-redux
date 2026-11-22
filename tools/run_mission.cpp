#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/mission_runtime.h"

int main(int argc, char **argv) {
  try {
    if(argc < 3 || argc > 5) {
      std::cerr << "Usage: flanker_run_mission ASSETS MISSION [TICKS [DEBRIEF]]\n";
      return 2;
    }
    flanker::game_data data{argv[1]};
    auto const mission{flanker::decode_mission(flanker::read_file(argv[2]))};
    flanker::simulation::mission_runtime runtime{data, mission};
    int const ticks{argc > 3 ? std::stoi(argv[3]) : 960};
    size_t events{runtime.take_events().size()};
    size_t maximum{0};
    for(int tick{0}; tick < ticks; ++tick) {
      try {
        for(int j{0}; j < 8; ++j) {
          runtime.step();
        }
      }
      catch(std::exception const &error) {
        throw flanker::format_error{"tick " + std::to_string(tick) + ": " + error.what()};
      }
      events += runtime.take_events().size();
      size_t actors{0};
      auto const &world{runtime.world()};
      auto cursor{world.get<uint32_t>(0x482450)};
      while(world.next_actor(cursor, 0)) {
        ++actors;
      }
      maximum = std::max(maximum, actors);
    }
    auto const &world{runtime.world()};
    auto const position{world.vector<int32_t>(0x481d75)};
    std::cout << "Mission: " << argv[2] << "\nTicks: " << runtime.ticks() << "; maximum active actors: " << maximum
      << "; presentation events: " << events << "; allocations: " << world.blocks.size() << "\nPlayer: " << runtime.player_present()
      << "; position: " << position[0] << ',' << position[1] << ',' << position[2] << "; status: " << world.get(0x47bac0) << '\n';
    if(runtime.player_present()) {
      auto const p{runtime.telemetry()};
      std::cout << "Speed: " << p.speed << "; altitude: " << p.altitude_metres << "; route waypoints: " << p.navigation.route.size() << '\n';
    }
    auto const log{flanker::encode_debrief(runtime.debrief())};
    if(flanker::encode_debrief(flanker::decode_debrief(log)) != log) {
      throw flanker::format_error{"live debrief roundtrip failed"};
    }
    std::cout << "Debrief events: " << runtime.debrief().events.size() << '\n';
    if(argc > 4) {
      std::ofstream out{argv[4], std::ios::binary};
      out.write(reinterpret_cast<char const *>(log.data()), static_cast<std::streamsize>(log.size()));
      if(!out) {
        throw flanker::format_error{"could not write debrief"};
      }
    }
    return EXIT_SUCCESS;
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
