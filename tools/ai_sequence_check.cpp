#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include "flight/detail/approach.h"
#include "resources/game_data.h"
#include "simulation/detail/ai_aircraft.h"
#include "simulation/detail/aircraft.h"
#include "simulation/detail/ground_collision.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::vector3i;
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
    throw format_error{"AI sequence record too large"};
  }
  bytes result(count);
  stream.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated AI sequence"};
  }
  return result;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_ai_sequence_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table angles;
    auto const raw_angles{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{raw_angles}.read<uint16_t>(i * 2);
    }
    flanker::flight::terrain_queries const terrain{data.terrain};
    flanker::flight::airports const airports{data.image};
    flanker::simulation::weapon_catalogue const weapons{data.image};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'A', 'I', 'S', '1'}) {
      throw format_error{"not an AIS1 fixture"};
    }
    std::unique_ptr<flanker::simulation::detail::world_state> e;
    std::unique_ptr<flanker::simulation::detail::ai_aircraft> ai;
    std::vector<uint32_t> addresses;
    std::vector<std::array<int32_t, 6>> events;
    uint32_t actor{0};
    std::array<size_t, 6> counts{};
    size_t tick{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 12)};
      binary_view h{header};
      auto const kind{h.read<uint32_t>(0)};
      auto const before{read(stream, h.read<uint32_t>(4))};
      auto const expected{read(stream, h.read<uint32_t>(8))};
      binary_reader input{binary_view{before}};
      writer actual;
      if(kind == 0) {
        actor = input.read<uint32_t>();
        auto const count{input.read<uint32_t>()};
        if(count > 1024) {
          throw format_error{"too many AI sequence blocks"};
        }
        ai.reset();
        e = std::make_unique<flanker::simulation::detail::world_state>(data.image);
        e->blocks.clear();
        addresses.clear();
        tick = 0;
        for(uint32_t i{0}; i < count; ++i) {
          auto const p{input.read<uint32_t>()};
          auto const n{input.read<uint32_t>()};
          auto const b{input.take(n)};
          e->blocks.emplace(p, bytes{b.begin(), b.end()});
          addresses.push_back(p);
        }
        ai = std::make_unique<flanker::simulation::detail::ai_aircraft>(*e, actor, angles);
        ai->enter_waypoint = [&](int32_t command){flanker::simulation::detail::enter_aircraft_waypoint(*e, actor, command, weapons);};
        ai->approach_for = [&]{
          auto const route{e->get<uint32_t>(actor + 0x103) + static_cast<uint32_t>(e->get<int16_t>(actor + 0xff)) * 18};
          return flanker::flight::detail::prepare_approach(*e, airports.nearest(e->vector<int32_t>(route)).identifier, data.trigonometry);
        };
        ai->group_event = [&](int32_t code, int32_t value){events.push_back({1, code, value});};
        ai->group_complete = [&]{events.push_back({2});};
        ai->drop_brake_parachute = [&]{events.push_back({3});};
        ai->message = [&](int32_t value){events.push_back({4, value});};
        ai->impact = [&](vector3i const &position){events.push_back({5, position[0], position[1], position[2]});};
        ai->collision = [&]{return flanker::simulation::detail::ground_collision_step(*e, actor, terrain);};
      } else {
        if(!e || !ai) {
          throw format_error{"AI sequence has no initial state"};
        }
        if(kind == 1 || kind == 4) {
          e->put(0x462b70, input.read<int32_t>());
          events.clear();
          actual.put(ai->tick(terrain, airports));
          if(kind == 4) {
            actual.append(e->blocks.at(actor));
          } else {
            for(auto p : addresses) {
              actual.append(e->blocks.at(p));
            }
          }
          actual.put<uint32_t>(static_cast<uint32_t>(events.size()));
          for(auto const &event : events) {
            for(auto v : event) {
              actual.put(v);
            }
          }
          ++tick;
        } else if(kind == 2 || kind == 3) {
          flanker::simulation::detail::move_aircraft(*e, actor, kind == 3);
          actual.append(e->blocks.at(actor));
        } else if(kind == 5) {
          auto const steps{input.read<uint32_t>()};
          auto const ranges{input.read<uint32_t>()};
          if(steps > 128 || ranges > 64) {
            throw format_error{"implausible native movement interval"};
          }
          for(uint32_t i{0}; i < steps; ++i) {
            flanker::simulation::detail::move_aircraft(*e, actor, true);
          }
          for(uint32_t i{0}; i < ranges; ++i) {
            auto const offset{input.read<uint32_t>()};
            auto const size{input.read<uint32_t>()};
            auto const &b{e->blocks.at(actor)};
            binary_view{b}.range(offset, size);
            actual.append(std::span<uint8_t const>{b}.subspan(offset, size));
          }
        } else {
          throw format_error{"unknown AI sequence operation"};
        }
      }
      input.done();
      if(actual.data != expected) {
        size_t offset{0};
        while(offset < std::min(actual.data.size(), expected.size()) && actual.data[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "AI sequence flight " << counts[0] << " tick " << tick << " kind " << kind << " differs at " << offset << '\n';
        for(size_t j{offset}; j < std::min(offset + 16, std::min(actual.data.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual.data[j]} << '/' << int{expected[j]} << '\n';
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
