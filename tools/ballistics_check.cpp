#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/ballistics.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
bytes read(std::ifstream &stream, size_t count) {
  if(count > 4096) {
    throw format_error{"ballistics fixture too large"};
  }
  bytes result(count);
  stream.read(reinterpret_cast<char *>(result.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated ballistics fixture"};
  }
  return result;
}
template<typename type> std::array<type, 3> vector(binary_reader &input) {
  return {input.read<type>(), input.read<type>(), input.read<type>()};
}
struct writer {
  bytes data;
  template<typename type> void put(type v) {
    for(size_t i{0}; i < sizeof(type); ++i) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(v) >> (i * 8)));
    }
  }
  template<typename type> void append(std::array<type, 3> const &v) {
    for(auto x : v) {
      put(x);
    }
  }
};
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_ballistics_check FIXTURES"};
    }
    std::ifstream stream{argv[1], std::ios::binary};
    if(read(stream, 4) != bytes{'B', 'A', 'L', '1'}) {
      throw format_error{"not a BAL1 fixture"};
    }
    std::array<size_t, 2> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 12)};
      binary_view h{header};
      auto const kind{h.read<uint32_t>(0)};
      auto const before{read(stream, h.read<uint32_t>(4))};
      auto const expected{read(stream, h.read<uint32_t>(8))};
      binary_reader input{binary_view{before}};
      writer actual;
      auto const position{vector<int32_t>(input)};
      auto const velocity{vector<int16_t>(input)};
      if(kind == 0) {
        auto const result{flanker::simulation::predict_bomb(position, velocity, input.read<uint32_t>())};
        actual.put(result.ticks);
        for(auto const &v : result.impacts) {
          actual.append(v);
        }
      } else if(kind == 1) {
        auto const target{vector<int32_t>(input)};
        auto const movement{vector<int16_t>(input)};
        auto const rates{vector<int16_t>(input)};
        auto const flags{input.read<uint32_t>()};
        auto const speed{input.read<int16_t>()};
        auto const [direction, ticks]{flanker::simulation::gun_lead(position, velocity, target, movement, rates, flags, speed)};
        actual.put<int32_t>(ticks);
        actual.append(direction);
      } else {
        throw format_error{"unknown ballistics operation"};
      }
      input.done();
      if(actual.data != expected) {
        std::cerr << "ballistics kind " << kind << " case " << counts.at(kind) << " differs\n";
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
