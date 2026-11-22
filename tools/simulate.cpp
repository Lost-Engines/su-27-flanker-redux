#include <cstdlib>
#include <fstream>
#include <iostream>
#include "flight/detail/player_probe.h"

namespace {

template<typename value_type>
void write(std::ostream &out, value_type const value) {
  for(size_t i{0}; i < sizeof(value_type); ++i) {
    out.put(static_cast<char>(static_cast<uint64_t>(value) >> (i * 8)));
  }
}

void snapshot(std::ostream &out, flanker::flight::player const &player) {
  auto const s{flanker::flight::detail::player_probe::snapshot(player)};
  write(out, s.tick);
  out.write(reinterpret_cast<char const *>(s.aircraft.data.data()), s.aircraft.data.size());
  write<uint32_t>(out, static_cast<uint32_t>(s.blocks.size()));
  for(auto const &[address, data] : s.blocks) {
    write(out, address);
    write<uint32_t>(out, static_cast<uint32_t>(data.size()));
    out.write(reinterpret_cast<char const *>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  write<uint32_t>(out, static_cast<uint32_t>(s.events.size()));
  for(auto const &e : s.events) {
    write<uint32_t>(out, static_cast<uint32_t>(e.kind));
    write(out, e.first);
    write(out, e.second);
  }
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc < 4 || argc > 6) {
      throw std::invalid_argument{"usage: flanker_simulate ASSETS MISSION TICKS [neutral|takeoff|turn|route|return|modes] [STATE_FILE]"};
    }
    flanker::game_data const data{argv[1]};
    auto const mission{flanker::decode_mission(flanker::read_file(argv[2]))};
    int const count{std::stoi(argv[3])};
    std::string const profile{argc > 4 ? argv[4] : "neutral"};
    if(count < 0 || count > 1000000 || (profile != "neutral" && profile != "takeoff" && profile != "turn" && profile != "route" && profile != "return" && profile != "modes")) {
      throw std::invalid_argument{"invalid simulation count or profile"};
    }
    std::ofstream trace;
    if(argc > 5) {
      trace.open(argv[5], std::ios::binary);
      if(!trace) {
        throw std::runtime_error{"cannot open simulation trace"};
      }
      trace.write("FPT1", 4);
    }
    flanker::flight::player player{data, mission};
    std::cout << "tick,north,height,east,speed,heading,pitch,bank,regime,fuel,impact\n";
    for(int tick{0}; tick <= count; ++tick) {
      if(tick) {
        if(profile == "route" || profile == "return" || profile == "modes") {
          if(tick == 1 || (profile == "return" && tick == 2) || (profile == "modes" && (tick == 160 || tick == 320 || tick == 480 || tick == 640))) {
            player.action(flanker::flight::player_action::navigation_mode);
          }
          if(tick == 2) {
            player.action(flanker::flight::player_action::autopilot);
          }
          if((profile == "route" || profile == "modes") && tick % 400 == 0) {
            player.action(flanker::flight::player_action::next_waypoint);
          }
        }
        if(profile == "takeoff") {
          player.input.held = 16;
          if(tick >= 272 && tick < 287) {
            player.input.held |= 8;
          }
          if(tick == 500) {
            player.action(flanker::flight::player_action::gear);
          }
        } else if(profile == "turn") {
          player.input.held = tick % 320 < 32 ? 1 : 0;
          if(tick % 160 < 6) {
            player.input.held |= 8;
          }
        }
        player.main_tick();
        for(size_t substep{0}; substep < 8; ++substep) {
          player.movement_step();
        }
      }
      if(trace.is_open()) {
        snapshot(trace, player);
      }
      auto const s{player.telemetry()};
      if(tick % 32 == 0 || s.impacted || tick == count) {
        std::cout << tick;
        for(auto const value : s.position) {
          std::cout << ',' << value;
        }
        std::cout << ',' << s.speed << ',' << s.heading << ',' << s.pitch << ',' << s.bank << ',' << s.regime << ',' << s.fuel << ',' << s.impacted << '\n';
      }
      if(s.impacted) {
        break;
      }
    }
    if(trace.is_open() && !trace) {
      throw std::runtime_error{"simulation trace write failed"};
    }
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
