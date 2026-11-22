#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/aircraft.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::narrow16;
struct writer {
  bytes data;
  template<typename type> void put(type value) {
    for(size_t i{0}; i < sizeof(type); ++i) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8)));
    }
  }
};
bytes read(std::ifstream &stream, size_t count) {
  if(count > 1048576) {
    throw format_error{"aircraft fixture record too large"};
  }
  bytes b(count);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated aircraft fixture"};
  }
  return b;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_aircraft_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::simulation::weapon_catalogue const weapons{data.image};
    std::ifstream stream{argv[2], std::ios::binary};
    auto const magic{read(stream, 4)};
    std::string const format{magic.begin(), magic.end()};
    if(format != "ASU1" && format != "AIM1" && format != "ACC1") {
      throw format_error{"not an aircraft fixture"};
    }
    std::array<size_t, 5> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 8)};
      binary_view h{header};
      auto const before{read(stream, h.read<uint32_t>(0))};
      auto const expected{read(stream, h.read<uint32_t>(4))};
      binary_reader input{binary_view{before}};
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      uint32_t kind{0};
      writer output;
      if(format == "ASU1" || format == "ACC1") {
        if(format == "ACC1") {
          kind = input.read<uint32_t>();
        }
        auto const actor{input.read<uint32_t>()};
        auto const definition{input.read<uint32_t>()};
        auto const descriptor{input.read<uint32_t>()};
        auto const position{input.read<uint32_t>()};
        auto const route{input.read<uint32_t>()};
        auto const leader{input.read<uint32_t>()};
        auto const heading{input.read<int32_t>()};
        auto const waypoint{input.read<int32_t>()};
        auto const count{input.read<uint32_t>()};
        if(count > 1024) {
          throw format_error{"too many aircraft fixture blocks"};
        }
        for(uint32_t i{0}; i < count; ++i) {
          auto const address{input.read<uint32_t>()};
          auto const size{input.read<uint32_t>()};
          auto const b{input.take(size)};
          e.blocks.emplace(address, bytes{b.begin(), b.end()});
        }
        input.done();
        if(format == "ASU1") {
          flanker::simulation::detail::initialise_aircraft(e, actor, e.vector<int32_t>(position), narrow16(heading), definition, e.blocks.at(descriptor), route, narrow16(waypoint), leader, data, weapons);
        } else if(kind < 2) {
          flanker::simulation::detail::construct_actor(e, actor, e.get<uint32_t>(definition), kind != 0);
        } else if(kind == 2) {
          flanker::simulation::detail::construct_aircraft(e, actor, definition);
        } else if(kind == 3) {
          flanker::simulation::detail::construct_ai_aircraft(e, actor, e.vector<int32_t>(position), narrow16(heading), definition, e.blocks.at(descriptor), route, narrow16(waypoint), leader, data, weapons);
        } else if(kind == 4) {
          flanker::simulation::detail::enter_aircraft_waypoint(e, actor, waypoint, weapons);
        } else {
          throw format_error{"unknown aircraft construction operation"};
        }
        output.put<uint32_t>(static_cast<uint32_t>(e.blocks.size()));
        for(auto const &[address, b] : e.blocks) {
          output.put(address);
          output.put<uint32_t>(static_cast<uint32_t>(b.size()));
          output.data.insert(output.data.end(), b.begin(), b.end());
        }
      } else {
        kind = input.read<uint32_t>();
        auto const milliseconds{input.read<int32_t>()};
        auto const enabled{input.read<uint32_t>()};
        auto const b{input.take(input.read<uint32_t>())};
        input.done();
        uint32_t const actor{0x20f00000};
        e.blocks.emplace(actor, bytes{b.begin(), b.end()});
        if(kind == 3) {
          flanker::simulation::detail::display_aircraft(e, actor, narrow16(milliseconds), enabled != 0);
        } else if(kind == 1 || kind == 2) {
          flanker::simulation::detail::move_aircraft(e, actor, kind == 2);
        } else {
          throw format_error{"unknown aircraft movement operation"};
        }
        output.data = e.blocks.at(actor);
      }
      if(output.data != expected) {
        size_t i{0};
        while(i < output.data.size() && i < expected.size() && output.data[i] == expected[i]) {
          ++i;
        }
        std::cerr << "aircraft kind " << kind << " case " << counts.at(kind) << " differs at byte " << i << '\n';
        for(size_t j{i}; j < std::min(i + 12, std::min(output.data.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{output.data[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++counts.at(kind);
    }
    for(size_t i{0}; i < counts.size(); ++i) {
      if(counts[i]) {
        std::cout << "kind " << i << ": " << counts[i] << " matched\n";
      }
    }
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
