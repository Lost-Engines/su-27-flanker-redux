#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "render/cockpit.h"

int main(int const argc, char const *const *const argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::cockpit_renderer;
  using flanker::format_error;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::read_file;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_instrument_pixels ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    cockpit_renderer cockpit{data};
    auto const file{read_file(argv[2], 256U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "IPX2") {
      throw format_error{"not an IPX2 file"};
    }
    auto const string{[](binary_reader &r){
      auto const size{r.read<uint32_t>()};
      auto const b{r.take(size)};
      return std::string{b.begin(), b.end()};
    }};
    size_t cases{0};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}};
      flanker::instruments::point const origin{input.read<int32_t>(), input.read<int32_t>()};
      cockpit.brightness(input.read<int32_t>());
      auto const count{input.read<uint32_t>()};
      if(count > 10000) {
        throw format_error{"excessive instrument command count"};
      }
      std::vector<flanker::instruments::command> list;
      for(size_t i{0}; i < count; ++i) {
        flanker::instruments::command c;
        c.kind = static_cast<flanker::instruments::command_kind>(input.read<uint32_t>());
        c.colour = input.read<uint8_t>();
        c.background = input.read<uint8_t>();
        c.mode = input.read<uint8_t>();
        for(auto &v : c.clip) {
          v = input.read<int32_t>();
        }
        c.style = input.read<int32_t>();
        c.offset = input.read<uint32_t>();
        c.font = input.read<uint32_t>();
        auto const points{input.read<uint32_t>()};
        for(size_t j{0}; j < points; ++j) {
          c.points.push_back({input.read<int32_t>(), input.read<int32_t>()});
        }
        c.asset = string(input);
        c.text = string(input);
        list.push_back(std::move(c));
      }
      input.done();
      auto const expected{r.take(640 * 480)};
      framebuffer frame;
      for(size_t i{0}; i < frame.pixels.size(); ++i) {
        frame.pixels[i] = static_cast<uint8_t>(i);
      }
      cockpit.commands(frame, list, origin);
      if(!std::ranges::equal(frame.pixels, expected)) {
        size_t count{0};
        for(size_t i{0}; i < expected.size(); ++i) {
          count += frame.pixels[i] != expected[i];
        }
        std::cerr << "pixel case " << cases << ": " << count << " differing pixels\n";
        return EXIT_FAILURE;
      }
      ++cases;
    }
    std::cout << cases << " instrument framebuffers matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
