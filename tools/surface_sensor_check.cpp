#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/surface_sensors.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::narrow32;
bytes read(std::ifstream &s, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized surface sensor fixture"};
  }
  bytes b(n);
  s.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!s) {
    throw format_error{"truncated surface sensor fixture"};
  }
  return b;
}
void append(bytes &b, uint32_t v) {
  for(size_t j{0}; j < 4; ++j) {
    b.push_back(static_cast<uint8_t>(v >> (j * 8)));
  }
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_surface_sensor_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'S', 'S', 'F', '1'}) {
      throw format_error{"not an SSF1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const state{r.read<uint32_t>()};
      auto const case_id{r.read<uint32_t>()};
      std::array<uint32_t, 5> args;
      for(auto &v : args) {
        v = r.read<uint32_t>();
      }
      flanker::simulation::detail::world_state e{image};
      e.blocks.clear();
      auto const n{r.read<uint32_t>()};
      if(n > 1024) {
        throw format_error{"too many sensor blocks"};
      }
      for(uint32_t j{0}; j < n; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const len{r.read<uint32_t>()};
        auto const b{r.take(len)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      r.done();
      angle_table angles;
      for(uint32_t j{0}; j < angles.size(); ++j) {
        angles[j] = e.get<uint16_t>(0x462658 + j * 2);
      }
      flanker::simulation::detail::surface_sensors sensors{e, angles};
      std::vector<std::array<uint32_t, 6>> events;
      sensors.notify = [&](flanker::simulation::detail::actor_event const &v){
        events.push_back({0, static_cast<uint32_t>(v.sender), static_cast<uint32_t>(v.recipient), static_cast<uint32_t>(v.code), static_cast<uint32_t>(v.value), 0});
      };
      sensors.random = [&](uint16_t bound){
        events.push_back({1, bound, 0, 0, 0, 0});
        return static_cast<int32_t>((case_id * 37) % std::max(1U, uint32_t{bound}));
      };
      sensors.line_of_sight = [&](uint32_t owner, uint32_t target){
        events.push_back({2, owner, target, 0, 0, 0});
        return (static_cast<int64_t>(case_id) + e.get<int16_t>(target + 0x10)) % 5 != 0;
      };
      uint32_t result{0};
      try {
        switch(op) {
        case 0:
          sensors.initialise_search(state, args[0], args[1]);
          break;
        case 1:
          sensors.channel(state, args[0], narrow32(args[1]), narrow32(args[2]), narrow32(args[3]), narrow32(args[4]));
          break;
        case 2:
          sensors.initialise_tracker(state, args[0], args[1]);
          break;
        case 3:
          {
          auto const v{sensors.tracking_direction(state)};
          result = v.has_value();
          if(v) {
            e.set_vector(args[0], *v);
          }
          break;
        }
        case 4:
          result = sensors.search(state, args[0], args[1]);
          break;
        case 5:
          result = sensors.tracking_tick(state);
          break;
        case 6:
          result = sensors.acquire(state, args[0]);
          break;
        default:
          throw format_error{"unknown surface sensor operation"};
        }
      } catch(std::exception const &error) {
        throw format_error{"surface sensor case " + std::to_string(count) + " op " + std::to_string(op) + ": " + error.what()};
      }
      bytes actual;
      for(auto const &[p, b] : e.blocks) {
        actual.insert(actual.end(), b.begin(), b.end());
      }
      append(actual, result);
      append(actual, static_cast<uint32_t>(events.size()));
      for(auto const &ev : events) {
        for(auto v : ev) {
          append(actual, v);
        }
      }
      if(actual != expected) {
        size_t at{0};
        while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
          ++at;
        }
        std::cerr << "surface sensor case " << count << " op " << op << " differs at " << at << " size " << actual.size() << '/' << expected.size();
        size_t offset{0};
        for(auto const &[p, b] : e.blocks) {
          if(at >= offset && at < offset + b.size()) {
            std::cerr << " address 0x" << std::hex << (p + at - offset) << std::dec;
          }
          offset += b.size();
        }
        std::cerr << '\n';
        for(size_t j{at}; j < std::min(at + 32, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " surface sensor operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
