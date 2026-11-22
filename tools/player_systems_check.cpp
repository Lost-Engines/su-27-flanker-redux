#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/player_aircraft.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
bytes read(std::ifstream &stream, size_t const n) {
  if(n > 1048576) {
    throw format_error{"player systems fixture too large"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated player systems fixture"};
  }
  return b;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_player_systems_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::simulation::weapon_catalogue const weapons{data.image};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'P', 'S', 'Y', '1'}) {
      throw format_error{"not a PSY1 fixture"};
    }
    std::array<size_t, 4> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader input{binary_view{before}};
      auto const kind{input.read<uint32_t>()};
      auto const parameter{input.read<uint32_t>()};
      auto const case_number{input.read<uint32_t>()};
      flanker::simulation::detail::actor_event const message{input.read<int16_t>(), input.read<int16_t>(), input.read<int16_t>(), input.read<int16_t>()};
      auto const actor_count{input.read<uint32_t>()};
      if(actor_count > 1024) {
        throw format_error{"too many player fixture actors"};
      }
      std::vector<uint32_t> actors;
      for(uint32_t j{0}; j < actor_count; ++j) {
        actors.push_back(input.read<uint32_t>());
      }
      std::array<int32_t, 6> returns;
      for(auto &v : returns) {
        v = input.read<int32_t>();
      }
      auto const block_count{input.read<uint32_t>()};
      if(block_count > 1024) {
        throw format_error{"too many player fixture blocks"};
      }
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      for(uint32_t j{0}; j < block_count; ++j) {
        auto const p{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      input.done();
      auto hash{e.mutable_bytes(0x482458, 1024)};
      bytes const old_hash{hash.begin(), hash.end()};
      std::ranges::fill(hash, 0);
      std::vector<uint32_t> old_links;
      for(auto p : actors) {
        old_links.push_back(e.get<uint32_t>(p + 12));
        auto const bucket{0x482458 + flanker::simulation::detail::world_state::bucket(e.get<int16_t>(p + 16)) * 4U};
        e.put<uint32_t>(p + 12, e.get<uint32_t>(bucket));
        e.put<uint32_t>(bucket, p);
      }
      std::vector<std::array<int32_t, 6>> events;
      int32_t draws{0};
      flanker::simulation::detail::player_aircraft player{e, data, weapons};
      player.request = [&](flanker::simulation::detail::player_request request, std::span<int32_t const> args){
        if(args.size() > 5) {
          throw format_error{"too many player callback arguments"};
        }
        std::array<int32_t, 6> event{static_cast<int32_t>(request)};
        std::ranges::copy(args, event.begin() + 1);
        events.push_back(event);
        using operation = flanker::simulation::detail::player_request;
        switch(request) {
        case operation::contact:
          return returns[0];
        case operation::terrain:
          return returns[1];
        case operation::ground_warning:
          return returns[2];
        case operation::assigned:
          return returns[3];
        case operation::tail:
          return returns[4];
        case operation::wingman_payload:
          return returns[5];
        default:
          return 0;
        }
      };
      player.random = [&](int16_t bound){
        events.push_back({31, bound});
        return static_cast<int16_t>((static_cast<int32_t>(case_number) * 37 + draws++ * 17) % std::max(1, int{bound}));
      };
      int32_t result{0};
      if(kind == 0) {
        result = player.systems_tick();
      } else if(kind == 1) {
        player.handle_event(message);
      } else if(kind == 2) {
        player.fail_systems(parameter);
      } else if(kind == 3) {
        player.system_key(parameter);
      } else {
        throw format_error{"unknown player systems operation"};
      }
      for(size_t j{0}; j < actors.size(); ++j) {
        e.put<uint32_t>(actors[j] + 12, old_links[j]);
      }
      std::ranges::copy(old_hash, hash.begin());
      bytes actual;
      for(auto const &[p, b] : e.blocks) {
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
        std::cerr << "player systems kind " << kind << " case " << case_number << " differs at " << offset;
        size_t start{0};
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
      ++counts.at(kind);
    }
    for(size_t j{0}; j < counts.size(); ++j) {
      std::cout << "kind " << j << ": " << counts[j] << " matched\n";
    }
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
