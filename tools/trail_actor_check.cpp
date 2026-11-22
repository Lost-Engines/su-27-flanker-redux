#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/effects.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::narrow32;
using flanker::vector3s;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized trail fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated trail fixture"};
  }
  return b;
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_trail_actor_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'T', 'R', 'A', '1'}) {
      throw format_error{"not a TRA1 fixture"};
    }
    size_t count{0};
    size_t continued{0};
    flanker::simulation::detail::world_state e{image};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const actor{r.read<uint32_t>()};
      auto const parent{r.read<uint32_t>()};
      auto const colour{r.read<uint32_t>()};
      auto const width{r.read<uint32_t>()};
      auto const extent{r.read<uint32_t>()};
      auto const flags{r.read<uint32_t>()};
      auto const has_offset{r.read<uint32_t>()};
      auto const continuation{r.read<uint32_t>()};
      vector3s const offset{r.read<int16_t>(), r.read<int16_t>(), r.read<int16_t>()};
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many trail blocks"};
      }
      if(!continuation) {
        e.blocks.clear();
      } else {
        ++continued;
      }
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const n{r.read<uint32_t>()};
        auto const raw{r.take(n)};
        if(continuation && p == actor) {
          auto const &previous{e.blocks.at(p)};
          if(!std::ranges::equal(previous, raw)) {
            throw format_error{"continuous trail state changed between calls"};
          }
        } else {
          e.blocks.insert_or_assign(p, bytes{raw.begin(), raw.end()});
        }
      }
      r.done();
      flanker::simulation::detail::trail_actor trail{e, actor};
      uint32_t result{actor};
      if(op < 2) {
        trail.initialise(parent, static_cast<uint8_t>(colour), static_cast<uint8_t>(width), narrow32(extent), static_cast<uint8_t>(flags), has_offset ? std::optional{offset} : std::nullopt);
      } else if(op == 2) {
        trail.rebase();
        result = 0;
      } else if(op == 3) {
        result = static_cast<uint32_t>(trail.tick());
      } else {
        throw format_error{"unknown trail operation"};
      }
      bytes actual;
      for(auto const &[p, raw] : e.blocks) {
        actual.insert(actual.end(), raw.begin(), raw.end());
      }
      for(size_t j{0}; j < 4; ++j) {
        actual.push_back(static_cast<uint8_t>(result >> (j * 8)));
      }
      if(actual != expected) {
        size_t at{0};
        while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
          ++at;
        }
        std::cerr << "trail case " << count << " op " << op << " differs at " << at;
        size_t base{0};
        for(auto const &[p, raw] : e.blocks) {
          if(at >= base && at < base + raw.size()) {
            std::cerr << " address 0x" << std::hex << (p + at - base) << std::dec;
          }
          base += raw.size();
        }
        std::cerr << '\n';
        for(size_t j{at}; j < std::min(at + 16, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " trail transitions matched, including " << continued << " retained-state continuations\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
