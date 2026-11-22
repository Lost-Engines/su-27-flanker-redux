#include <cstdlib>
#include <iostream>
#include "simulation/detail/scenery_history.h"

namespace {
using flanker::bytes;
void word(bytes &b, uint32_t v) {
  for(int j{0}; j < 4; ++j) {
    b.push_back(static_cast<uint8_t>(v >> (8 * j)));
  }
}
void blocks(bytes &b, flanker::simulation::detail::world_state const &e) {
  word(b, static_cast<uint32_t>(e.blocks.size()));
  for(auto const &[p, raw] : e.blocks) {
    word(b, p);
    word(b, static_cast<uint32_t>(raw.size()));
    b.insert(b.end(), raw.begin(), raw.end());
  }
}
}
int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_scenery_history_check ASSETS FIXTURE"};
    }
    game_data data{argv[1]};
    flanker::flight::terrain_queries terrain{data.terrain};
    auto const input{read_file(argv[2], 128U * 1024U * 1024U)};
    binary_reader r{binary_view{input}};
    auto magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "HST1") {
      throw format_error{"not an HST1 fixture"};
    }
    size_t count{0};
    while(r.remaining()) {
      auto const n{r.read<uint32_t>()};
      auto const m{r.read<uint32_t>()};
      binary_reader in{binary_view{r.take(n)}};
      auto const expected{r.take(m)};
      auto const op{in.read<uint32_t>()};
      auto const record{in.read<uint32_t>()};
      auto const payload{in.take(in.read<uint32_t>())};
      std::vector<std::array<uint32_t, 2>> allocations;
      for(auto c{in.read<uint32_t>()}; c; --c) {
        allocations.push_back({in.read<uint32_t>(), in.read<uint32_t>()});
      }
      auto const actor{in.read<uint32_t>()};
      flanker::simulation::detail::scenery_cell const key{in.read<uint16_t>(), in.read<uint16_t>()};
      auto const table{in.read<uint32_t>()};
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      for(auto c{in.read<uint32_t>()}; c; --c) {
        auto const p{in.read<uint32_t>()};
        auto const raw{in.take(in.read<uint32_t>())};
        e.blocks.emplace(p, bytes{raw.begin(), raw.end()});
      }
      in.done();
      size_t allocated{0};
      e.allocate = [&](size_t size){
        auto const &a{allocations.at(allocated++)};
        if(size != a[1]) {
          throw format_error{"history allocation size mismatch"};
        }
        return a[0];
      };
      flanker::simulation::detail::scenery_store scenery{e, data, terrain};
      std::vector<std::array<uint32_t, 3>> calls;
      scenery.lookup = [&](auto q, int mode){
        calls.push_back({q[0], q[1], static_cast<uint32_t>(mode)});
        return q == key ? table : 0U;
      };
      scenery.allocate_actor = [&](size_t size){
        if(size != 191) {
          throw format_error{"history actor allocation size"};
        }
        e.put(actor + 4, 0x1c42);
        return actor;
      };
      e.update_placement = [&](uint32_t a){calls.push_back({a, 0, 0});};
      flanker::simulation::detail::scenery_history history{e, scenery, data.trigonometry};
      bytes output;
      if(op < 2) {
        auto const kind{static_cast<uint16_t>(op == 0 ? 21 : 22)};
        if(history.remember(kind, payload) != record) {
          throw format_error{"history address mismatch"};
        }
        auto const saved{history.records()};
        if(saved.size() != 1) {
          throw format_error{"history list length"};
        }
        output = {22, 0, static_cast<uint8_t>(saved[0].kind), 0};
        output.insert(output.end(), saved[0].payload.begin(), saved[0].payload.end());
      } else if(op == 2) {
        history.apply_blast(record);
      } else if(op == 3) {
        history.restore_surface(payload);
      } else {
        throw format_error{"unknown history fixture operation"};
      }
      bytes actual;
      blocks(actual, e);
      word(actual, static_cast<uint32_t>(output.size()));
      actual.insert(actual.end(), output.begin(), output.end());
      word(actual, static_cast<uint32_t>(calls.size()));
      for(auto const &c : calls) {
        for(auto v : c) {
          word(actual, v);
        }
      }
      if(!std::ranges::equal(actual, expected)) {
        size_t offset{0};
        while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "history case " << count << " op " << op << " mismatch at " << offset << " sizes " << actual.size() << '/' << expected.size() << '\n';
        size_t base{4};
        for(auto const &[p, b] : e.blocks) {
          base += 8;
          if(offset >= base && offset < base + b.size()) {
            std::cerr << "address " << std::hex << p + offset - base << std::dec << '\n';
          }
          base += b.size();
        }
        for(size_t j{offset}; j < std::min({offset + 16, actual.size(), expected.size()}); ++j) {
          std::cerr << j << ':' << int{actual[j]} << '/' << int{expected[j]} << ' ';
        }
        std::cerr << '\n';
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " original saved scenery operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
