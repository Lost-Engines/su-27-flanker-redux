#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "resources/game_data.h"
#include "simulation/detail/object_contact.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::vector3i;
using flanker::vector3s;
bytes read(std::ifstream &stream, size_t const n) {
  if(n > 1048576) {
    throw format_error{"contact fixture too large"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated contact fixture"};
  }
  return b;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_object_contact_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'O', 'B', 'C', '1'}) {
      throw format_error{"not an OBC1 fixture"};
    }
    std::array<size_t, 2> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 12)};
      binary_view h{header};
      auto const kind{h.read<uint32_t>(0)};
      auto const before{read(stream, h.read<uint32_t>(4))};
      auto const expected{read(stream, h.read<uint32_t>(8))};
      binary_reader input{binary_view{before}};
      int32_t result{0};
      bytes actor_result;
      if(kind == 0) {
        vector3s extents;
        vector3i start;
        vector3i end;
        for(auto &v : extents) {
          v = input.read<int16_t>();
        }
        for(auto &v : start) {
          v = input.read<int32_t>();
        }
        for(auto &v : end) {
          v = input.read<int32_t>();
        }
        result = flanker::simulation::detail::box_sweep(extents, start, end);
      } else if(kind == 1) {
        auto const actor{input.read<uint32_t>()};
        auto const target{input.read<uint32_t>()};
        flanker::simulation::detail::world_state e{data.image};
        e.blocks.clear();
        for(auto p : {actor, target}) {
          auto const b{input.take(256)};
          e.blocks.emplace(p, bytes{b.begin(), b.end()});
        }
        auto const model{e.get<uint32_t>(target + 0x7f)};
        for(uint32_t p : {0x480330U, 0x4808e0U, 0x480608U}) {
          auto const b{input.take(2)};
          e.blocks.emplace(p + model * 2, bytes{b.begin(), b.end()});
        }
        result = flanker::simulation::detail::oriented_contact(e, actor, target);
        actor_result = e.blocks.at(actor);
      } else {
        throw format_error{"unknown contact operation"};
      }
      input.done();
      bytes actual;
      auto const u{static_cast<uint32_t>(result)};
      for(size_t j{0}; j < 4; ++j) {
        actual.push_back(static_cast<uint8_t>(u >> (j * 8)));
      }
      actual.insert(actual.end(), actor_result.begin(), actor_result.end());
      if(actual != expected) {
        size_t offset{0};
        while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "contact kind " << kind << " case " << counts.at(kind) << " differs at " << offset << '\n';
        return EXIT_FAILURE;
      }
      ++counts.at(kind);
    }
    std::cout << counts[0] << " box sweeps and " << counts[1] << " oriented contacts matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
