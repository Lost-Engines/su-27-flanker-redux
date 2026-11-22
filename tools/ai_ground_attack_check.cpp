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
using flanker::vector3s;
bytes read(std::ifstream &stream, size_t count) {
  if(count > 1048576) {
    throw format_error{"AI ground_attack fixture too large"};
  }
  bytes result(count);
  stream.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated AI ground_attack fixture"};
  }
  return result;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_ai_ground_attack_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table angles;
    auto const raw_angles{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{raw_angles}.read<uint16_t>(i * 2);
    }
    flanker::flight::terrain_queries const terrain{data.terrain};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'A', 'I', 'G', '1'}) {
      throw format_error{"not an AIG1 fixture"};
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
      auto const parameter{input.read<uint32_t>()};
      auto const second{input.read<uint32_t>()};
      auto const case_number{input.read<uint32_t>()};
      auto const actor_count{input.read<uint32_t>()};
      if(actor_count > 1024) {
        throw format_error{"too many ground_attack actors"};
      }
      std::vector<uint32_t> actors;
      for(uint32_t i{0}; i < actor_count; ++i) {
        actors.push_back(input.read<uint32_t>());
      }
      auto const count{input.read<uint32_t>()};
      if(count > 1024) {
        throw format_error{"too many AI ground_attack blocks"};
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
      ai.line_of_sight = [&](uint32_t, uint32_t){return case_number % 3 != 0;};
      std::vector<std::array<int32_t, 12>> events;
      ai.emit_event = [&](flanker::simulation::detail::actor_event const &event){events.push_back({1, event.sender, event.recipient, event.code, event.value});};
      ai.message = [&](int32_t v){events.push_back({2, v, 0, 0, 0});};
      ai.launch_weapon = [&](uint32_t target, int32_t slot){events.push_back({3, narrow32(actor), narrow32(target), slot, 0});};
      int32_t draws{0};
      ai.random = [&](int16_t bound){
        events.push_back({4, bound});
        return (static_cast<int32_t>(case_number) * 37 + draws++ * 17) % std::max(1, int{bound});
      };
      ai.release_store = [&](int32_t slot, uint32_t target){
        auto const direction{e.vector(actor + 0x13)};
        events.push_back({5, narrow32(actor), slot, narrow32(target), direction[0], direction[1], direction[2]});
      };
      ai.spawn_gun = [&](uint32_t weapon, vector3s const &direction, vector3i const &position, int32_t life){
        events.push_back({6, narrow32(actor), narrow32(weapon), direction[0], direction[1], direction[2], position[0], position[1], position[2], life});
      };
      ai.schedule_claim = [&](uint32_t owner, uint32_t target, int32_t ticks){events.push_back({7, narrow32(owner), narrow32(target), ticks});};
      ai.find_ground_target = [&](vector3i const &position, int32_t radius, uint16_t include, uint16_t exclude){
        events.push_back({8, position[0], position[2], radius, include, exclude});
        return case_number % 7 == 0 || ((include & 0x800) && case_number % 5 == 0) ? 0U : actors.at(1);
      };
      int32_t result{0};
      vector3s direction{};
      vector3i position{};
      if(kind == 0) {
        auto const aim{ai.aim_weapon(parameter, second)};
        direction = aim.first;
        position = aim.second;
      } else if(kind == 1) {
        ai.fire_cannon();
      } else if(kind == 2) {
        ai.fire_ground_missile();
      } else if(kind == 3) {
        ai.fire_rockets();
      } else if(kind == 4) {
        result = ai.ground_attack(terrain);
      } else if(kind == 5) {
        result = ai.bombing_run(terrain);
      } else {
        throw format_error{"unknown AI ground-attack operation"};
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
      for(auto v : direction) {
        actual.push_back(static_cast<uint8_t>(v));
        actual.push_back(static_cast<uint8_t>(static_cast<uint16_t>(v) >> 8));
      }
      for(auto v : position) {
        append(static_cast<uint32_t>(v));
      }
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
        std::cerr << "AI ground_attack kind " << kind << " case " << counts.at(kind) << " differs at " << offset << '\n';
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
