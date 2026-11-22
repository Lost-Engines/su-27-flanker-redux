#include <cstdlib>
#include <fstream>
#include <iostream>
#include "resources/game_data.h"
#include "simulation/detail/presentation.h"

namespace {
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::narrow16;
bytes read(std::istream &stream, size_t count) {
  if(count > 1048576) {
    throw format_error{"oversized presentation fixture"};
  }
  bytes b(count);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated presentation fixture"};
  }
  return b;
}
uint32_t word(std::istream &stream) {
  auto const b{read(stream, 4)};
  return binary_view{b}.read<uint32_t>(0);
}
} // anonymous namespace
int main(int argc, char **argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_presentation_check ASSETS FIXTURE"};
    }
    game_data const data{argv[1]};
    std::ifstream in{argv[2], std::ios::binary};
    if(read(in, 4) != bytes{'P', 'R', 'P', '1'}) {
      throw format_error{"not a presentation fixture"};
    }
    size_t count{0};
    while(in.peek() != std::char_traits<char>::eof()) {
      auto const ms{narrow16(word(in))};
      auto const blocks{word(in)};
      if(blocks > 256) {
        throw format_error{"too many fixture blocks"};
      }
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      std::map<uint32_t, bytes> expected;
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const a{word(in)};
        auto const n{word(in)};
        e.blocks.emplace(a, read(in, n));
        expected.emplace(a, read(in, n));
      }
      flanker::simulation::detail::prepare_presentation(e, ms);
      for(auto const &[a, b] : expected) {
        if(e.blocks.at(a) != b) {
          auto const &actual{e.blocks.at(a)};
          size_t i{0};
          while(i < b.size() && b[i] == actual[i]) {
            ++i;
          }
          std::cerr << "presentation case " << count << " differs at " << std::hex << a + i << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      ++count;
    }
    std::cout << count << " complete presentation passes matched original state\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
