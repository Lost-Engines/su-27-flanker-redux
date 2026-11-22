#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/task_queue.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
bytes read(std::ifstream &stream, size_t const n) {
  if(n > 1048576) {
    throw format_error{"task fixture too large"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated task fixture"};
  }
  return b;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_task_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'T', 'S', 'K', '1'}) {
      throw format_error{"not a TSK1 fixture"};
    }
    std::array<size_t, 2> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader input{binary_view{before}};
      auto const kind{input.read<uint32_t>()};
      auto const task{input.read<uint32_t>()};
      auto const delay{input.read<uint32_t>()};
      auto const count{input.read<uint32_t>()};
      if(count > 1024) {
        throw format_error{"too many tasks"};
      }
      std::map<uint32_t, std::array<uint32_t, 3>> returns;
      std::map<uint32_t, size_t> calls;
      for(uint32_t j{0}; j < count; ++j) {
        auto p{input.read<uint32_t>()};
        returns[p] = {input.read<uint32_t>(), input.read<uint32_t>(), input.read<uint32_t>()};
      }
      flanker::simulation::detail::world_state e{image};
      e.blocks.clear();
      auto const block_count{input.read<uint32_t>()};
      if(block_count > 1024) {
        throw format_error{"too many task blocks"};
      }
      for(uint32_t j{0}; j < block_count; ++j) {
        auto const p{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      input.done();
      flanker::simulation::detail::task_queue queue{e};
      std::vector<std::array<uint32_t, 3>> events;
      queue.run = [&](uint32_t p){
        auto const result{returns.at(p).at(calls[p]++)};
        events.push_back({1, p, result});
        return result;
      };
      queue.release = [&](uint32_t p){events.push_back({2, p, 0});};
      if(kind == 0) {
        queue.schedule(task, delay);
      } else if(kind == 1) {
        queue.advance();
      } else {
        throw format_error{"unknown task operation"};
      }
      bytes actual;
      for(auto const &[p, b] : e.blocks) {
        actual.insert(actual.end(), b.begin(), b.end());
      }
      auto const append{[&](uint32_t value){
        for(size_t i{0}; i < 4; ++i) {
          actual.push_back(static_cast<uint8_t>(value >> (i * 8)));
        }
      }};
      append(queue.next_deadline());
      append(static_cast<uint32_t>(events.size()));
      for(auto const &ev : events) {
        for(auto v : ev) {
          append(v);
        }
      }
      if(actual != expected) {
        std::cerr << "task operation " << kind << " case " << counts.at(kind) << " differs\n";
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
