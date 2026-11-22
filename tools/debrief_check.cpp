#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "resources/debrief.h"

int main(int argc, char **argv) {
  using flanker::address_space;
  using flanker::associate_debrief;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::data_tables;
  using flanker::debrief_event;
  using flanker::debrief_filter;
  using flanker::debrief_participant;
  using flanker::decode_debrief;
  using flanker::encode_debrief;
  using flanker::format_error;
  using flanker::make_debrief_event;
  using flanker::read_file;
  size_t current{0};
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_debrief_check ASSETS FIXTURE"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    auto const file{read_file(argv[2], 512U * 1024U * 1024U)};
    binary_reader input{binary_view{file}};
    auto const magic{input.take(4)};
    if(std::string{magic.begin(), magic.end()} != "DBF1") {
      throw format_error{"not a DBF1 fixture"};
    }
    std::array<size_t, 3> counts{};
    while(input.remaining()) {
      auto const kind{input.read<uint32_t>()};
      if(kind > 2) {
        throw format_error{"unknown debrief fixture kind"};
      }
      if(kind == 0) {
        auto const flags{input.read<uint16_t>()};
        auto const actor{input.read<uint32_t>()};
        auto const type{input.read<int16_t>()};
        auto const related{input.read<int16_t>()};
        address_space e{image};
        auto const blocks{input.read<uint32_t>()};
        for(uint32_t j{0}; j < blocks; ++j) {
          auto const p{input.read<uint32_t>()};
          auto const n{input.read<uint32_t>()};
          auto const b{input.take(n)};
          e.blocks.emplace(p, bytes{b.begin(), b.end()});
        }
        debrief_event const expected{input.read<uint32_t>(), input.read<uint16_t>(), input.read<uint16_t>(), input.read<int16_t>(), input.read<int16_t>(), input.read<int16_t>(), input.read<int16_t>()};
        if(make_debrief_event(e, flags, actor, type, related) != expected) {
          throw format_error{"debrief event differs"};
        }
      } else {
        auto const raw{input.take(input.read<uint32_t>())};
        auto const log{decode_debrief(raw)};
        auto const encoded{encode_debrief(log)};
        if(!std::ranges::equal(raw, encoded)) {
          throw format_error{"debrief file roundtrip differs"};
        }
        if(kind == 2) {
          auto const categories{input.take(363)};
          debrief_filter filter{input.read<int32_t>(), input.read<int32_t>(), input.read<int32_t>()};
          auto const actual{associate_debrief(log.events, categories, log.header[10], filter)};
          std::map<int16_t, debrief_participant> participants;
          auto const np{input.read<uint32_t>()};
          for(uint32_t j{0}; j < np; ++j) {
            auto const id{input.read<int16_t>()};
            debrief_participant p;
            p.event = input.read<uint32_t>();
            for(auto &v : p.counts) {
              v = input.read<int16_t>();
            }
            participants.emplace(id, p);
          }
          if(actual.participants != participants) {
            throw format_error{"debrief participants differ"};
          }
          auto const team_count{input.read<uint32_t>()};
          std::vector<int16_t> team;
          for(uint32_t j{0}; j < team_count; ++j) {
            team.push_back(input.read<int16_t>());
          }
          if(team != actual.team) {
            throw format_error{"debrief flight membership differs"};
          }
          auto const row_count{input.read<uint32_t>()};
          if(row_count != actual.rows.size()) {
            throw format_error{"debrief row count differs"};
          }
          for(auto const &row : actual.rows) {
            auto const owner{input.read<int32_t>()};
            auto const weapon{input.read<int32_t>()};
            auto const target{input.read<int32_t>()};
            if(owner != static_cast<int32_t>(row.owner) || weapon != (row.weapon ? static_cast<int32_t>(*row.weapon) : -1) || target != (row.target ? static_cast<int32_t>(*row.target) : -1)) {
              throw format_error{"debrief row association differs"};
            }
          }
          for(auto v : actual.totals) {
            if(v != input.read<int32_t>()) {
              throw format_error{"debrief total differs"};
            }
          }
        }
      }
      ++counts[kind];
      ++current;
    }
    std::cout << counts[0] << " debrief events, " << counts[1] << " files and " << counts[2] << " editor association sequences matched\n";
  } catch(std::exception const &error) {
    std::cerr << "case " << current << ": " << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
