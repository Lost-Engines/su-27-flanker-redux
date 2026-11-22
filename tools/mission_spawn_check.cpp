#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/mission_spawn.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::decode_mission;
using flanker::format_error;
using flanker::game_data;
using flanker::narrow16;
using flanker::narrow32;
using flanker::vector3i;
using flanker::vector3s;
bytes read(std::ifstream &stream, size_t const count) {
  if(count > 1048576) {
    throw format_error{"mission spawn fixture too large"};
  }
  bytes result(count);
  stream.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated mission spawn fixture"};
  }
  return result;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_mission_spawn_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::simulation::weapon_catalogue const weapons{data.image};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'M', 'S', 'P', '1'}) {
      throw format_error{"not an MSP1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 8)};
      binary_view h{header};
      auto const before{read(stream, h.read<uint32_t>(0))};
      auto const expected{read(stream, h.read<uint32_t>(4))};
      binary_reader input{binary_view{before}};
      auto const task{input.read<uint32_t>()};
      auto const case_number{input.read<uint32_t>()};
      std::array<uint32_t, 4> actors;
      for(auto &p : actors) {
        p = input.read<uint32_t>();
      }
      std::array<uint32_t, 3> storage{};
      if(task == 1) {
        for(auto &p : storage) {
          p = input.read<uint32_t>();
        }
      }
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      auto const blocks{input.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many mission spawn blocks"};
      }
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      input.done();
      std::vector<std::array<uint32_t, 16>> events;
      uint32_t allocated{0};
      auto const event{[&](std::initializer_list<uint32_t> values){
        std::array<uint32_t, 16> ev{};
        std::copy(values.begin(), values.end(), ev.begin());
        events.push_back(ev);
      }};
      e.allocate = [&](size_t size){
        if(task != 1 && size != 0x256) {
          throw format_error{"unexpected spawn allocation"};
        }
        auto const p{task == 1 ? storage.at(allocated++) : actors.at(allocated++)};
        event({1, static_cast<uint32_t>(size), p});
        return p;
      };
      e.log = [&](uint32_t a, uint32_t b, uint32_t c){event({8, a, b, c});};
      e.update_placement = [&](uint32_t p){event({9, p});};
      flanker::simulation::detail::mission_spawner spawn{e, data, weapons};
      spawn.release_data = [&](uint32_t p){event({2, p});};
      spawn.runway = [&](vector3i &pos, int16_t &heading, int32_t members, vector3s &spacing){
        event({3, static_cast<uint32_t>(pos[0]), static_cast<uint32_t>(pos[1]), static_cast<uint32_t>(pos[2]), static_cast<uint32_t>(members), 1});
        if(case_number % 7 == 0) {
          return false;
        }
        pos = {100000 + static_cast<int32_t>(case_number) * 13, 0, -200000 - static_cast<int32_t>(case_number) * 7};
        heading = narrow16((case_number * 149) % 16384);
        spacing = {3000, 0, -1700};
        return true;
      };
      spawn.player = [&](vector3i const &pos, int16_t heading, uint32_t definition, uint32_t descriptor, uint32_t route, int16_t index, uint32_t leader){
        event({4, static_cast<uint32_t>(pos[0]), static_cast<uint32_t>(pos[1]), static_cast<uint32_t>(pos[2]), static_cast<uint32_t>(heading), definition, descriptor, route, static_cast<uint32_t>(index), leader});
        uint32_t const p{0x481d50};
        e.put<uint32_t>(p, 0x45e0e8);
        e.set_vector(p + 0x25, pos);
        e.put<uint32_t>(p + 0x7f, e.get<uint32_t>(definition));
        e.put<uint32_t>(p + 0x87, 0x37008);
        e.put<uint8_t>(p + 0x12, e.get<uint8_t>(descriptor + 2));
        e.put<uint8_t>(p + 0xea, e.get<uint8_t>(descriptor + 1));
        e.put<uint32_t>(p + 0xfb, definition);
        e.put<uint32_t>(p + 0x171, leader);
        e.put<uint16_t>(p + 0x17b, leader ? 3 : 0);
      };
      spawn.player_view = [&]{event({5});};
      spawn.player_sound = [&]{event({6});};
      spawn.player_wingman = [&](int32_t member){event({7, static_cast<uint32_t>(member)});};
      uint32_t draws{0};
      spawn.random = [&](int16_t bound){
        event({11, static_cast<uint32_t>(bound)});
        return narrow16((actors[2] * 37 + draws++ * 17) % static_cast<uint32_t>(std::max(1, int{bound})));
      };
      spawn.register_side = [&](uint8_t side){event({10, side});};
      spawn.schedule = [&](uint32_t p, uint32_t delay){event({12, p, delay});};
      spawn.initial_spawn = [&](uint32_t p){event({13, p});};
      int32_t result;
      try {
        if(task == 1) {
          bytes file;
          auto const word{[&](uint16_t value){
            file.push_back(static_cast<uint8_t>(value));
            file.push_back(static_cast<uint8_t>(value >> 8));
          }};
          auto const version{e.get<uint32_t>(0x4643f8)};
          for(unsigned i{0}; i < 4; ++i) {
            file.push_back(static_cast<uint8_t>(version >> (i * 8)));
          }
          word(39);
          file.insert(file.end(), 39, 0);
          word(0);
          word(0);
          word(static_cast<uint16_t>(actors[1] + 2));
          word(1);
          auto const &record{e.blocks.at(actors[0])};
          file.insert(file.end(), record.begin(), record.end());
          word(0);
          auto const mission{decode_mission(file)};
          spawn.prepare(case_number, mission.aircraft.at(0));
          result = narrow32(case_number);
        } else if(task) {
          result = spawn.spawn(task);
        } else {
          auto pos{e.vector<int32_t>(actors[0])};
          auto heading{e.get<int16_t>(actors[1])};
          auto spacing{e.vector(actors[2])};
          result = flanker::simulation::detail::launch_runway(e, flanker::flight::airports{data.image}, data.trigonometry, pos, heading, static_cast<int32_t>(case_number), spacing);
          e.set_vector(actors[0], pos);
          e.put<int16_t>(actors[1], heading);
          e.set_vector(actors[2], spacing);
        }
      } catch(std::exception const &error) {
        std::cerr << "mission spawn case " << count << ": ";
        throw;
      }
      bytes actual;
      auto const append{[&](uint32_t value){
        for(size_t i{0}; i < 4; ++i) {
          actual.push_back(static_cast<uint8_t>(value >> (i * 8)));
        }
      }};
      append(static_cast<uint32_t>(result));
      append(allocated);
      for(auto const &[p, b] : e.blocks) {
        actual.insert(actual.end(), b.begin(), b.end());
      }
      append(static_cast<uint32_t>(events.size()));
      for(auto const &ev : events) {
        for(auto value : ev) {
          append(value);
        }
      }
      if(actual != expected) {
        size_t offset{0};
        while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "mission spawn case " << count << " differs at " << offset;
        size_t start{8};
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
    std::cout << count << " mission spawns matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
