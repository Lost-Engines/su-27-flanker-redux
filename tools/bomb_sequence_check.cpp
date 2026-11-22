#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "resources/game_data.h"
#include "simulation/detail/bomb.h"
#include "simulation/detail/ground_collision.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized bomb sequence fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated bomb sequence fixture"};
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
      throw std::invalid_argument{"usage: flanker_bomb_sequence_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::flight::terrain_queries const terrain{data.terrain};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'B', 'M', 'S', '1'}) {
      throw format_error{"not a BMS1 fixture"};
    }
    size_t runs{0};
    size_t ticks{0};
    size_t moves{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const initial{read(stream, word(stream))};
      binary_reader r{binary_view{initial}};
      auto const actor{r.read<uint32_t>()};
      auto const fine{r.read<uint32_t>()};
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many bomb sequence blocks"};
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
      flanker::simulation::detail::bomb_actor bomb{e, actor};
      std::vector<std::array<uint32_t, 5>> events;
      bomb.collision = [&]{return flanker::simulation::detail::ground_collision_step(e, actor, terrain, actor + 0xd6);};
      bomb.explosion = [&](uint32_t definition){
        auto const p{e.vector<int32_t>(actor + 0x25)};
        events.push_back({actor, static_cast<uint32_t>(p[0]), static_cast<uint32_t>(p[1]), static_cast<uint32_t>(p[2]), definition});
      };
      auto const count{word(stream)};
      if(count > 100000) {
        throw format_error{"too many bomb sequence ticks"};
      }
      for(uint32_t frame{0}; frame < count; ++frame) {
        auto const expected{read(stream, word(stream))};
        events.clear();
        auto const result{bomb.tick()};
        if(!result) {
          for(unsigned j{0}; j < (fine ? 8U : 1U); ++j) {
            flanker::simulation::detail::move_projectile(e, actor, fine != 0);
            ++moves;
          }
        }
        auto actual{e.blocks.at(actor)};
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
          std::cerr << "bomb flight " << runs << " tick " << frame << " differs at " << offset << '\n';
          for(size_t j{offset}; j < std::min(offset + 16, std::min(actual.size(), expected.size())); ++j) {
            std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
          }
          return EXIT_FAILURE;
        }
        ++ticks;
      }
      ++runs;
    }
    std::cout << runs << " bomb flights, " << ticks << " ticks and " << moves << " movements matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
