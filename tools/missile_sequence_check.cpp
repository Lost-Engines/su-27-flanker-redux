#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "resources/game_data.h"
#include "simulation/detail/ai_aircraft.h"
#include "simulation/detail/bomb.h"
#include "simulation/detail/ground_collision.h"
#include "simulation/detail/missile.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::vector3i;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized missile sequence fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated missile sequence fixture"};
  }
  return b;
}
uint32_t word(std::ifstream &stream) {
  auto const b{read(stream, 4)};
  return binary_view{b}.read<uint32_t>(0);
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_missile_sequence_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table angles;
    auto const raw_angles{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{raw_angles}.read<uint16_t>(i * 2);
    }
    flanker::flight::terrain_queries const terrain{data.terrain};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'M', 'S', 'S', '1'}) {
      throw format_error{"not a MSS1 fixture"};
    }
    size_t runs{0};
    size_t ticks{0};
    size_t moves{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const initial{read(stream, word(stream))};
      binary_reader r{binary_view{initial}};
      auto const actor{r.read<uint32_t>()};
      auto const target{r.read<uint32_t>()};
      auto const fine{r.read<uint32_t>()};
      auto const scenario{r.read<uint32_t>()};
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many missile sequence blocks"};
      }
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const n{r.read<uint32_t>()};
        auto const raw{r.take(n)};
        e.blocks.emplace(p, bytes{raw.begin(), raw.end()});
      }
      r.done();
      flanker::simulation::detail::missile_actor missile{e, actor};
      std::vector<std::array<uint32_t, 8>> events;
      flanker::simulation::detail::ai_aircraft terrain_follower{e, actor, angles};
      uint32_t tick{0};
      missile.collision = [&]{return flanker::simulation::detail::ground_collision_step(e, actor, terrain, actor + 0xc0);};
      missile.explosion = [&](vector3i const &p, uint32_t definition, uint32_t victim){
        events.push_back({1, actor, static_cast<uint32_t>(p[0]), static_cast<uint32_t>(p[1]), static_cast<uint32_t>(p[2]), definition, victim, static_cast<uint32_t>(e.get<int16_t>(definition + 2))});
      };
      missile.residual_effect = [&]{events.push_back({2, 0, 0, 0, 0, 0, 0, 0});};
      missile.notify = [&](flanker::simulation::detail::actor_event const &event){
        events.push_back({3, static_cast<uint32_t>(event.sender), static_cast<uint32_t>(event.recipient), static_cast<uint32_t>(event.code), static_cast<uint32_t>(event.value), 0, 0, 0});
      };
      missile.illuminated = [&](uint32_t p){
        events.push_back({4, p, 0, 0, 0, 0, 0, 0});
        return !scenario || tick < 96;
      };
      missile.terrain_probe = [&]{return terrain_follower.terrain_following(terrain, 983, 1600, 0);};
      auto const count{word(stream)};
      if(count > 100000) {
        throw format_error{"too many missile sequence ticks"};
      }
      for(uint32_t frame{0}; frame < count; ++frame) {
        auto const expected{read(stream, word(stream))};
        events.clear();
        tick = frame;
        e.put(0x462b70, tick);
        auto const result{missile.tick()};
        if(!result) {
          for(unsigned j{0}; j < (fine ? 8U : 1U); ++j) {
            flanker::simulation::detail::move_projectile(e, actor, fine != 0);
            flanker::simulation::detail::move_projectile(e, target, fine != 0);
            moves += 2;
          }
        }
        bytes actual;
        for(auto const &[p, raw] : e.blocks) {
          actual.insert(actual.end(), raw.begin(), raw.end());
        }
        auto const append{[&](uint32_t value){
          for(size_t j{0}; j < 4; ++j) {
            actual.push_back(static_cast<uint8_t>(value >> (j * 8)));
          }
        }};
        append(static_cast<uint32_t>(result));
        append(static_cast<uint32_t>(events.size()));
        for(auto const &event : events) {
          for(auto v : event) {
            append(v);
          }
        }
        if(actual != expected) {
          size_t offset{0};
          while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
            ++offset;
          }
          std::cerr << "missile flight " << runs << " tick " << frame << " differs at " << offset << '\n';
          for(size_t j{offset}; j < std::min(offset + 16, std::min(actual.size(), expected.size())); ++j) {
            std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
          }
          return EXIT_FAILURE;
        }
        ++ticks;
      }
      ++runs;
    }
    std::cout << runs << " missile flights, " << ticks << " ticks and " << moves << " movements matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
