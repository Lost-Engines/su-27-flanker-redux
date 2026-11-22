#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/player_sensors.h"
#include "simulation/detail/weapon_deployment.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::vector3i;
bytes read(std::ifstream &stream, size_t const n) {
  if(n > 1048576) {
    throw format_error{"oversized sensor_tick fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated sensor_tick fixture"};
  }
  return b;
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_sensor_tick_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'S', 'T', 'K', '1'}) {
      throw format_error{"not a STK1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const state{r.read<uint32_t>()};
      auto const point{r.read<uint32_t>()};
      auto const origin{r.read<uint32_t>()};
      auto const direction{r.read<uint32_t>()};
      auto const visible{r.read<uint32_t>()};
      auto const target{r.read<uint32_t>()};
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many sensor_tick blocks"};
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
      flanker::simulation::detail::player_sensors sensor{e, state};
      std::vector<std::array<uint32_t, 12>> events;
      auto const record{[&](std::initializer_list<int64_t> values){
        if(values.size() > 12) {
          throw format_error{"oversized sensor event"};
        }
        std::array<uint32_t, 12> event{};
        size_t i{0};
        for(auto value : values) {
          event[i++] = static_cast<uint32_t>(value);
        }
        events.push_back(event);
      }};
      sensor.ground_visible = [&](vector3i const &a, vector3i const &b){
        record({0, a[0], a[1], a[2], b[0], b[1], b[2]});
        return visible != 0;
      };
      sensor.find_ground_target = [&](vector3i const &p, int32_t radius, uint16_t include, uint16_t exclude){
        record({1, p[0], p[2], radius, include, exclude});
        return target;
      };
      flanker::simulation::detail::weapon_deployment deployment{e};
      uint32_t serial{0};
      auto const allocate{[&]{return 0x2f000000U + (++serial * 4096U);}};
      deployment.projectile = [&](flanker::simulation::detail::projectile_request const &v){
        auto const p{allocate()};
        record({2 + static_cast<int>(v.kind), p, v.parent, v.target, v.definition, v.offset[0], v.offset[1], v.offset[2], v.direction[0], v.direction[1], v.direction[2]});
        record({6, p});
        return p;
      };
      deployment.trail = [&](uint32_t actor, uint8_t colour, uint8_t width, int32_t extent, uint8_t flags){
        auto const p{allocate()};
        record({5, p, actor, colour, width, extent, flags});
        record({6, p});
      };
      sensor.sound = [&](int32_t kind, int32_t volume){record({7, kind, volume});};
      sensor.visible = [&](uint32_t actor){
        record({8, actor});
        return visible != 0;
      };
      sensor.notify = [&](flanker::simulation::detail::actor_event const &v){
        record({9, static_cast<uint16_t>(v.sender), static_cast<uint16_t>(v.recipient), static_cast<uint16_t>(v.code), static_cast<uint16_t>(v.value)});
      };
      sensor.scan_complete = [&]{record({10});};
      sensor.camera_key = [&](uint32_t camera, uint32_t key){record({11, camera, key});};
      static_cast<void>(point);
      static_cast<void>(origin);
      static_cast<void>(direction);
      uint32_t result{0};
      if(op == 0) {
        sensor.initialise();
      } else if(op == 1) {
        sensor.clear_weapon_cues();
      } else if(op == 2) {
        sensor.tick(deployment);
      } else {
        throw format_error{"unknown sensor update operation"};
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
      append(result);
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
        std::cerr << "sensor_tick case " << count << " op " << op << " differs at " << at;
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
    std::cout << count << " sensor update operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
