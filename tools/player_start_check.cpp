#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/player_aircraft.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::narrow16;
bytes read(std::ifstream &stream, size_t const n) {
  if(n > 1048576) {
    throw format_error{"player startup fixture too large"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated player startup fixture"};
  }
  return b;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_player_start_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::simulation::weapon_catalogue const weapons{data.image};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'P', 'S', 'T', '1'}) {
      throw format_error{"not a PST1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader input{binary_view{before}};
      auto const definition{input.read<uint32_t>()};
      auto const descriptor{input.read<uint32_t>()};
      auto const route{input.read<uint32_t>()};
      auto const leader{input.read<uint32_t>()};
      auto const position{input.read<uint32_t>()};
      input.read<uint32_t>();
      auto const heading{input.read<int32_t>()};
      auto const waypoint{input.read<int32_t>()};
      auto const blocks{input.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many startup blocks"};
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
      std::vector<uint32_t> events;
      flanker::simulation::detail::player_aircraft player{e, data, weapons};
      player.reset_input = [&]{events.push_back(1);};
      player.reset_sensors = [&]{events.push_back(2);};
      player.initialise(e.vector<int32_t>(position), narrow16(heading), definition, descriptor, route, narrow16(waypoint), leader);
      bytes actual;
      for(auto const &[p, b] : e.blocks) {
        actual.insert(actual.end(), b.begin(), b.end());
      }
      auto const append{[&](uint32_t value){
        for(size_t i{0}; i < 4; ++i) {
          actual.push_back(static_cast<uint8_t>(value >> (i * 8)));
        }
      }};
      append(static_cast<uint32_t>(events.size()));
      for(auto v : events) {
        append(v);
      }
      if(actual != expected) {
        size_t offset{0};
        while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "player startup case " << count << " differs at " << offset;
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
    std::cout << count << " player starts matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
