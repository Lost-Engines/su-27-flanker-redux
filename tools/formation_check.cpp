#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "resources/game_data.h"
#include "simulation/detail/ai_aircraft.h"
#include "simulation/detail/formation.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::narrow16;
struct writer {
  bytes data;
  template<typename type> void put(type v) {
    for(size_t i{0}; i < sizeof(type); ++i) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(v) >> (i * 8)));
    }
  }
  void append(std::span<uint8_t const> b) {
    data.insert(data.end(), b.begin(), b.end());
  }
};
bytes read(std::ifstream &stream, size_t count) {
  if(count > 1048576) {
    throw format_error{"formation fixture too large"};
  }
  bytes result(count);
  stream.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated formation fixture"};
  }
  return result;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_formation_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table angles;
    auto const raw_angles{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{raw_angles}.read<uint16_t>(i * 2);
    }
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'F', 'C', 'H', '1'}) {
      throw format_error{"not an FCH1 fixture"};
    }
    std::array<size_t, 10> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 8)};
      binary_view h{header};
      auto const before{read(stream, h.read<uint32_t>(0))};
      auto const expected{read(stream, h.read<uint32_t>(4))};
      binary_reader input{binary_view{before}};
      auto const kind{input.read<uint32_t>()};
      auto const actor{input.read<uint32_t>()};
      auto const parameter{input.read<uint32_t>()};
      auto const second{input.read<uint32_t>()};
      auto const actor_count{input.read<uint32_t>()};
      if(actor_count > 1024) {
        throw format_error{"too many formation actors"};
      }
      std::vector<uint32_t> actors;
      for(uint32_t i{0}; i < actor_count; ++i) {
        actors.push_back(input.read<uint32_t>());
      }
      auto const count{input.read<uint32_t>()};
      if(count > 1024) {
        throw format_error{"too many formation blocks"};
      }
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      std::vector<uint32_t> addresses;
      for(uint32_t i{0}; i < count; ++i) {
        auto const p{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
        addresses.push_back(p);
      }
      input.done();
      // The native fixtures supply ID lookup as an interface. Seed the real C++
      // registry and restore its temporary links before comparing actor bytes.
      e.blocks.emplace(0x482458, bytes(1024));
      e.blocks.emplace(0x4645f0, bytes(4));
      std::vector<uint32_t> links;
      for(auto p : actors) {
        links.push_back(e.get<uint32_t>(p + 12));
        uint32_t const bucket{0x482458 + flanker::simulation::detail::world_state::bucket(e.get<int16_t>(p + 16)) * 4U};
        e.put<uint32_t>(p + 12, e.get<uint32_t>(bucket));
        e.put<uint32_t>(bucket, p);
      }
      std::vector<uint32_t> nodes;
      e.allocate = [&](size_t size){
        if(size != 12) {
          throw format_error{"unexpected formation allocation"};
        }
        uint32_t const p{0x2f000000 + static_cast<uint32_t>(nodes.size()) * 16};
        nodes.push_back(p);
        return p;
      };
      flanker::simulation::detail::ai_aircraft ai{e, actor, angles};
      std::vector<std::array<int32_t, 5>> events;
      ai.enter_waypoint = [&](int32_t value){events.push_back({1, value, 0, 0, 0});};
      ai.player_wingman = [&](int32_t value){events.push_back({3, value, 0, 0, 0});};
      uint32_t result{0};
      switch(kind) {
      case 0:
        result = flanker::simulation::detail::formation_root(e, actor);
        break;
      case 1:
        result = flanker::simulation::detail::formation_tail(e, actor);
        break;
      case 2:
        result = flanker::simulation::detail::formation_follower(e, actor);
        break;
      case 3:
        result = static_cast<uint32_t>(flanker::simulation::detail::formation_depth(e, actor));
        break;
      case 4:
        flanker::simulation::detail::leave_formation(e, actor, narrow16(parameter));
        break;
      case 5:
        flanker::simulation::detail::detach_formation(e, actor, narrow16(parameter));
        break;
      case 6:
        result = static_cast<uint32_t>(ai.takeoff());
        break;
      case 7:
        {
        auto const p{e.get<uint32_t>(actor + 0x103) + static_cast<uint32_t>(e.get<int16_t>(actor + 0xff)) * 18};
        result = static_cast<uint32_t>(ai.release_formation(e.vector<int32_t>(p), e.get<int16_t>(p + 14)));
        break;
      }
      case 8:
        result = static_cast<uint32_t>(ai.special_manoeuvre());
        break;
      case 9:
        result = flanker::simulation::detail::request_follower(e, actor, narrow16(parameter), narrow16(second));
        break;
      default:
        throw format_error{"unknown formation operation"};
      }
      for(auto node : nodes) {
        events.push_back({2, e.get<int16_t>(node + 4), e.get<int16_t>(node + 6), e.get<int16_t>(node + 8), e.get<int16_t>(node + 10)});
      }
      for(size_t i{0}; i < actors.size(); ++i) {
        e.put<uint32_t>(actors[i] + 12, links[i]);
      }
      writer out;
      out.put(result);
      for(auto p : addresses) {
        out.append(e.blocks.at(p));
      }
      out.put<uint32_t>(static_cast<uint32_t>(events.size()));
      for(auto const &event : events) {
        for(auto value : event) {
          out.put(value);
        }
      }
      if(out.data != expected) {
        size_t offset{0};
        while(offset < std::min(out.data.size(), expected.size()) && out.data[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "formation kind " << kind << " case " << counts.at(kind) << " differs at " << offset << '\n';
        for(size_t j{offset}; j < std::min(offset + 16, std::min(out.data.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{out.data[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++counts.at(kind);
    }
    for(size_t i{0}; i < counts.size(); ++i) {
      std::cout << "kind " << i << ": " << counts[i] << " matched\n";
    }
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
