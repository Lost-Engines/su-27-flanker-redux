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
using flanker::narrow32;
using flanker::vector3i;
bytes read(std::ifstream &stream, size_t count) {
  if(count > 1048576) {
    throw format_error{"AI defence fixture too large"};
  }
  bytes result(count);
  stream.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated AI defence fixture"};
  }
  return result;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_ai_defence_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table angles;
    auto const raw_angles{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{raw_angles}.read<uint16_t>(i * 2);
    }
    flanker::flight::terrain_queries const terrain{data.terrain};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'A', 'I', 'D', '1'}) {
      throw format_error{"not an AID1 fixture"};
    }
    std::array<size_t, 5> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 12)};
      binary_view h{header};
      auto const kind{h.read<uint32_t>(0)};
      auto const before{read(stream, h.read<uint32_t>(4))};
      auto const expected{read(stream, h.read<uint32_t>(8))};
      binary_reader input{binary_view{before}};
      auto const actor{input.read<uint32_t>()};
      auto const parameter{input.read<uint32_t>()};
      auto const second{input.read<uint32_t>()};
      auto const flags{input.read<uint32_t>()};
      auto const case_number{input.read<uint32_t>()};
      auto const actor_count{input.read<uint32_t>()};
      if(actor_count > 1024) {
        throw format_error{"too many defence actors"};
      }
      std::vector<uint32_t> actors;
      for(uint32_t i{0}; i < actor_count; ++i) {
        actors.push_back(input.read<uint32_t>());
      }
      auto const count{input.read<uint32_t>()};
      if(count > 1024) {
        throw format_error{"too many AI defence blocks"};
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
      std::vector<uint32_t> addresses;
      for(auto const &[p, b] : e.blocks) {
        addresses.push_back(p);
      }
      e.blocks.emplace(0x482458, bytes(1024));
      std::vector<uint32_t> links;
      for(auto p : actors) {
        links.push_back(e.get<uint32_t>(p + 12));
        uint32_t const bucket{0x482458 + flanker::simulation::detail::world_state::bucket(e.get<int16_t>(p + 16)) * 4U};
        e.put<uint32_t>(p + 12, e.get<uint32_t>(bucket));
        e.put<uint32_t>(bucket, p);
      }
      flanker::simulation::detail::ai_aircraft ai{e, actor, angles};
      ai.line_of_sight = [&](uint32_t target, uint32_t){return (int64_t{e.get<int16_t>(target + 0x10)} + case_number) % 4 != 0;};
      std::vector<std::array<int32_t, 6>> events;
      ai.emit_event = [&](flanker::simulation::detail::actor_event const &event){events.push_back({1, event.sender, event.recipient, event.code, event.value});};
      ai.enter_other_waypoint = [&](uint32_t target, int32_t command){events.push_back({2, narrow32(target), command});};
      ai.enter_waypoint = [&](int32_t command){events.push_back({2, narrow32(actor), command});};
      ai.fire_guns = [&]{events.push_back({3});};
      int32_t draws{0};
      ai.random = [&](int16_t bound){
        events.push_back({4, bound});
        return (static_cast<int32_t>(case_number) * 37 + draws++ * 17) % std::max(1, int{bound});
      };
      ai.countermeasure = [&]{events.push_back({5});};
      ai.find_ground_target = [&](vector3i const &position, int32_t radius, uint16_t include, uint16_t exclude){
        events.push_back({6, position[0], position[2], radius, include, exclude});
        return case_number % 2 ? actors.at(11) : 0U;
      };
      int32_t result{0};
      if(kind == 0) {
        ai.report_contact(parameter, second, static_cast<uint16_t>(flags));
      } else if(kind == 1) {
        result = ai.awacs();
      } else if(kind == 2) {
        ai.incoming_missile(second);
      } else if(kind == 3) {
        result = ai.evade(terrain);
      } else if(kind == 4) {
        ai.after_manoeuvre();
      } else {
        throw format_error{"unknown AI defence operation"};
      }
      for(size_t i{0}; i < actors.size(); ++i) {
        e.put<uint32_t>(actors[i] + 12, links[i]);
      }
      bytes actual;
      auto const append{[&](uint32_t value){
        for(size_t i{0}; i < 4; ++i) {
          actual.push_back(static_cast<uint8_t>(value >> (i * 8)));
        }
      }};
      append(static_cast<uint32_t>(result));
      for(auto p : addresses) {
        auto const &b{e.blocks.at(p)};
        actual.insert(actual.end(), b.begin(), b.end());
      }
      append(static_cast<uint32_t>(events.size()));
      for(auto const &event : events) {
        for(auto v : event) {
          append(static_cast<uint32_t>(v));
        }
      }
      if(actual != expected) {
        size_t offset{0};
        while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "AI defence kind " << kind << " case " << counts.at(kind) << " differs at " << offset << '\n';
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
