#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "render/world.h"

namespace flanker {
struct world_renderer_probe {
  using result = std::vector<std::pair<int16_t, draw_command>>;
  static result take(world_renderer &w) {
    result out;
    for(auto const &q : w.queue) {
      for(auto const &c : q.commands) {
        out.emplace_back(q.depth, c);
      }
    }
    w.queue.clear();
    return out;
  }
  static result mesh(world_renderer &w, terrain_node const &n, prepared_model const &p, view_context const &v, std::span<uint8_t const> styles) {
    for(size_t i{0}; i < 17; ++i) {
      std::copy_n(styles.begin() + static_cast<ptrdiff_t>(i * 4), 4, w.mesh_styles[i].begin());
    }
    w.mesh(n, p, v);
    return take(w);
  }
  static result sky(world_renderer &w, view_context const &v) {
    w.sky(v);
    return take(w);
  }
};
} // namespace flanker
namespace {
using flanker::basis3s;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::decode_terrain;
using flanker::fast_projection;
using flanker::format_error;
using flanker::game_data;
using flanker::model_renderer;
using flanker::model_transform;
using flanker::point2s;
using flanker::prepare;
using flanker::read_file;
using flanker::view_context;
using flanker::world_renderer;
using flanker::world_renderer_probe;
basis3s basis(binary_view const &b, size_t at) {
  basis3s out;
  for(auto &c : out) {
    for(auto &v : c) {
      v = b.read<int16_t>(at);
      at += 2;
    }
  }
  return out;
}
view_context view(binary_view const &b) {
  view_context v;
  v.flags = b.read<uint16_t>(0x14);
  v.shadows = (v.flags & 1) != 0;
  v.detail_shift = b.read<int16_t>(0x18);
  v.ambient = b.read<int16_t>(0xed);
  v.diffuse = b.read<int16_t>(0xeb);
  v.camera_basis = basis(b, 0xa1);
  v.shadow_basis = basis(b, 0xbf);
  for(size_t i{0}; i < 3; ++i) {
    v.scales[i] = b.read<int16_t>(0x1a + i * 2);
    v.light[i] = b.read<int16_t>(0xef + i * 2);
    v.camera_position[i] = b.read<int32_t>(0xb3 + i * 4);
    v.shadow_position[i] = b.read<int32_t>(0xd1 + i * 4);
    v.frustum[i] = b.read<int16_t>(0xe5 + i * 2);
  }
  for(size_t i{0}; i < 2; ++i) {
    v.centre[i] = b.read<int16_t>(0x20 + i * 2);
    v.viewport_size[i] = b.read<int16_t>(8 + i * 2);
  }
  return v;
}
model_transform model(binary_view const &b) {
  model_transform m;
  m.basis = basis(b, 0);
  m.projection_mode = b.read<int16_t>(0x22);
  for(size_t i{0}; i < 3; ++i) {
    m.position[i] = b.read<int32_t>(0x12 + i * 4);
  }
  return m;
}
size_t check(world_renderer_probe::result const &got, binary_reader &r, bool original_shading) {
  auto const n{r.read<uint32_t>()};
  if(n != got.size()) {
    throw format_error{"command count differs: " + std::to_string(got.size()) + "/" + std::to_string(n)};
  }
  for(size_t i{0}; i < n; ++i) {
    auto const &[depth, c]{got[i]};
    auto const kind{r.read<uint8_t>()};
    auto const mode{r.read<uint8_t>()};
    auto const colour{r.read<uint8_t>()};
    auto const back{r.read<uint8_t>()};
    auto const closed{r.read<uint8_t>()};
    auto const d{r.read<int16_t>()};
    auto const points{r.read<uint16_t>()};
    auto const pattern{r.read<uint16_t>()};
    auto const shades{r.read<uint16_t>()};
    bool ok{kind == static_cast<uint8_t>(c.kind) && colour == c.colour && d == depth && bool{closed != 0} == c.closed && points == c.points.size()};
    if(original_shading) {
      ok &= mode == c.mode && shades == c.shades.size();
    }
    if(mode == 1 || mode == 3 || mode == 4) {
      ok &= back == c.background;
    }
    for(size_t p{0}; p < points; ++p) {
      point2s const xy{r.read<int16_t>(), r.read<int16_t>()};
      ok &= p < c.points.size() && xy == c.points[p];
    }
    auto const bits{r.take(pattern)};
    ok &= pattern <= c.pattern.size() && std::equal(bits.begin(), bits.end(), c.pattern.begin());
    for(size_t p{0}; p < shades; ++p) {
      auto const shade{r.read<int16_t>()};
      if(original_shading && shade >= 0) {
        ok &= p < c.shades.size() && shade == c.shades[p];
      }
    }
    if(!ok) {
      throw format_error{"command " + std::to_string(i) + " differs (kind/mode/colour " + std::to_string(kind) + "/" + std::to_string(mode) + "/" + std::to_string(colour) + ")"};
    }
  }
  r.done();
  return n;
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  size_t number{0};
  uint32_t kind{0};
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_alternate_render_check ASSETS FIXTURE"};
    }
    game_data const data{argv[1]};
    world_renderer world{data};
    auto const bytes{read_file(argv[2], 256U * 1024U * 1024U)};
    binary_reader r{binary_view{bytes}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "ARC1") {
      throw format_error{"not an ARC1 fixture"};
    }
    size_t commands{0};
    size_t smooth_terrain_cases{0};
    while(r.remaining()) {
      kind = r.read<uint32_t>();
      auto const size{r.read<uint32_t>()};
      auto const expected_size{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}};
      binary_reader expected{binary_view{r.take(expected_size)}};
      world_renderer_probe::result output;
      bool original_shading{true};
      if(kind == 0) {
        auto const name{input.counted_string()};
        auto const m{model(binary_view{input.take(128)})};
        auto v{view(binary_view{input.take(512)})};
        std::array<int16_t, 256> params;
        for(auto &p : params) {
          p = input.read<int16_t>();
        }
        model_renderer renderer{data, v};
        for(auto &g : renderer.globals) {
          g = input.read<int16_t>();
        }
        renderer.distance_key = input.read<int32_t>();
        renderer.light_distance = input.read<int32_t>();
        renderer.flags = input.read<uint16_t>();
        renderer.view.smooth = input.read<uint8_t>() != 0;
        renderer.draw(name, m, params, 0, true);
        for(auto &c : renderer.commands) {
          output.emplace_back(0, std::move(c));
        }
      } else if(kind == 1) {
        auto v{view(binary_view{input.take(512)})};
        binary_view const raw{input.take(128)};
        auto const m{model(raw)};
        auto const length{input.read<uint32_t>()};
        auto const tile{decode_terrain(input.take(length), "000000.map")};
        auto const styles{input.take(68)};
        if(input.read<uint8_t>() != 0) {
          // Compare the original projected outlines and painter keys. Redux
          // smooth terrain clips and shades the source triangles on the GPU.
          ++smooth_terrain_cases;
          original_shading = false;
        }
        auto p{prepare(m, v, 3)};
        if(raw.read<uint32_t>(0x1e)) {
          fast_projection(p, v);
        }
        output = world_renderer_probe::mesh(world, *tile.geometry, p, v, styles);
      } else if(kind == 2) {
        auto v{view(binary_view{input.take(512)})};
        v.smooth = input.read<uint8_t>() != 0;
        output = world_renderer_probe::sky(world, v);
      } else {
        throw format_error{"unknown render fixture kind"};
      }
      input.done();
      commands += check(output, expected, original_shading);
      ++number;
    }
    std::cout << number << " native render cases, " << commands << " commands matched\n";
    if(smooth_terrain_cases) {
      std::cout << smooth_terrain_cases << " smooth terrain cases checked for original outlines, face colours and draw order\n";
    }
  } catch(std::exception const &e) {
    std::cerr << "case " << number << ", kind " << kind << ": " << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
