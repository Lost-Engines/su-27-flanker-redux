#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/effects.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized effect fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated effect fixture"};
  }
  return b;
}
}
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_effect_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'E', 'F', 'X', '1'}) {
      throw format_error{"not an EFX1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const actor{r.read<uint32_t>()};
      auto const state{r.read<uint32_t>()};
      flanker::simulation::detail::effect_request v;
      v.model = r.read<int32_t>();
      v.speed = r.read<int32_t>();
      v.duration = r.read<int32_t>();
      v.drag = r.read<int32_t>();
      v.scale = r.read<int32_t>();
      for(auto &x : v.position) {
        x = r.read<int32_t>();
      }
      for(auto &x : v.velocity) {
        x = r.read<int16_t>();
      }
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many effect blocks"};
      }
      flanker::simulation::detail::world_state e{image};
      e.blocks.clear();
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const n{r.read<uint32_t>()};
        auto const raw{r.take(n)};
        e.blocks.emplace(p, bytes{raw.begin(), raw.end()});
      }
      r.done();
      flanker::simulation::detail::shape_effect effect{e, actor};
      std::vector<uint32_t> events;
      effect.random = [&](uint16_t bound){
        events.push_back(bound);
        return e.get(0x462b70) % bound;
      };
      uint32_t result{actor};
      if(op < 3) {
        v.motion = op == 0 ? flanker::simulation::detail::effect_motion::directed : op == 1 ? flanker::simulation::detail::effect_motion::moving : flanker::simulation::detail::effect_motion::stationary;
        effect.initialise(v);
      } else if(op == 3) {
        result = static_cast<uint32_t>(effect.tick());
      } else if(op == 4) {
        effect.render_state(state);
        result = 0;
      } else {
        throw format_error{"unknown effect operation"};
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
      append(result);
      append(static_cast<uint32_t>(events.size()));
      for(auto event : events) {
        append(event);
      }
      if(actual != expected) {
        size_t at{0};
        while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
          ++at;
        }
        std::cerr << "effect case " << count << " op " << op << " differs at " << at;
        size_t base{0};
        for(auto const &[p, raw] : e.blocks) {
          if(at >= base && at < base + raw.size()) {
            std::cerr << " address 0x" << std::hex << (p + at - base) << std::dec;
          }
          base += raw.size();
        }
        std::cerr << '\n';
        for(size_t j{at}; j < std::min(at + 16, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " shape effect operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
