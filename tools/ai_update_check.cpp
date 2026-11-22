#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "resources/game_data.h"
#include "simulation/detail/ai_aircraft.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::decode_terrain;
using flanker::format_error;
using flanker::game_data;
using flanker::resource_bank;
using flanker::terrain_tile;
using flanker::vector3i;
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
    throw format_error{"AI update fixture too large"};
  }
  bytes result(count);
  stream.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated AI update fixture"};
  }
  return result;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_ai_update_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table angles;
    auto const angle_bytes{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{angle_bytes}.read<uint16_t>(i * 2);
    }
    resource_bank const alternate_archive{std::filesystem::path{argv[1]} / "terrain_legacy"};
    std::map<std::string, terrain_tile> alternate;
    for(auto const &[name, b] : alternate_archive.members()) {
      if(name.ends_with(".map")) {
        alternate.emplace(name, decode_terrain(b, name));
      }
    }
    std::array<flanker::flight::terrain_queries, 2> const terrains{flanker::flight::terrain_queries{data.terrain}, flanker::flight::terrain_queries{alternate}};
    std::ifstream stream{argv[2], std::ios::binary};
    auto const magic{read(stream, 4)};
    std::string const format{magic.begin(), magic.end()};
    if(format != "ATT1" && format != "AIP1") {
      throw format_error{"not an AI update fixture"};
    }
    std::array<size_t, 5> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 8)};
      binary_view h{header};
      auto const before{read(stream, h.read<uint32_t>(0))};
      auto const expected{read(stream, h.read<uint32_t>(4))};
      binary_reader input{binary_view{before}};
      writer out;
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      uint32_t const actor{0x2ff00000};
      uint32_t kind{4};
      if(format == "AIP1") {
        auto const b{input.take(input.read<uint32_t>())};
        e.blocks.emplace(actor, bytes{b.begin(), b.end()});
        auto const count{input.read<uint32_t>()};
        if(count > 1024) {
          throw format_error{"too many AI update blocks"};
        }
        for(uint32_t i{0}; i < count; ++i) {
          auto const p{input.read<uint32_t>()};
          auto const n{input.read<uint32_t>()};
          auto const block{input.take(n)};
          e.blocks.emplace(p, bytes{block.begin(), block.end()});
        }
        input.done();
        flanker::simulation::detail::ai_aircraft ai{e, actor, angles};
        std::vector<std::pair<uint32_t, int32_t>> events;
        ai.message = [&](int32_t value){events.emplace_back(1, value);};
        ai.enter_waypoint = [&](int32_t value){events.emplace_back(2, value);};
        out.put<uint32_t>(static_cast<uint32_t>(ai.prepare(terrains[0])));
        out.append(e.blocks.at(actor));
        for(auto const &[p, block] : e.blocks) {
          if(p != actor) {
            out.append(block);
          }
        }
        out.put<uint32_t>(static_cast<uint32_t>(events.size()));
        for(auto const &[type, value] : events) {
          out.put(type);
          out.put(value);
        }
      } else {
        auto const operation{input.read<uint32_t>()};
        auto const variant{input.read<uint32_t>()};
        kind = variant * 2 + operation;
        auto const &terrain{terrains.at(variant)};
        if(operation == 0) {
          vector3i start;
          vector3i end;
          for(auto &v : start) {
            v = input.read<int32_t>();
          }
          for(auto &v : end) {
            v = input.read<int32_t>();
          }
          out.put(terrain.maximum_along_segment(start, end));
          out.put<int32_t>(0);
        } else if(operation == 1) {
          auto const climb{input.read<int32_t>()};
          auto const held{input.read<int32_t>()};
          auto const minimum{input.read<int32_t>()};
          auto const b{input.take(input.read<uint32_t>())};
          e.blocks.emplace(actor, bytes{b.begin(), b.end()});
          flanker::simulation::detail::ai_aircraft ai{e, actor, angles};
          auto const [ticks, target]{ai.terrain_following(terrain, climb, held, minimum)};
          out.put(ticks);
          out.put(target);
        } else {
          throw format_error{"unknown AI terrain operation"};
        }
        input.done();
      }
      if(out.data != expected) {
        size_t offset{0};
        while(offset < std::min(out.data.size(), expected.size()) && out.data[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "AI update kind " << kind << " case " << counts.at(kind) << " differs at " << offset << '\n';
        for(size_t j{offset}; j < std::min(offset + 16, std::min(out.data.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{out.data[j]} << '/' << int{expected[j]} << '\n';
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
