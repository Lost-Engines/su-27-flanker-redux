#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/missile.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::narrow16;
using flanker::narrow32;
using flanker::vector3i;
using flanker::vector3s;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized missile fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated missile fixture"};
  }
  return b;
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_missile_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'M', 'S', 'L', '1'}) {
      throw format_error{"not an MSL1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const a{r.read<uint32_t>()};
      auto const parent{r.read<uint32_t>()};
      auto const target{r.read<uint32_t>()};
      auto const definition{r.read<uint32_t>()};
      auto const owner{r.read<uint32_t>()};
      auto const contact{r.read<uint32_t>()};
      auto const illumination{r.read<uint32_t>()};
      auto const timer{r.read<int32_t>()};
      auto const height{r.read<int32_t>()};
      auto const code{r.read<int32_t>()};
      vector3s const offset{r.read<int16_t>(), r.read<int16_t>(), r.read<int16_t>()};
      vector3s const direction{r.read<int16_t>(), r.read<int16_t>(), r.read<int16_t>()};
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many missile blocks"};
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
      flanker::simulation::detail::missile_actor missile{e, a};
      std::vector<std::array<uint32_t, 8>> events;
      missile.collision = [&]{
        events.push_back({0, 0, 0, 0, 0, 0, 0, 0});
        e.put<int16_t>(a + 0xc0, 16);
        return narrow32(contact);
      };
      missile.explosion = [&](vector3i const &p, uint32_t d, uint32_t victim){
        events.push_back({1, a, static_cast<uint32_t>(p[0]), static_cast<uint32_t>(p[1]), static_cast<uint32_t>(p[2]), d, victim, static_cast<uint32_t>(e.get<int16_t>(d + 2))});
      };
      missile.residual_effect = [&]{events.push_back({2, 0, 0, 0, 0, 0, 0, 0});};
      missile.notify = [&](flanker::simulation::detail::actor_event const &event){
        events.push_back({3, static_cast<uint32_t>(event.sender), static_cast<uint32_t>(event.recipient), static_cast<uint32_t>(event.code), static_cast<uint32_t>(event.value), 0, 0, 0});
      };
      missile.illuminated = [&](uint32_t p){
        events.push_back({4, p, 0, 0, 0, 0, 0, 0});
        return illumination != 0;
      };
      missile.terrain_probe = [&]{
        events.push_back({5, 0, 0, 0, 0, 0, 0, 0});
        return std::pair{timer, height};
      };
      uint32_t result{a};
      if(op == 0) {
        missile.launch(parent, offset, direction, target, definition, owner);
      } else if(op == 1) {
        result = static_cast<uint32_t>(missile.tick());
      } else if(op == 2) {
        missile.event(narrow16(code));
        result = 0;
      } else {
        throw format_error{"unknown missile operation"};
      }
      bytes actual;
      for(auto const &[p, raw] : e.blocks) {
        actual.insert(actual.end(), raw.begin(), raw.end());
      }
      auto const append{[&](uint32_t v){
        for(size_t j{0}; j < 4; ++j) {
          actual.push_back(static_cast<uint8_t>(v >> (j * 8)));
        }
      }};
      append(result);
      append(static_cast<uint32_t>(events.size()));
      for(auto const &event : events) {
        for(auto v : event) {
          append(v);
        }
      }
      if(actual != expected) {
        size_t at{0};
        while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
          ++at;
        }
        std::cerr << "missile case " << count << " op " << op << " differs at " << at;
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
    std::cout << count << " missile operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
