#pragma once
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include "render/types.h"
#include "resources/image.h"

namespace flanker {

struct mesh_span {
  int x0, end, y;
};
struct scene_samples {
  std::vector<uint8_t> ground_colours;
  std::vector<std::vector<mesh_span>> mesh_spans;
};

class framebuffer;
class scene_backend {
public:
  virtual ~scene_backend() = default;
  virtual void draw(framebuffer &target, std::span<draw_command const> commands) = 0;
};

class framebuffer {
public:
  explicit framebuffer(int width = 640, int height = 480);
  void clear(uint8_t colour);
  void resize(int width, int height);
  void composite(framebuffer const &source, double scale);
  void fit(framebuffer const &source);
  // Optional write mask for transparent cockpit/UI layers. Palette index zero
  // remains an ordinary opaque colour when a drawing operation writes it.
  bytes coverage;
  void tint_colours(int32_t strength, std::array<int32_t, 3> const &colour);
  void write(size_t at, uint8_t colour) {
    if(active_shadow == shadow_layer::shadow && !shadow_receivers[at]) {
      return;
    }
    if(!shadow_receivers.empty() && (active_shadow == shadow_layer::receiver || active_shadow == shadow_layer::occluder)) {
      shadow_receivers[at] = active_shadow == shadow_layer::receiver;
    }
    pixels[at] = colour;
    if(!coverage.empty()) {
      coverage[at] = 1;
    }
    if(!colour_coverage.empty()) {
      colour_coverage[at] = 0;
    }
  }
  void fill(size_t at, size_t count, uint8_t colour);
  void copy_span(size_t at, framebuffer const &source, size_t from, size_t count);
  void inherit_backend(framebuffer const &source) {
    backend = source.backend;
    scene_palette = source.scene_palette;
  }
  scene_backend *backend{nullptr};
  std::array<rgb, 256> scene_palette{};
  std::vector<uint32_t> colour_pixels;
  bytes colour_coverage;
  uint8_t ground_detail_colour(point2s position) const;
  // Smooth reuses the indexed pass for ground colours and the painted runs
  // of mesh panels, which can fold around several sides of a deck.
  void draw(std::span<draw_command const> commands, scene_samples *samples = nullptr);
  void polygon(draw_command const &command, std::vector<mesh_span> *mesh_spans = nullptr);
  // A partially visible scene keeps its full projection and pixel scale.
  // origin locates its optical centre in this (possibly cropped) framebuffer.
  std::optional<point2s> full_viewport;
  point2s scene_size() const {
    return full_viewport.value_or(point2s{narrow16(width), narrow16(height)});
  }
  std::array<int, 2> scene_offset() const {
    if(!full_viewport) return {};
    return {(*full_viewport)[0] / 2 - origin[0], (*full_viewport)[1] / 2 - origin[1]};
  }
  int mesh_pixel_size() const {
    auto const size{scene_size()};
    return std::max(1, std::min(size[0] / 640, size[1] / 480));
  }
  template<typename Segment>
  static void stroke_segments(std::span<point2s const> points, bool closed, int size, Segment segment) {
    if(points.empty()) return;
    auto previous{closed ? points.back() : points.front()};
    for(auto p : points.subspan(closed ? 0 : 1)) {
      // Offset perpendicular to the dominant axis so the wires keep their
      // width through a bend and both renderers close the same perimeter.
      size_t const axis{std::abs(p[0] - previous[0]) >= std::abs(p[1] - previous[1]) ? 1U : 0U};
      for(int i{0}; i < size; ++i) {
        auto a{previous}, b{p};
        a[axis] = narrow16(a[axis] + i - size / 2);
        b[axis] = narrow16(b[axis] + i - size / 2);
        segment(a, b);
      }
      previous = p;
    }
  }
  void line(point2s a, point2s b, uint8_t colour);
  void bitmap(std::span<uint8_t const> record, point2s point, uint8_t colour, int scale = 1);
  void image(indexed_image const &source, std::array<int, 2> position);
  void point(point2s point, uint8_t colour, int size = 1);
  void save_ppm(std::filesystem::path const &path, std::array<rgb, 256> const &palette) const;
  void save_indices(std::filesystem::path const &path) const;
  std::vector<uint32_t> rgba(std::array<rgb, 256> const &palette) const;
  // Reuse display storage across frames and window-size changes.
  void rgba(std::array<rgb, 256> const &palette, std::vector<uint32_t> &result) const;
  int width{640};
  int height{480};
  point2s origin{320, 240};
  bytes pixels;
private:
  void stamp(int x, int y, int size, uint8_t colour);
  void mark_span(size_t at, size_t count);
  bytes shadow_receivers;
  shadow_layer active_shadow{shadow_layer::none};
};

} // namespace flanker
