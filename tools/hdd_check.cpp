#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "render/instruments/hdd.h"
#include "resources/game_data.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::read_file;
struct writer {
  bytes data;
  template<typename type> void put(type value) {
    for(size_t i{0}; i < sizeof(type); ++i) { data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8))); }
  }
  void string(std::string const &s) {
    put<uint32_t>(static_cast<uint32_t>(s.size()));
    data.insert(data.end(), s.begin(), s.end());
  }
};
} // anonymous namespace
int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_hdd_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table atans;
    auto const table{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < atans.size(); ++i) {
      atans[i] = binary_view{table}.read<uint16_t>(i * 2);
    }
    auto const file{read_file(argv[2], 256U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "HDD1") {
      throw format_error{"not an HDD1 file"};
    }
    size_t cases{0};
    size_t total{0};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()}, expected_size{r.read<uint32_t>()}; binary_reader input{binary_view{r.take(size)}}; auto const expected{r.take(expected_size)};
      flanker::instruments::state e{data.image}; e.blocks.clear(); auto const block_count{input.read<uint32_t>()};
      if(block_count > 64) { throw format_error{"too many instrument blocks"}; }
      for(size_t i{0}; i < block_count; ++i) { auto const address{input.read<uint32_t>()}, length{input.read<uint32_t>()}; auto const b{input.take(length)}; e.blocks.emplace(address, bytes{b.begin(), b.end()}); }
      flanker::instruments::rectangle clip; for(auto &v : clip) { v = input.read<int32_t>(); } auto const font{input.read<uint32_t>()}; input.done();
      auto const commands{flanker::instruments::hdd(data.cockpit_resources.at("tv.dat"), e, data.trigonometry, atans, font, clip, [](uint32_t){ return "MiG-29"; })};
      writer w; w.put<uint32_t>(static_cast<uint32_t>(commands.size()));
      for(auto const &c : commands) {
        w.put<uint32_t>(static_cast<uint32_t>(c.kind));
        if(c.kind == flanker::instruments::command_kind::world) { w.put(c.selector); w.data.insert(w.data.end(), c.world_record.begin(), c.world_record.end()); for(auto v : c.world_target) { w.put(v); } continue; }
        w.put(c.colour); for(auto v : c.clip) { w.put(v); } w.put(c.font); w.put(c.offset); w.put<uint8_t>(c.closed); w.put<uint32_t>(static_cast<uint32_t>(c.points.size()));
        for(auto const &p : c.points) { for(auto v : p) { w.put(v); } } w.string(c.asset); w.string(c.text);
      }
      std::array<std::array<uint32_t, 2>, 13> const blocks{{{0x483108, 4}, {0x482dc8, 2}, {0x483100, 2}, {0x4830f8, 2}, {0x4830fc, 4}, {0x465658, 8}, {0x482dd0, 540}, {0x482ff0, 0x108}, {0x484d90, 12}, {0x481c1e, 2}, {0x481c20, 12}, {0x481c34, 4}, {0x4830cd, 4}}};
      for(auto const &block : blocks) { for(uint32_t i{0}; i < block[1]; ++i) { w.put(e.get<uint8_t>(block[0] + i)); } }
      if(!std::ranges::equal(w.data, expected)) {
        size_t i{0}; while(i < w.data.size() && i < expected.size() && w.data[i] == expected[i]) { ++i; }
        std::cerr << "HDD case " << cases << " difference byte " << i << " (" << w.data.size() << '/' << expected.size() << ")\n";
        for(size_t j{i}; j < std::min(i + 16, std::min(w.data.size(), expected.size())); ++j) { std::cerr << j << ": " << int{w.data[j]} << '/' << int{expected[j]} << '\n'; }
        return EXIT_FAILURE;
      }
      if(!std::ranges::equal(w.data, expected)) {
        size_t i{0};
        while(i < w.data.size() && i < expected.size() && w.data[i] == expected[i]) {
          ++i;
        }
        std::cerr << "HDD case " << cases << " difference byte " << i << " (" << w.data.size() << '/' << expected.size() << ")\n";
        for(size_t j{i}; j < std::min(i + 16, std::min(w.data.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{w.data[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++cases;
      total += commands.size();
    }
    std::cout << cases << " HDD cases and " << total << " commands matched\n";
  } catch(std::exception const &e) { std::cerr << e.what() << '\n'; return EXIT_FAILURE; }
}
