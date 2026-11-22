#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "resources/game_data.h"
#include "simulation/detail/collision_schedule.h"
#include "simulation/detail/object_contact.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::narrow32;
bytes read(std::ifstream &stream, size_t const n) {
  if(n > 1048576) {
    throw format_error{"collision schedule fixture too large"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated collision schedule fixture"};
  }
  return b;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_collision_schedule_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::flight::terrain_queries const terrain{data.terrain};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'C', 'Q', 'S', '1'}) {
      throw format_error{"not a CQS1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader input{binary_view{before}};
      auto const actor{input.read<uint32_t>()};
      auto const state{input.read<uint32_t>()};
      auto const scenery_count{input.read<uint32_t>()};
      if(scenery_count > 1024) {
        throw format_error{"too many scenery candidates"};
      }
      std::vector<uint32_t> scenery;
      for(uint32_t j{0}; j < scenery_count; ++j) {
        scenery.push_back(input.read<uint32_t>());
      }
      auto const blocks{input.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many collision blocks"};
      }
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      input.done();
      std::vector<std::array<int32_t, 3>> events;
      flanker::simulation::detail::collision_schedule schedule{e, terrain};
      schedule.scenery = [&](uint32_t p, int32_t radius, bool skip){
        events.push_back({narrow32(p), radius, int{skip}});
        int32_t soonest{8};
        for(auto other : scenery) {
          auto const delay{flanker::simulation::detail::oriented_contact(e, p, other)};
          if(!delay) {
            return 0;
          }
          soonest = std::min(soonest, delay);
        }
        return soonest;
      };
      auto const result{schedule.step(actor, state)};
      bytes actual;
      for(auto const &[p, b] : e.blocks) {
        actual.insert(actual.end(), b.begin(), b.end());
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
          append(static_cast<uint32_t>(v));
        }
      }
      if(actual != expected) {
        size_t offset{0};
        while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "collision schedule case " << count << " differs at " << offset;
        size_t start{0};
        for(auto const &[p, b] : e.blocks) {
          if(offset >= start && offset < start + b.size()) {
            std::cerr << " address 0x" << std::hex << (p + offset - start) << std::dec;
          }
          start += b.size();
        }
        std::cerr << '\n';
        for(size_t j{offset}; j < std::min(offset + 16, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " collision schedules matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
