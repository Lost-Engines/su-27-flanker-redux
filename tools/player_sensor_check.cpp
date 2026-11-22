#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/player_sensors.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::narrow32;
bytes read(std::ifstream &s, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized sensor fixture"};
  }
  bytes b(n);
  s.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!s) {
    throw format_error{"truncated sensor fixture"};
  }
  return b;
}
struct writer {
  bytes data;
  void put(uint32_t v) {
    for(size_t j{0}; j < 4; ++j) {
      data.push_back(static_cast<uint8_t>(v >> (j * 8)));
    }
  }
};
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_player_sensor_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'P', 'S', 'C', '1'}) {
      throw format_error{"not a PSC1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const state{r.read<uint32_t>()};
      auto const arg{r.read<uint32_t>()};
      auto const n{r.read<uint32_t>()};
      if(n > 1024) {
        throw format_error{"too many sensor blocks"};
      }
      flanker::simulation::detail::world_state e{image};
      e.blocks.clear();
      for(uint32_t j{0}; j < n; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const len{r.read<uint32_t>()};
        auto const b{r.take(len)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      auto const size{r.read<uint32_t>()};
      if(size > 100000) {
        throw format_error{"too many sensor visibility calls"};
      }
      std::vector<std::array<uint32_t, 2>> queries;
      for(uint32_t j{0}; j < size; ++j) {
        queries.push_back({r.read<uint32_t>(), r.read<uint32_t>()});
      }
      r.done();
      flanker::simulation::detail::player_sensors sensor{e, state};
      std::vector<std::array<uint32_t, 5>> events;
      size_t queried{0};
      sensor.visible = [&](uint32_t p){
        if(queried >= queries.size() || queries[queried][0] != p) {
          throw format_error{"sensor visibility query order differs at case " + std::to_string(count)};
        }
        return queries[queried++][1] != 0;
      };
      sensor.notify = [&](flanker::simulation::detail::actor_event const &v){
        events.push_back({0, static_cast<uint16_t>(v.sender), static_cast<uint16_t>(v.recipient), static_cast<uint16_t>(v.code), static_cast<uint16_t>(v.value)});
      };
      sensor.scan_complete = [&]{events.push_back({1, 0, 0, 0, 0});};
      uint32_t result{0};
      try {
        switch(op) {
        case 0:
          sensor.geometry(arg);
          break;
        case 1:
          sensor.angles(false);
          break;
        case 2:
          sensor.angles(true);
          break;
        case 3:
          sensor.search();
          break;
        case 4:
          sensor.track();
          break;
        case 5:
          sensor.air_launch_solution();
          break;
        case 6:
          sensor.clear_contacts();
          break;
        case 7:
          sensor.clear_radar();
          break;
        case 8:
          sensor.clear_infrared();
          break;
        case 9:
          sensor.reset_track();
          break;
        case 10:
          sensor.reset_weapon();
          break;
        case 11:
          sensor.weapon_direction();
          break;
        case 12:
          result = sensor.select_slot(narrow32(arg));
          break;
        case 13:
          result = sensor.select_class(narrow32(arg));
          break;
        case 14:
          result = sensor.next_weapon();
          break;
        case 15:
          sensor.cycle_weapon();
          break;
        case 16:
          sensor.default_weapon();
          break;
        case 17:
          sensor.mode_changed();
          break;
        case 18:
          sensor.close_combat_search();
          break;
        default:
          throw format_error{"unknown sensor operation"};
        }
      } catch(std::exception const &error) {
        throw format_error{"sensor case " + std::to_string(count) + " op " + std::to_string(op) + ": " + error.what()};
      }
      if(queried != queries.size()) {
        throw format_error{"sensor omitted visibility call at case " + std::to_string(count)};
      }
      writer w;
      for(auto const &[p, b] : e.blocks) {
        w.data.insert(w.data.end(), b.begin(), b.end());
      }
      w.put(result);
      w.put(static_cast<uint32_t>(events.size()));
      for(auto const &ev : events) {
        for(auto x : ev) {
          w.put(x);
        }
      }
      if(w.data != expected) {
        size_t at{0};
        while(at < std::min(w.data.size(), expected.size()) && w.data[at] == expected[at]) {
          ++at;
        }
        std::cerr << "sensor case " << count << " op " << op << " differs at " << at << " size " << w.data.size() << '/' << expected.size();
        size_t offset{0};
        for(auto const &[p, b] : e.blocks) {
          if(at >= offset && at < offset + b.size()) {
            std::cerr << " address 0x" << std::hex << (p + at - offset) << std::dec;
          }
          offset += b.size();
        }
        std::cerr << '\n';
        for(size_t j{at}; j < std::min(at + 32, std::min(w.data.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{w.data[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " player sensor operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
