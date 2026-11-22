#include <cstdlib>
#include <iostream>
#include "simulation/detail/mission_save.h"

namespace {
void word(flanker::bytes &out, uint16_t value) {
  out.push_back(static_cast<uint8_t>(value));
  out.push_back(static_cast<uint8_t>(value >> 8));
}
}
int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::data_tables;
  using flanker::format_error;
  using flanker::mission_record;
  using flanker::read_file;

  using flanker::simulation::detail::save_actors;
  using flanker::simulation::detail::save_aircraft;
  using flanker::simulation::detail::save_failure;
  using flanker::simulation::detail::save_launch;
  using flanker::simulation::detail::save_tasks;
  using flanker::simulation::detail::world_state;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_mission_save_check ASSETS FIXTURE"};
    }
    data_tables image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    auto const input{read_file(argv[2], 128U * 1024U * 1024U)};
    binary_reader r{binary_view{input}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "MSV1") {
      throw format_error{"not an MSV1 fixture"};
    }
    size_t count{0};
    while(r.remaining()) {
      auto const op{r.read<uint32_t>()};
      auto const actor{r.read<uint32_t>()};
      auto const task{r.read<uint32_t>()};
      world_state e{image};
      e.blocks.clear();
      for(auto n{r.read<uint32_t>()}; n; --n) {
        auto const p{r.read<uint32_t>()};
        auto const raw{r.take(r.read<uint32_t>())};
        e.blocks.emplace(p, bytes{raw.begin(), raw.end()});
      }
      std::vector<mission_record> records;
      if(op == 0) {
        records.push_back(save_aircraft(e, actor));
      } else if(op == 1) {
        records.push_back(save_launch(e, task));
      } else if(op == 2) {
        records.push_back(save_failure(e, task));
      } else if(op == 3) {
        records = save_actors(e);
      } else if(op == 4) {
        records = save_tasks(e);
      } else {
        throw format_error{"unknown mission export operation"};
      }
      bytes output;
      for(auto const &rec : records) {
        word(output, static_cast<uint16_t>(rec.payload.size() + 2));
        word(output, rec.kind);
        output.insert(output.end(), rec.payload.begin(), rec.payload.end());
      }
      auto const expected{r.take(r.read<uint32_t>())};
      if(!std::ranges::equal(output, expected)) {
        size_t j{0};
        while(j < std::min(output.size(), expected.size()) && output[j] == expected[j]) {
          ++j;
        }
        std::cerr << "saved mission case " << count << " op " << op << " byte " << j << " lengths " << output.size() << '/' << expected.size() << '\n';
        return EXIT_FAILURE;
      }
      for(auto n{r.read<uint32_t>()}; n; --n) {
        auto const p{r.read<uint32_t>()};
        auto const bytes{r.take(r.read<uint32_t>())};
        auto const actual{e.read_bytes(p, bytes.size())};
        if(!std::ranges::equal(actual, bytes)) {
          std::cerr << "mission export mutation case " << count << " op " << op << " at " << std::hex << p << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      ++count;
    }
    std::cout << count << " original mission export operations matched\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
