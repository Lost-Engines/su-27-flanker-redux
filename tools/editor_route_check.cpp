#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "editor/aircraft_rules.h"
#include "flight/airports.h"
#include "resources/game_data.h"

int main(int argc, char **argv) {
  using flanker::aircraft_definition;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::editor_catalog;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  using flanker::vector3i;
  using flanker::waypoint;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_editor_route_check ASSETS FIXTURE"};
    }
    game_data data{argv[1]};
    editor_catalog catalogue{data.editor_image};
    flanker::flight::airports const airfields{data.image};
    std::array<vector3i, 6> airports;
    for(size_t j{0}; j < 6; ++j) {
      airports[j] = airfields.entries[j].centre;
    }
    auto const bytes{read_file(argv[2])};
    binary_reader reader{binary_view{bytes}};
    auto const magic{reader.take(4)};
    if(std::string{magic.begin(), magic.end()} != "EDR1") {
      throw format_error{"invalid route fixture"};
    }
    size_t count{0};
    while(reader.remaining()) {
      auto const before{reader.take(0x2c4)};
      auto const after{reader.take(0x2c4)};
      auto const changed{reader.read<uint16_t>()};
      auto const invalidated{reader.read<uint16_t>()};
      binary_view const raw{before};
      aircraft_definition a;
      a.type = raw.read<uint8_t>(13);
      a.initial_waypoint = raw.read<uint16_t>(0x2c1);
      for(size_t j{0}; j < raw.read<uint8_t>(16); ++j) {
        waypoint w;
        for(size_t k{0}; k < 3; ++k) {
          w.position[k] = raw.read<int32_t>(0x4e + j * 18 + k * 4);
        }
        w.speed = raw.read<int16_t>(0x5a + j * 18);
        w.command = raw.read<uint16_t>(0x5c + j * 18);
        w.argument = raw.read<uint16_t>(0x5e + j * 18);
        a.route.push_back(w);
      }
      auto const result{flanker::editor::validate_route(a, catalogue.aircraft.at(a.type).limits, airports, raw.read<int16_t>(0x2bf))};
      flanker::bytes actual{before.begin(), before.end()};
      auto const put{[&](size_t at, auto value){
        using T = decltype(value);
        auto bits{static_cast<std::make_unsigned_t<T>>(value)};
        for(size_t j{0}; j < sizeof(T); ++j) {
          actual[at + j] = static_cast<uint8_t>(bits >> (j * 8));
        }
      }};
      for(size_t j{0}; j < a.route.size(); ++j) {
        auto const &w{a.route[j]};
        for(size_t k{0}; k < 3; ++k) {
          put(0x4e + j * 18 + k * 4, w.position[k]);
        }
        put(0x5a + j * 18, w.speed);
        put(0x5c + j * 18, w.command);
        put(0x5e + j * 18, w.argument);
      }
      put(0x2bf, result.selected);
      put(0x2c1, a.initial_waypoint);
      auto const mismatch{std::ranges::mismatch(actual, after)};
      if(mismatch.in1 != actual.end() || changed != result.airport_moved || invalidated != result.map_invalidations) {
        throw format_error{"route correction differs at case " + std::to_string(count) + " byte " + std::to_string(mismatch.in1 - actual.begin())};
      }
      ++count;
    }
    std::cout << count << " complete native editor route corrections matched\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
