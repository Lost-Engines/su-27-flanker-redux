#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "resources/game_data.h"
#include "simulation/detail/ai_aircraft.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
bytes read(std::ifstream &stream, size_t count) {
  if(count > 1048576) {
    throw format_error{"AI navigation fixture too large"};
  }
  bytes result(count);
  stream.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated AI navigation fixture"};
  }
  return result;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_ai_navigation_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table angles;
    auto const angle_bytes{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{angle_bytes}.read<uint16_t>(i * 2);
    }
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'A', 'I', 'N', '1'}) {
      throw format_error{"not an AIN1 fixture"};
    }
    std::array<size_t, 6> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 12)};
      binary_view h{header};
      auto const kind{h.read<uint32_t>(0)};
      auto const before{read(stream, h.read<uint32_t>(4))};
      auto const expected{read(stream, h.read<uint32_t>(8))};
      binary_reader input{binary_view{before}};
      auto const actor{input.read<uint32_t>()};
      auto const waypoint{input.read<uint32_t>()};
      auto const target{input.read<int32_t>()};
      auto const limit{input.read<int32_t>()};
      auto const count{input.read<uint32_t>()};
      if(count > 1024) {
        throw format_error{"too many AI state blocks"};
      }
      flanker::simulation::detail::world_state world{data.image};
      world.blocks.clear();
      for(uint32_t i{0}; i < count; ++i) {
        auto const p{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        world.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      input.done();
      flanker::simulation::detail::ai_aircraft ai{world, actor, angles};
      int32_t result{0};
      switch(kind) {
      case 0:
        result = ai.bank_to_up();
        break;
      case 1:
        result = ai.level_attitude();
        break;
      case 2:
        result = ai.altitude(target, limit);
        break;
      case 3:
        result = ai.toward_waypoint(world.vector<int32_t>(waypoint));
        break;
      case 4:
        result = ai.pass_waypoint(world.vector<int32_t>(waypoint));
        break;
      case 5:
        result = ai.follow_route(world.vector<int32_t>(waypoint), world.get<int16_t>(waypoint + 14));
        break;
      default:
        throw format_error{"unknown AI navigation operation"};
      }
      bytes actual;
      for(size_t i{0}; i < 4; ++i) {
        actual.push_back(static_cast<uint8_t>(static_cast<uint32_t>(result) >> (i * 8)));
      }
      for(auto const &[p, b] : world.blocks) {
        actual.insert(actual.end(), b.begin(), b.end());
      }
      if(actual != expected) {
        size_t offset{0};
        while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "AI navigation kind " << kind << " case " << counts.at(kind) << " differs at " << offset << '\n';
        for(size_t j{offset}; j < std::min(offset + 16, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++counts.at(kind);
    }
    for(size_t i{0}; i < counts.size(); ++i) {
      std::cout << "kind " << i << ": " << counts[i] << " matched\n";
    }
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
