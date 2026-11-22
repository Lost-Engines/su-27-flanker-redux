#include <cstdlib>
#include <iostream>
#include "render/detail/tactical_map.h"
#include "resources/game_data.h"

int main(int argc, char **argv) {
  using flanker::address_space;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_tactical_map_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    auto const file{read_file(argv[2], 1024U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "MAP1") {
      throw format_error{"not a MAP1 fixture"};
    }
    std::array<size_t, 3> cases{};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()};
      auto const after_size{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}};
      binary_reader expected{binary_view{r.take(after_size)}};
      auto const kind{input.read<uint32_t>()};
      auto const key{input.read<uint32_t>()};
      auto const type{input.read<uint32_t>()};
      auto const count{input.read<uint32_t>()};
      address_space e{data.image};
      if(kind > 2 || count > 128) {
        throw format_error{"invalid map fixture header"};
      }
      for(uint32_t j{0}; j < count; ++j) {
        auto const a{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        e.blocks.emplace(a, bytes{b.begin(), b.end()});
      }
      input.done();
      flanker::detail::tactical_map_state map{e};
      std::optional<std::array<int32_t, 4>> marker;
      std::vector<uint32_t> visible;
      if(kind == 0) {
        map.key(static_cast<int>(key));
      } else if(kind == 1) {
        marker = map.marker(e.blocks.lower_bound(0x20000000)->first, type);
      } else {
        visible = map.visible([&](int16_t id){
          for(auto it{e.blocks.lower_bound(0x20000000)}; it != e.blocks.end(); ++it) {
            if(it->second.size() == 0x400 && e.get<int16_t>(it->first + 16) == id) {
              return it->first;
            }
          }
          return 0U;
        });
        e.put<uint8_t>(map.flags_address, e.get<uint8_t>(map.flags_address) & ~24U);
      }
      auto const regions{expected.read<uint32_t>()};
      for(uint32_t j{0}; j < regions; ++j) {
        auto const a{expected.read<uint32_t>()};
        auto const n{expected.read<uint32_t>()};
        auto const b{expected.take(n)};
        auto const actual{e.read_bytes(a, n)};
        for(uint32_t k{0}; k < n; ++k) {
          if(b[k] != actual[k]) {
            std::cerr << "kind " << kind << " case " << cases[kind] << " differs at 0x" << std::hex << a + k << std::dec << '\n';
            return EXIT_FAILURE;
          }
        }
      }
      auto const markers{expected.read<uint32_t>()};
      if(markers != static_cast<unsigned>(marker.has_value())) {
        throw format_error{"map marker presence mismatch"};
      }
      if(marker) {
        for(auto v : *marker) {
          if(v != expected.read<int32_t>()) {
            throw format_error{"map marker coordinates/symbol/colour differ"};
          }
        }
      }
      if(visible.size() != expected.read<uint32_t>()) {
        throw format_error{"map visible actor count differs"};
      }
      for(auto p : visible) {
        if(p != expected.read<uint32_t>()) {
          throw format_error{"map actor traversal differs"};
        }
      }
      expected.done();
      ++cases[kind];
    }
    std::cout << cases[0] << " map controls, " << cases[1] << " actor symbols/picks and " << cases[2] << " complete visibility traversals matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
