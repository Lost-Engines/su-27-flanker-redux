#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "render/detail/cameras.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::vector3i;
struct writer {
  bytes data;
  template<typename type> void put(type value) {
    for(size_t i{0}; i < sizeof(type); ++i) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8)));
    }
  }
};
bytes read(std::ifstream &stream, size_t count) {
  if(count > 16U * 1024U * 1024U) {
    throw format_error{"camera fixture record too large"};
  }
  bytes b(count);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(count));
  if(!stream) {
    throw format_error{"truncated camera fixture"};
  }
  return b;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_camera_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    std::ifstream stream{argv[2], std::ios::binary};
    auto const magic{read(stream, 4)};
    if(std::string{magic.begin(), magic.end()} != "CAM1") {
      throw format_error{"not a CAM1 file"};
    }
    std::array<size_t, 11> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 12)};
      binary_view h{header};
      auto const kind{h.read<uint32_t>(0)};
      auto const before{read(stream, h.read<uint32_t>(4))};
      auto const expected{read(stream, h.read<uint32_t>(8))};
      binary_reader input{binary_view{before}};
      auto const controller{input.read<uint32_t>()};
      auto const key{input.read<int32_t>()};
      auto const lookup{input.read<uint32_t>()};
      auto const nearby{input.read<uint32_t>()};
      auto const ticks{input.read<uint32_t>()};
      auto const classes_size{input.read<uint32_t>()};
      if(classes_size > 65536) {
        throw format_error{"too many camera subjects"};
      }
      std::map<uint32_t, uint32_t> classes;
      for(size_t i{0}; i < classes_size; ++i) {
        auto const p{input.read<uint32_t>()};
        auto const type{input.read<uint32_t>()};
        classes.emplace(p, type);
      }
      flanker::detail::camera_state e{data};
      auto const block_count{input.read<uint32_t>()};
      if(block_count > 128) {
        throw format_error{"too many camera blocks"};
      }
      for(size_t i{0}; i < block_count; ++i) {
        auto const p{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      input.done();
      uint32_t worlds{0};
      e.draw_world = [&]{++worlds;};
      e.actor_class = [&](uint32_t p){return classes.at(p);};
      e.lookup = [&](int16_t){return lookup;};
      e.nearby = [&](vector3i const &, int32_t, uint16_t){return nearby;};
      auto const command{[&](int k){
        if(e.get<uint32_t>(controller) == 0x45eb60) {
          e.chase_key(controller, k);
        } else {
          e.outside_key(controller, k);
        }
      }};
      std::array<std::array<int, 3>, 8> digits{};
      switch(kind) {
      case 0:
        e.outside_key(controller, key);
        break;
      case 1:
        e.chase_key(controller, key);
        break;
      case 2:
        e.outside_frame(controller);
        break;
      case 3:
        e.chase_frame(controller);
        break;
      case 4:
        e.next(controller, command);
        break;
      case 5:
        e.initialise(controller, command);
        break;
      case 6:
        e.tower_frame(controller);
        break;
      case 7:
        e.tower_key(controller, key);
        break;
      case 8:
        e.tower_location(controller);
        break;
      case 9:
        if(e.get<int16_t>(controller + 20) < 0) {
          e.tower_location(controller);
          e.put<int16_t>(controller + 20, 0);
        }
        break;
      case 10:
        digits = e.launch_clock(ticks);
        break;
      default:
        throw format_error{"unknown camera operation"};
      }
      writer w;
      for(auto const &[p, b] : e.blocks) {
        w.data.insert(w.data.end(), b.begin(), b.end());
      }
      w.put(worlds);
      if(kind == 10) {
        w.put<uint32_t>(static_cast<uint32_t>(digits.size()));
        for(auto const &digit : digits) {
          for(auto v : digit) {
            w.put<int32_t>(v);
          }
        }
      }
      if(w.data != expected) {
        size_t i{0};
        while(i < w.data.size() && i < expected.size() && w.data[i] == expected[i]) {
          ++i;
        }
        std::cerr << "camera kind " << kind << " case " << counts.at(kind) << " differs at byte " << i << " (" << w.data.size() << '/' << expected.size() << ")\n";
        size_t cursor{0};
        for(auto const &[p, b] : e.blocks) {
          if(i >= cursor && i < cursor + b.size()) {
            std::cerr << "address 0x" << std::hex << p + i - cursor << std::dec << '\n';
          }
          cursor += b.size();
        }
        for(size_t j{i}; j < std::min(i + 12, std::min(w.data.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{w.data[j]} << '/' << int{expected[j]} << '\n';
        }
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
