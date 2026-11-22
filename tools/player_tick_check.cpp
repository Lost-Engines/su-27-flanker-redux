#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "flight/terrain_queries.h"
#include "simulation/detail/player_aircraft.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
bytes read(std::ifstream &stream, size_t const n) {
  if(n > 1048576) {
    throw format_error{"player sequence fixture too large"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated player sequence fixture"};
  }
  return b;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_player_tick_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::simulation::weapon_catalogue const weapons{data.image};
    flanker::flight::terrain_queries const terrain{data.terrain};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'P', 'T', 'C', '1'}) {
      throw format_error{"not a PTC1 fixture"};
    }
    size_t ticks{0};
    size_t moves{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 4)};
      auto const initial{read(stream, binary_view{h}.read<uint32_t>(0))};
      binary_reader input{binary_view{initial}};
      auto const profile{input.read<uint32_t>()};
      auto const blocks{input.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many player sequence blocks"};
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
      auto const raw_count{read(stream, 4)};
      auto const frames{binary_view{raw_count}.read<uint32_t>(0)};
      if(frames > 1000000) {
        throw format_error{"too many player sequence frames"};
      }
      std::vector<std::array<int32_t, 6>> events;
      int32_t contact{0};
      flanker::simulation::detail::player_aircraft player{e, data, weapons};
      player.environment.terrain_bound = [&](flanker::flight::detail::player_state const &p){return terrain.height_bound(p.vector<int32_t>(0x25));};
      player.environment.landing_surface = [](flanker::flight::detail::player_state const &){return 0x463388;};
      player.request = [&](flanker::simulation::detail::player_request request, std::span<int32_t const> args)->int32_t {
        if(args.size() > 5) {
          throw format_error{"too many player callback arguments"};
        }
        std::array<int32_t, 6> event{static_cast<int32_t>(request)};
        std::ranges::copy(args, event.begin() + 1);
        events.push_back(event);
        using operation = flanker::simulation::detail::player_request;
        switch(request) {
        case operation::contact:
          return contact;
        case operation::terrain:
          return terrain.height({args[1], 0, args[0]});
        case operation::navigation:
          player.navigation_tick();
          return 0;
        case operation::nav_next:
          player.next_navigation();
          return 0;
        case operation::autopilot:
          player.automatic_control();
          return 0;
        case operation::ground_warning:
          return player.ground_warning();
        default:
          return 0;
        }
      };
      for(uint32_t frame{0}; frame < frames; ++frame) {
        auto const params{read(stream, 32)};
        binary_view p{params};
        auto const tick{p.read<uint32_t>(0)};
        auto const key{p.read<uint32_t>(4)};
        e.put<uint32_t>(0x462b70, tick);
        e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) | p.read<uint32_t>(8));
        e.put<uint16_t>(0x462a32, e.get<uint16_t>(0x462a32) | p.read<uint32_t>(12));
        contact = p.read<int32_t>(16);
        auto const expected{read(stream, p.read<uint32_t>(20))};
        for(uint32_t j{0}; j < 4; ++j) {
          e.put<int16_t>(0x462a34 + j * 2, p.read<int16_t>(24 + j * 2));
        }
        events.clear();
        if(key) {
          player.system_key(key);
        }
        auto const result{player.main_tick()};
        if(result != 2) {
          for(uint32_t j{0}; j < (profile == 8 ? 1U : 8U); ++j) {
            player.movement_step(profile != 8);
            ++moves;
          }
        }
        bytes actual;
        for(auto const &[address, b] : e.blocks) {
          actual.insert(actual.end(), b.begin(), b.end());
        }
        auto const append{[&](uint32_t value){
          for(size_t j{0}; j < 4; ++j) {
            actual.push_back(static_cast<uint8_t>(value >> (j * 8)));
          }
        }};
        append(static_cast<uint32_t>(result));
        append(static_cast<uint32_t>(events.size()));
        for(auto const &event : events) {
          for(auto v : event) {
            append(static_cast<uint32_t>(v));
          }
        }
        if(actual != expected) {
          size_t offset{0};
          while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
            ++offset;
          }
          std::cerr << "player profile " << profile << " tick " << tick << " differs at " << offset;
          size_t start{0};
          for(auto const &[address, b] : e.blocks) {
            if(offset >= start && offset < start + b.size()) {
              std::cerr << " address 0x" << std::hex << (address + offset - start) << std::dec;
            }
            start += b.size();
          }
          std::cerr << '\n';
          for(size_t j{offset}; j < std::min(offset + 32, std::min(actual.size(), expected.size())); ++j) {
            std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
          }
          return EXIT_FAILURE;
        }
        ++ticks;
      }
      std::cout << "profile " << profile << ": " << frames << " full ticks matched\n";
    }
    std::cout << ticks << " full player ticks and " << moves << " movements matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
