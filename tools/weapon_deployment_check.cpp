#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/weapon_deployment.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
bytes read(std::ifstream &stream, size_t const n) {
  if(n > 1048576) {
    throw format_error{"oversized deployment fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated deployment fixture"};
  }
  return b;
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_weapon_deployment_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'W', 'D', 'P', '1'}) {
      throw format_error{"not a WDP1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const payload{r.read<uint32_t>()};
      auto const parent{r.read<uint32_t>()};
      auto const target{r.read<uint32_t>()};
      auto const slot{r.read<int32_t>()};
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many deployment blocks"};
      }
      flanker::simulation::detail::world_state e{image};
      e.blocks.clear();
      for(uint32_t i{0}; i < blocks; ++i) {
        auto const p{r.read<uint32_t>()};
        auto const n{r.read<uint32_t>()};
        auto const b{r.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      r.done();
      flanker::simulation::detail::weapon_deployment deployment{e};
      std::vector<std::array<uint32_t, 16>> events;
      uint32_t serial{0};
      auto const allocate{[&]{return 0x2f000000U + (++serial * 4096U);}};
      auto const record{[&](std::initializer_list<int64_t> values){
        if(values.size() > 16) {
          throw format_error{"oversized deployment event"};
        }
        std::array<uint32_t, 16> event{};
        size_t i{0};
        for(auto value : values) {
          event[i++] = static_cast<uint32_t>(value);
        }
        events.push_back(event);
      }};
      deployment.projectile = [&](flanker::simulation::detail::projectile_request const &v){
        auto const p{allocate()};
        record({static_cast<int>(v.kind), p, v.parent, v.target, v.definition, v.offset[0], v.offset[1], v.offset[2], v.direction[0], v.direction[1], v.direction[2]});
        record({5, p});
        return p;
      };
      deployment.trail = [&](uint32_t actor, uint8_t colour, uint8_t width, int32_t extent, uint8_t flags){
        auto const p{allocate()};
        record({3, p, actor, colour, width, extent, flags});
        record({5, p});
      };
      deployment.effect = [&](flanker::simulation::detail::effect_request const &v){
        if(op == 3 && !v.dropped_store) {
          throw format_error{"missing dropped-store class"};
        }
        auto const p{allocate()};
        record({4, p, v.model, v.position[0], v.position[1], v.position[2], v.velocity[0], v.velocity[1], v.velocity[2], v.duration, v.drag, v.scale});
        record({5, p});
        return p;
      };
      if(op == 0) {
        deployment.launch(payload, parent, target, slot);
      } else if(op == 1) {
        deployment.release(payload, parent, slot, target);
      } else if(op == 2) {
        deployment.countermeasures(parent);
      } else if(op == 3) {
        auto const [mask, n]{deployment.jettison(payload, parent)};
        record({6, mask, n});
      } else {
        throw format_error{"unknown deployment operation"};
      }
      bytes actual;
      for(auto const &[p, raw] : e.blocks) {
        actual.insert(actual.end(), raw.begin(), raw.end());
      }
      auto const append{[&](uint32_t value){
        for(size_t i{0}; i < 4; ++i) {
          actual.push_back(static_cast<uint8_t>(value >> (i * 8)));
        }
      }};
      append(static_cast<uint32_t>(events.size()));
      for(auto const &event : events) {
        for(auto value : event) {
          append(value);
        }
      }
      if(actual != expected) {
        size_t at{0};
        while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
          ++at;
        }
        std::cerr << "deployment case " << count << " op " << op << " differs at " << at;
        size_t base{0};
        for(auto const &[p, raw] : e.blocks) {
          if(at >= base && at < base + raw.size()) {
            std::cerr << " address 0x" << std::hex << (p + at - base) << std::dec;
          }
          base += raw.size();
        }
        std::cerr << '\n';
        for(size_t i{at}; i < std::min(at + 16, std::min(actual.size(), expected.size())); ++i) {
          std::cerr << i << ": " << int{actual[i]} << '/' << int{expected[i]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " weapon deployment operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
