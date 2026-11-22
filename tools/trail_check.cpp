#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "render/trails.h"
#include "resources/game_data.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::materials;
using flanker::model_transform;
using flanker::read_file;
using flanker::render_trail;
using flanker::smoke_trail;
using flanker::view_context;
struct writer {
  bytes data;
  template<typename type> void put(type value) {
    for(size_t i{0}; i < sizeof(type); ++i) { data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8))); }
  }
};
} // anonymous namespace
int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_trail_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    auto const file{read_file(argv[2])};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "TRL1") {
      throw format_error{"not a TRL1 file"};
    }
    size_t cases{0};
    size_t polygons{0};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()};
      auto const expected_size{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}};
      auto const expected{r.take(expected_size)};
      binary_view const a{input.take(671)};
      binary_view const v{input.take(512)};
      binary_view const m{input.take(128)};
      smoke_trail trail;
      trail.flags = a.read<uint8_t>(0xa2);
      trail.width_shift = a.read<uint8_t>(0xa3);
      trail.material = a.read<uint8_t>(0xa4);
      trail.active = a.read<int32_t>(0xab);
      trail.age = a.read<int32_t>(0xaf);
      trail.age_offset = a.read<int32_t>(0xb3);
      trail.first = a.read<int16_t>(0xbb);
      trail.last = a.read<int16_t>(0xbd);
      for(size_t i{0}; i < 40; ++i) {
        for(size_t j{0}; j < 3; ++j) {
          trail.history[i][j] = a.read<int16_t>(0xbf + i * 6 + j * 2);
        }
      }
      view_context view;
      model_transform camera;
      for(size_t i{0}; i < 3; ++i) {
        trail.position[i] = a.read<int32_t>(0x25 + i * 4);
        view.camera_position[i] = v.read<int32_t>(0xb3 + i * 4);
        view.scales[i] = v.read<int16_t>(0x1a + i * 2);
        camera.position[i] = m.read<int32_t>(0x12 + i * 4);
        for(size_t j{0}; j < 3; ++j) {
          camera.basis[i][j] = m.read<int16_t>(i * 6 + j * 2);
        }
      }
      view.ambient = v.read<int16_t>(0xed);
      for(size_t i{0}; i < 2; ++i) {
        view.centre[i] = v.read<int16_t>(0x20 + i * 2);
      }
      materials colours{data.image};
      colours.base = input.read<uint8_t>();
      std::array<uint16_t, 4> indices;
      for(auto &v : indices) {
        v = input.read<uint16_t>();
      }
      input.done();
      auto const result{render_trail(trail, view, camera, colours, indices)};
      writer w; w.put(trail.last); w.put<uint32_t>(static_cast<uint32_t>(result.vertices.size())); for(auto const &p : result.vertices) { for(auto v : p) { w.put(v); } }
      w.put<uint32_t>(static_cast<uint32_t>(result.polygons.size()));
      for(auto const &p : result.polygons) { w.put(p.depth); w.put(p.colour); w.put(p.pattern); w.put<uint32_t>(static_cast<uint32_t>(p.points.size())); for(auto const &xy : p.points) { for(auto v : xy) { w.put(v); } } }
      if(!std::ranges::equal(w.data, expected)) {
        size_t i{0}; while(i < w.data.size() && i < expected.size() && w.data[i] == expected[i]) { ++i; }
        std::cerr << "trail case " << cases << " differs at " << i << " (" << w.data.size() << '/' << expected.size() << ")\n"; return EXIT_FAILURE;
      }
      w.put<uint32_t>(static_cast<uint32_t>(result.polygons.size()));
      for(auto const &p : result.polygons) {
        w.put(p.depth);
        w.put(p.colour);
        w.put(p.pattern);
        w.put<uint32_t>(static_cast<uint32_t>(p.points.size()));
        for(auto const &xy : p.points) {
          for(auto v : xy) {
            w.put(v);
          }
        }
      }
      if(!std::ranges::equal(w.data, expected)) {
        size_t i{0};
        while(i < w.data.size() && i < expected.size() && w.data[i] == expected[i]) {
          ++i;
        }
        std::cerr << "trail case " << cases << " differs at " << i << " (" << w.data.size() << '/' << expected.size() << ")\n";
        return EXIT_FAILURE;
      }
      ++cases;
      polygons += result.polygons.size();
    }
    std::cout << cases << " smoke trails and " << polygons << " polygons matched\n";
  } catch(std::exception const &e) { std::cerr << e.what() << '\n'; return EXIT_FAILURE; }
}
