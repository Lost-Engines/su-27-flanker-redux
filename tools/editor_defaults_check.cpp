#include <cstdlib>
#include <iostream>
#include "editor/defaults.h"
#include "resources/game_data.h"
int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_editor_defaults_check ASSETS FIXTURE"};
    }
    game_data const data{argv[1]};
    auto const raw{read_file(argv[2])};
    binary_reader reader{binary_view{raw}};
    auto const magic{reader.take(4)};
    if(std::string{magic.begin(), magic.end()} != "EDF1") {
      throw format_error{"invalid fixture"};
    }
    if(!std::ranges::equal(flanker::editor::default_header(), reader.take(39))) {
      throw format_error{"header defaults differ"};
    }
    if(!std::ranges::equal(flanker::editor::default_weather(data.trigonometry).payload, reader.take(52))) {
      throw format_error{"weather defaults differ"};
    }
    reader.done();
    std::cout << "Native new-mission header and all weather bytes matched\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
