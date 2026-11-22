#include <cstdlib>
#include <iostream>
#include "network/remote_aircraft.h"
#include "resources/game_data.h"

int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::narrow16;
  using flanker::read_file;
  size_t count{0};
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_remote_aircraft_check ASSETS FIXTURE"};
    }
    game_data const data{argv[1]};
    auto const raw{read_file(argv[2])};
    binary_reader in{binary_view{raw}};
    if(in.read<uint32_t>() != 0x31414e52) {
      throw format_error{"not an RNA1 fixture"};
    }
    while(in.remaining()) {
      auto const operation{in.read<uint32_t>()};
      auto const a{in.read<uint32_t>()};
      in.read<uint32_t>();
      auto const code{in.read<int32_t>()};
      auto const expected_result{in.read<uint32_t>()};
      flanker::simulation::detail::world_state world{data.image};
      world.blocks.clear();
      std::map<uint32_t, bytes> expected;
      auto const n{in.read<uint32_t>()};
      for(uint32_t i{0}; i < n; ++i) {
        auto const p{in.read<uint32_t>()};
        auto const size{in.read<uint32_t>()};
        auto const before{in.take(size)};
        auto const after{in.take(size)};
        world.blocks.emplace(p, bytes(before.begin(), before.end()));
        expected.emplace(p, bytes(after.begin(), after.end()));
      }
      flanker::network::remote_aircraft actor{world, a};
      switch(operation) {
      case 0:
        actor.initialise();
        break;
      case 1:
        if(static_cast<uint32_t>(actor.tick()) != expected_result) {
          throw format_error{"native proxy tick return mismatch"};
        }
        break;
      case 2:
        actor.move(false);
        break;
      case 3:
        actor.move(true);
        break;
      case 4:
        actor.event(narrow16(code));
        break;
      default:
        throw format_error{"unknown proxy fixture operation"};
      }
      for(auto const &[p, b] : expected) {
        if(world.blocks.at(p) != b) {
          auto const &actual{world.blocks.at(p)};
          size_t at{0};
          while(at < b.size() && actual[at] == b[at]) {
            ++at;
          }
          std::cerr << "remote aircraft case " << count << " differs at " << std::hex << p + at << ": " << int{actual[at]} << " vs " << int{b[at]} << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      ++count;
    }
    std::cout << count << " complete remote-aircraft transitions matched original code\n";
  } catch(std::exception const &error) {
    std::cerr << "remote aircraft case " << count << ": " << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
