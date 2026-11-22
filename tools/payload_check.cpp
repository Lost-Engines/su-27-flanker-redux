#include <cstdlib>
#include <iostream>
#include "simulation/payloads.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::data_tables;
using flanker::format_error;
using flanker::read_file;
flanker::simulation::payloads read(binary_reader &input) {
  flanker::simulation::payloads p;
  p.changed = input.read<uint16_t>();
  p.selected = input.read<uint16_t>();
  p.selected_slot = input.read<int16_t>();
  for(auto &slot : p.slots) {
    slot.quantity = input.read<int16_t>();
    slot.weapon = input.read<uint16_t>();
  }
  return p;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_payload_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    flanker::simulation::weapon_catalogue const weapons{image};
    auto const bytes{read_file(argv[2])};
    binary_reader input{binary_view{bytes}};
    auto const magic{input.take(4)};
    if(std::string{magic.begin(), magic.end()} != "PYL1") {
      throw format_error{"not a payload fixture"};
    }
    std::array<size_t, 3> counts{};
    while(input.remaining()) {
      auto const kind{input.read<uint32_t>()};
      auto const argument{input.read<uint32_t>()};
      auto const count{input.read<uint32_t>()};
      auto p{read(input)};
      uint16_t result{0};
      if(kind == 0) {
        std::array<std::array<uint16_t, 2>, 12> pairs;
        for(size_t i{0}; i < pairs.size(); ++i) {
          pairs[i] = {static_cast<uint16_t>(p.slots[i].quantity), p.slots[i].weapon};
        }
        p = flanker::simulation::payloads::load(pairs, weapons);
      } else if(kind == 1) {
        result = p.select_class(argument, weapons, count);
      } else if(kind == 2) {
        result = p.select_definition(static_cast<uint16_t>(argument), weapons, count);
      } else {
        throw format_error{"unknown payload operation"};
      }
      auto const expected_result{input.read<uint32_t>()};
      auto const expected{read(input)};
      bool equal{result == expected_result && p.changed == expected.changed && p.selected == expected.selected && p.selected_slot == expected.selected_slot};
      for(size_t i{0}; i < p.slots.size(); ++i) {
        equal &= p.slots[i].quantity == expected.slots[i].quantity && p.slots[i].weapon == expected.slots[i].weapon;
      }
      if(!equal) {
        std::cerr << "payload kind " << kind << " case " << counts.at(kind) << " differs\n";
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
