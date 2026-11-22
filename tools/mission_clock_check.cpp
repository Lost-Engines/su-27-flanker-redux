#include <cstdlib>
#include <iostream>
#include "render/mission_clock.h"

int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::format_error;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::mission_clock;
  using flanker::read_file;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_mission_clock_check ASSETS FIXTURE"};
    }
    game_data data{argv[1]};
    mission_clock clock{data};
    auto const raw{read_file(argv[2])};
    binary_reader r{binary_view{raw}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "MCK1") {
      throw format_error{"invalid clock fixture"};
    }
    framebuffer frame;
    size_t count{0};
    while(r.remaining()) {
      auto const ticks{r.read<uint32_t>()};
      bool const centred{r.read<uint32_t>() != 0};
      std::ranges::copy(r.take(frame.pixels.size()), frame.pixels.begin());
      auto const expected{r.take(frame.pixels.size())};
      clock.draw(frame, ticks, centred);
      if(!std::ranges::equal(frame.pixels, expected)) {
        throw format_error{"clock pixels differ at case " + std::to_string(count)};
      }
      ++count;
    }
    std::cout << count << " complete native clock frames matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
