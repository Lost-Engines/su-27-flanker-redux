#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "render/instruments/hud.h"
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
    for(size_t i{0}; i < sizeof(type); ++i) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8)));
    }
  }
  void string(std::string const &value) {
    put<uint32_t>(static_cast<uint32_t>(value.size()));
    data.insert(data.end(), value.begin(), value.end());
  }
  void string(std::string const &value) {
    put<uint32_t>(static_cast<uint32_t>(value.size()));
    data.insert(data.end(), value.begin(), value.end());
  }
};
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_hud_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table atans;
    auto const raw_atans{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < atans.size(); ++i) {
      atans[i] = binary_view{raw_atans}.read<uint16_t>(i * 2);
    }
    auto const file{read_file(argv[2], 256U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "HDC1") {
      throw format_error{"not an HDC1 file"};
    }
    size_t count{0};
    size_t command_count{0};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()}, expected_size{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}}; auto const expected{r.take(expected_size)};
      flanker::instruments::state state{data.image}; state.blocks.clear();
      auto const block_count{input.read<uint32_t>()};
      if(block_count > 64) {
        throw format_error{"too many HUD blocks"};
      }
      for(size_t i{0}; i < block_count; ++i) {
        auto const address{input.read<uint32_t>()};
        auto const length{input.read<uint32_t>()};
        auto const raw{input.take(length)};
        state.blocks.emplace(address, bytes{raw.begin(), raw.end()});
      }
      flanker::instruments::rectangle clip;
      for(auto &value : clip) { value = input.read<int32_t>(); }
      std::array<uint32_t, 2> const fonts{input.read<uint32_t>(), input.read<uint32_t>()}; input.done();
      auto const commands{flanker::instruments::hud(data.cockpit_resources.at("hsu27hud.dat"), data.cockpit_resources.at("hrdist.dat"), state, data.trigonometry, atans, fonts, clip)};
      writer w; w.put(state.get<uint16_t>(0x47e2dc)); w.put<uint32_t>(static_cast<uint32_t>(commands.size()));
      for(auto const &c : commands) {
        w.put<uint32_t>(static_cast<uint32_t>(c.kind));
        w.put(c.colour);
        for(auto const value : c.clip) {
          w.put(value);
        }
        w.put(c.style);
        w.put(c.font);
        w.put(c.offset);
        w.put<uint32_t>(static_cast<uint32_t>(c.points.size()));
        for(auto const &point : c.points) {
          for(auto const value : point) {
            w.put(value);
          }
        }
        w.string(c.asset);
        w.string(c.text);
      }
      if(!std::ranges::equal(w.data, expected)) {
        size_t mismatch{0};
        while(mismatch < w.data.size() && mismatch < expected.size() && w.data[mismatch] == expected[mismatch]) {
          ++mismatch;
        }
        std::cerr << "HUD case " << count << ": difference at byte " << mismatch << " (actual " << w.data.size() << ", expected " << expected.size() << ")\n";
        for(size_t i{mismatch}; i < std::min(mismatch + 12, std::min(w.data.size(), expected.size())); ++i) { std::cerr << i << ": " << int{w.data[i]} << " / " << int{expected[i]} << '\n'; }
        return EXIT_FAILURE;
      }
      ++count;
      command_count += commands.size();
    }
    std::cout << count << " HUD cases and " << command_count << " drawing commands matched\n";
  } catch(std::exception const &error) { std::cerr << error.what() << '\n'; return EXIT_FAILURE; }
}
