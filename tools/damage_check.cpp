#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/damage.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::narrow16;
using flanker::vector3i;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized damage fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated damage fixture"};
  }
  return b;
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_damage_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::flight::terrain_queries const terrain{data.terrain};
    flanker::flight::airports const airports{data.image};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'D', 'M', 'G', '1'}) {
      throw format_error{"not a DMG1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const actor{r.read<uint32_t>()};
      vector3i const position{r.read<int32_t>(), r.read<int32_t>(), r.read<int32_t>()};
      auto const power{r.read<int32_t>()};
      auto const radius{r.read<int32_t>()};
      auto const kind{r.read<int32_t>()};
      auto const source{r.read<int32_t>()};
      auto const slot_size{r.read<uint32_t>()};
      auto const slots{r.take(slot_size)};
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024 || slot_size % 16) {
        throw format_error{"invalid damage fixture blocks"};
      }
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      std::vector<uint32_t> addresses;
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const n{r.read<uint32_t>()};
        auto const raw{r.take(n)};
        e.blocks.emplace(p, bytes{raw.begin(), raw.end()});
        addresses.push_back(p);
      }
      r.done();
      uint32_t next{0x2ef00000};
      e.allocate = [&](size_t n){
        auto p{next};
        next += static_cast<uint32_t>((n + 15) & ~size_t{15});
        e.blocks.emplace(p, bytes(n));
        return p;
      };
      auto const table{e.allocate(10 + slot_size)};
      e.put<uint32_t>(table, 0x45e0d0);
      e.put<int16_t>(table + 6, slot_size / 16);
      std::ranges::copy(slots, e.mutable_bytes(table + 10, slot_size).begin());
      flanker::simulation::detail::scenery_store scenery{e, data, terrain};
      scenery.lookup = [&](flanker::simulation::detail::scenery_cell cell, int){return cell == flanker::simulation::detail::scenery_cell{0, 0} ? table : 0;};
      flanker::simulation::detail::damage_system damage{e, scenery, airports};
      std::vector<std::array<uint32_t, 8>> events;
      damage.notify = [&](flanker::simulation::detail::actor_event const &ev){
        events.push_back({0, static_cast<uint16_t>(ev.sender), static_cast<uint16_t>(ev.recipient), static_cast<uint32_t>(ev.code), static_cast<uint32_t>(ev.value), 0, 0, 0});
      };
      e.log = [&](uint32_t code, uint32_t p, uint32_t from){events.push_back({1, code, p, from, 0, 0, 0, 0});};
      damage.aircraft_destroy = [&](uint16_t id, uint32_t delay){events.push_back({2, id, delay, 0, 0, 0, 0, 0});};
      damage.scenery_destroy = [&](uint32_t p, uint8_t phase, uint32_t delay){events.push_back({3, p, phase, delay, 0, 0, 0, 0});};
      damage.record_area = [&](vector3i const &p, int16_t range, int16_t strength, int16_t type, uint16_t from){
        events.push_back({4, static_cast<uint32_t>(p[0]), static_cast<uint32_t>(p[1]), static_cast<uint32_t>(p[2]), static_cast<uint32_t>(range), static_cast<uint32_t>(strength), static_cast<uint32_t>(type), from});
      };
      if(op == 0) {
        damage.direct(actor, narrow16(power), static_cast<uint16_t>(source));
      } else if(op == 1) {
        damage.area(position, narrow16(power), narrow16(radius), narrow16(kind), static_cast<uint16_t>(source));
      } else {
        throw format_error{"unknown damage operation"};
      }
      bytes actual;
      for(auto p : addresses) {
        auto const &raw{e.blocks.at(p)};
        actual.insert(actual.end(), raw.begin(), raw.end());
      }
      auto const append{[&](uint32_t v){
        for(size_t j{0}; j < 4; ++j) {
          actual.push_back(static_cast<uint8_t>(v >> (j * 8)));
        }
      }};
      append(static_cast<uint32_t>(events.size()));
      for(auto const &ev : events) {
        for(auto v : ev) {
          append(v);
        }
      }
      if(actual != expected) {
        size_t at{0};
        while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
          ++at;
        }
        std::cerr << "damage case " << count << " op " << op << " differs at " << at;
        size_t base{0};
        for(auto p : addresses) {
          auto const n{e.blocks.at(p).size()};
          if(at >= base && at < base + n) {
            std::cerr << " address 0x" << std::hex << (p + at - base) << std::dec;
          }
          base += n;
        }
        std::cerr << '\n';
        for(size_t j{at}; j < std::min(at + 16, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " damage operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
