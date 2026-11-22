#include <cstdlib>
#include <iostream>
#include "render/detail/cockpit_views.h"
#include "resources/game_data.h"

int main(int argc, char **argv) {
  using flanker::address_space;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  using flanker::vector3i;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_cockpit_view_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    auto const file{read_file(argv[2], 512U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "CVW1") {
      throw format_error{"not a CVW1 fixture"};
    }
    size_t cases{0};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()};
      auto const after_size{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}};
      binary_reader expected{binary_view{r.take(after_size)}};
      auto const kind{input.read<uint32_t>()};
      auto const key{input.read<uint32_t>()};
      auto const airport{input.read<uint32_t>()};
      auto const count{input.read<uint32_t>()};
      address_space e{data.image};
      if(count > 256) {
        throw format_error{"too many view fixture blocks"};
      }
      for(uint32_t i{0}; i < count; ++i) {
        auto const address{input.read<uint32_t>()};
        auto const length{input.read<uint32_t>()};
        auto const b{input.take(length)};
        e.blocks.emplace(address, bytes{b.begin(), b.end()});
      }
      input.done();
      flanker::detail::cockpit_views views{e, data.trigonometry};
      views.nearest_airport = [&](vector3i const &){return airport;};
      if(kind == 0x425aa1) {
        views.select(static_cast<int>(key));
      } else if(kind == 0x4265f8) {
        views.follow();
      } else {
        throw format_error{"unknown cockpit view operation"};
      }
      auto const regions{expected.read<uint32_t>()};
      for(uint32_t i{0}; i < regions; ++i) {
        auto const p{expected.read<uint32_t>()};
        auto const n{expected.read<uint32_t>()};
        auto const b{expected.take(n)};
        auto const actual{e.read_bytes(p, n)};
        for(uint32_t j{0}; j < n; ++j) {
          if(b[j] != actual[j]) {
            std::cerr << "case " << cases << " at 0x" << std::hex << p + j << std::dec << " actual " << int{actual[j]} << " expected " << int{b[j]} << '\n';
            return EXIT_FAILURE;
          }
        }
      }
      expected.done();
      ++cases;
    }
    std::cout << cases << " complete cockpit-view states and references matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
