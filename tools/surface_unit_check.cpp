#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/surface_units.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
bytes read(std::ifstream &s, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized surface unit fixture"};
  }
  bytes b(n);
  s.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!s) {
    throw format_error{"truncated surface unit fixture"};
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
      throw std::invalid_argument{"usage: flanker_surface_unit_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::flight::terrain_queries terrain{data.terrain};
    auto const &image{data.image};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'S', 'U', 'F', '1'}) {
      throw format_error{"not an SUF1 fixture"};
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
      auto const definition{r.read<uint32_t>()};
      auto const mounts{r.read<uint32_t>()};
      auto const trackers{r.read<uint32_t>()};
      auto const missile{r.read<uint32_t>()};
      auto const shell{r.read<uint32_t>()};
      auto const trail{r.read<uint32_t>()};
      flanker::simulation::detail::world_state e{image};
      e.blocks.clear();
      auto const n{r.read<uint32_t>()};
      auto const descriptor{r.take(21)};
      if(n > 1024) {
        throw format_error{"too many weapon blocks"};
      }
      for(uint32_t j{0}; j < n; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const len{r.read<uint32_t>()};
        auto const b{r.take(len)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      r.done();
      size_t allocations{0};
      e.allocate = [&](size_t size){
        if(op == 0) {
          auto const p{allocations++ ? trackers : mounts};
          if(size > e.blocks.at(p).size()) {
            throw format_error{"surface unit array allocation outside fixture"};
          }
          return p;
        }
        auto const p{0x2ff00000 + static_cast<uint32_t>(allocations++) * 4096};
        e.blocks.emplace(p, bytes(size));
        return p;
      };
      angle_table angles;
      for(uint32_t j{0}; j < angles.size(); ++j) {
        angles[j] = e.get<uint16_t>(0x462658 + j * 2);
      }
      flanker::simulation::detail::scenery_store scenery{e, data, terrain};
      flanker::simulation::detail::surface_sensors sensors{e, angles};
      flanker::simulation::detail::surface_weapons weapons{e};
      std::vector<std::array<uint32_t, 12>> events;
      auto const record{[&](std::initializer_list<int64_t> values){
        std::array<uint32_t, 12> event{};
        size_t j{0};
        for(auto v : values) {
          event[j++] = static_cast<uint32_t>(v);
        }
        events.push_back(event);
      }};
      weapons.register_actor = [&](uint32_t actor){record({0, actor});};
      weapons.schedule_reload = [&](int16_t id, uint32_t mount, int32_t delay){record({4, id, mount, delay});};
      weapons.trail = [&](uint32_t parent, uint8_t colour, uint8_t width, int32_t extent, uint8_t flags){
        record({3, parent, colour, width, extent, flags});
        return trail;
      };
      weapons.projectile = [&](flanker::simulation::detail::surface_shot const &shot){
        auto const &v{shot.direction};
        if(shot.missile) {
          auto const &o{shot.offset};
          record({1, shot.owner, o[0], o[1], o[2], v[0], v[1], v[2], shot.target, shot.weapon, shot.option});
          return missile;
        }
        auto const &p{shot.position};
        record({2, v[0], v[1], v[2], p[0], p[1], p[2], shot.weapon, shot.owner, shot.lifetime});
        return shell;
      };
      sensors.notify = [&](flanker::simulation::detail::actor_event const &v){record({5, v.sender, v.recipient, v.code, v.value});};
      uint32_t draws{0};
      sensors.random = [&](uint16_t bound){
        record({6, bound});
        return static_cast<int32_t>((case_id * 37 + draws++ * 17) % std::max(1U, uint32_t{bound}));
      };
      sensors.line_of_sight = [&](uint32_t owner, uint32_t target){
        record({7, owner, target});
        return (e.get<int16_t>(target + 0x10) + static_cast<int64_t>(case_id)) % 7 != 0;
      };
      flanker::simulation::detail::surface_unit unit{e, state, data.trigonometry, scenery, sensors, weapons};
      uint32_t result{0};
      try {
        switch(op) {
        case 0:
          unit.initialise(definition, descriptor);
          result = state;
          break;
        case 1:
          unit.scan_and_assign();
          break;
        case 2:
          result = static_cast<uint32_t>(unit.tick());
          break;
        default:
          throw format_error{"unknown surface unit operation"};
        }
      } catch(std::exception const &error) {
        throw format_error{"surface unit case " + std::to_string(count) + " op " + std::to_string(op) + ": " + error.what()};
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
        std::cerr << "surface unit case " << count << " op " << op << " differs at " << at << " size " << actual.size() << '/' << expected.size();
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
    std::cout << count << " surface unit operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
