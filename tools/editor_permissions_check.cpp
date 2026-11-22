#include <cstdlib>
#include <iostream>
#include "editor/mission_rules.h"

int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::format_error;
  using flanker::read_file;
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_editor_permissions_check FIXTURE"};
    }
    auto const raw{read_file(argv[1])};
    binary_reader r{binary_view{raw}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "EPR1") {
      throw format_error{"invalid permission fixture"};
    }
    size_t count{0};
    while(r.remaining()) {
      if(r.read<uint8_t>() == 0) {
        auto const flags{r.read<uint16_t>()};
        auto const kind{r.read<uint8_t>()};
        auto const side{r.read<uint8_t>()};
        auto const leader{r.read<uint8_t>()};
        auto const own{r.read<uint8_t>()};
        auto const classification{r.read<uint8_t>()};
        if(flanker::editor::classify_object(flags, kind, side, leader, own, classification) != r.read<uint16_t>()) {
          throw format_error{"classification differs"};
        }
      } else {
        auto const length{r.read<uint8_t>()};
        auto const source{r.take(length)};
        auto const expected{r.take(length)};
        if(!std::ranges::equal(flanker::editor::encode_password(std::string{source.begin(), source.end()}), expected)) {
          throw format_error{"password differs"};
        }
      }
      ++count;
    }
    std::cout << count << " native classification and password cases matched\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
