#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "flight/airports.h"
#include "flight/detail/approach.h"
#include "resources/game_data.h"
#include "simulation/detail/ai_aircraft.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
struct writer {
  bytes data;
  template<typename type> void put(type v) {
    for(size_t i{0}; i < sizeof(type); ++i) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(v) >> (i * 8)));
    }
  }
  void append(std::span<uint8_t const> b) {
    data.insert(data.end(), b.begin(), b.end());
  }
};
bytes read(std::ifstream &stream, size_t count) {
  if(count > 1048576) {
    throw format_error{"AI airport fixture too large"};
  }
  bytes result(count);
  stream.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated AI airport fixture"};
  }
  return result;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_ai_airport_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table angles;
    auto const raw_angles{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{raw_angles}.read<uint16_t>(i * 2);
    }
    flanker::flight::terrain_queries const terrain{data.terrain};
    flanker::flight::airports const airports{data.image};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'A', 'I', 'A', '1'}) {
      throw format_error{"not an AIA1 fixture"};
    }
    std::array<size_t, 4> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 12)};
      binary_view h{header};
      auto const kind{h.read<uint32_t>(0)};
      auto const before{read(stream, h.read<uint32_t>(4))};
      auto const expected{read(stream, h.read<uint32_t>(8))};
      binary_reader input{binary_view{before}};
      auto const actor{input.read<uint32_t>()};
      auto const this_pointer{input.read<uint32_t>()};
      auto const parameter{input.read<uint32_t>()};
      auto const count{input.read<uint32_t>()};
      if(count > 1024) {
        throw format_error{"too many AI airport blocks"};
      }
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      for(uint32_t i{0}; i < count; ++i) {
        auto const p{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      input.done();
      flanker::simulation::detail::ai_aircraft ai{e, actor, angles};
      std::vector<std::array<int32_t, 3>> events;
      ai.group_event = [&](int32_t code, int32_t value){events.push_back({1, code, value});};
      ai.group_complete = [&]{events.push_back({2, 0, 0});};
      ai.drop_brake_parachute = [&]{events.push_back({3, 0, 0});};
      ai.enter_waypoint = [&](int32_t code){events.push_back({4, code, 0});};
      ai.approach_for = [&]{
        auto const waypoint{e.get<uint32_t>(actor + 0x103) + static_cast<uint32_t>(e.get<int16_t>(actor + 0xff)) * 18};
        return flanker::flight::detail::prepare_approach(e, airports.nearest(e.vector<int32_t>(waypoint)).identifier, data.trigonometry);
      };
      int32_t result{0};
      if(kind == 0) {
        result = flanker::simulation::detail::reserve_runway(e, this_pointer, static_cast<int32_t>(parameter));
      } else if(kind == 1) {
        ai.landing_alignment();
      } else if(kind == 2) {
        result = ai.takeoff();
      } else if(kind == 3) {
        result = ai.land(terrain);
      } else {
        throw format_error{"unknown AI airport operation"};
      }
      writer out;
      out.put(result);
      for(auto const &[p, b] : e.blocks) {
        out.append(b);
      }
      out.put<uint32_t>(static_cast<uint32_t>(events.size()));
      for(auto const &event : events) {
        for(auto value : event) {
          out.put(value);
        }
      }
      if(out.data != expected) {
        size_t offset{0};
        while(offset < std::min(out.data.size(), expected.size()) && out.data[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "AI airport kind " << kind << " case " << counts.at(kind) << " differs at " << offset << '\n';
        for(size_t j{offset}; j < std::min(offset + 16, std::min(out.data.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{out.data[j]} << '/' << int{expected[j]} << '\n';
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
