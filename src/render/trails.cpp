#include "trails.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include "math/attitude.h"
#include "render/clip.h"
#include "render/world.h"

namespace flanker {
namespace {

uint8_t retail_trail_colour(uint16_t material, materials const &colours, int16_t const ambient) {
  switch(material) {
  case 15:
  case 7:
    material = 0xf0f;
    break;
  case 12:
    material = 0xe04;
    break;
  case 9:
    material = 0xe01;
    break;
  case 8:
    material = 0xb0f;
    break;
  default:
    break;
  }
  return static_cast<uint8_t>(colours.flat(material, ambient) - colours.base);
}

// Measure the clipped silhouette itself. Projecting a separate centre line
// would round a different intersection where a strip crosses the near plane.
void widen_strip(std::vector<point2s> &outline, double width) {
  if(outline.empty()) return;
  auto const cross{[](point2s a, point2s b, point2s c){
    return int64_t{b[0] - a[0]} * (c[1] - a[1]) - int64_t{b[1] - a[1]} * (c[0] - a[0]);
  }};
  int64_t area{0};
  for(size_t i{2}; i < outline.size(); ++i) area += cross(outline[0], outline[i - 1], outline[i]);
  if(area) {
    // The native clipper can visit a screen corner and double back on the
    // same edge. That zero-area detour is outside the painted silhouette.
    for(size_t i{outline.size()}; i-- && outline.size() > 3;) {
      auto const prev{(i + outline.size() - 1) % outline.size()}, next{(i + 1) % outline.size()};
      if(cross(outline[prev], outline[i], outline[next]) == 0) outline.erase(outline.begin() + static_cast<ptrdiff_t>(i));
    }
  }
  auto a{outline.front()}, b{a};
  int64_t longest{0};
  for(size_t i{0}; i < outline.size(); ++i) {
    for(size_t j{0}; j < i; ++j) {
      int64_t const dx{outline[i][0] - outline[j][0]}, dy{outline[i][1] - outline[j][1]};
      int64_t const length2{dx * dx + dy * dy};
      if(length2 > longest) {
        longest = length2;
        a = outline[j];
        b = outline[i];
      }
    }
  }
  if(!longest) {
    int const size{std::max(1, static_cast<int>(std::lround(width)))};
    int const x{a[0] - size / 2}, y{a[1] - size / 2};
    outline = {{narrow16(x), narrow16(y)}, {narrow16(x + size), narrow16(y)},
               {narrow16(x + size), narrow16(y + size)}, {narrow16(x), narrow16(y + size)}};
    return;
  }
  double const length{std::sqrt(static_cast<double>(longest))};
  double const nx{(a[1] - b[1]) / length}, ny{(b[0] - a[0]) / length};
  std::array<double, 2> lo{}, hi{};
  for(auto p : outline) {
    auto const x{p[0] - a[0]}, y{p[1] - a[1]};
    size_t const end{2 * (int64_t{x} * (b[0] - a[0]) + int64_t{y} * (b[1] - a[1])) > longest ? 1U : 0U};
    double const offset{x * nx + y * ny};
    lo[end] = std::min(lo[end], offset);
    hi[end] = std::max(hi[end], offset);
  }
  auto const original_count{outline.size()};
  int dx{static_cast<int>(std::lround(nx * width))}, dy{static_cast<int>(std::lround(ny * width))};
  if(dx * nx + dy * ny < width - 1e-6) {
    if(std::abs(nx) > std::abs(ny)) dx += nx > 0 ? 1 : -1;
    else dy += ny > 0 ? 1 : -1;
  }
  for(size_t end{0}; end < 2; ++end) {
    if(hi[end] - lo[end] >= width) continue;
    auto const p{end ? b : a};
    int const x{p[0] + static_cast<int>(std::lround(nx * (lo[end] + hi[end]) / 2)) - (dx >> 1)};
    int const y{p[1] + static_cast<int>(std::lround(ny * (lo[end] + hi[end]) / 2)) - (dy >> 1)};
    outline.push_back({narrow16(x), narrow16(y)});
    outline.push_back({narrow16(x + dx), narrow16(y + dy)});
  }
  if(outline.size() == original_count) return;
  // Enclose the two caps and the original vertices in a single convex fill.
  // Overlapping translucent fills would create bright seams between segments.
  std::ranges::sort(outline);
  outline.erase(std::unique(outline.begin(), outline.end()), outline.end());
  std::vector<point2s> hull;
  auto const append{[&](point2s p, size_t base){
    while(hull.size() >= base + 2) {
      auto const u{hull[hull.size() - 2]}, v{hull.back()};
      if(cross(u, v, p) > 0) break;
      hull.pop_back();
    }
    hull.push_back(p);
  }};
  for(auto p : outline) append(p, 0);
  size_t const upper{hull.size() - 1};
  for(size_t i{outline.size() - 1}; i > 0; --i) append(outline[i - 1], upper);
  hull.pop_back();
  outline = std::move(hull);
}

} // anonymous namespace

trail_drawing render_trail(smoke_trail &a, view_context const &view, model_transform const &camera,
  materials const &colours, std::array<uint16_t, 4> const &indices, double const minimum_width) {
  trail_drawing result;
  if(!a.active || a.first == a.last) {
    return result;
  }
  if(a.history_size < 1 || a.history_size > static_cast<int>(a.history.size()) ||
      a.first < 0 || a.first >= a.history_size || a.last < 0 || a.last >= a.history_size) {
    throw format_error{"invalid smoke history index"};
  }
  model_transform const model{camera.basis, transform_position(camera, a.position), 31};
  // The original skipped the strip once any projected axis needed a second
  // normalization shift. Test the same boundary before rounding the vertices.
  for(size_t i{0}; i < 3; ++i) {
    auto const axis{int64_t{model.position[i] >> 3} * view.scales[i] >> 14};
    if(static_cast<double>(std::abs(axis)) >= 32768 * view.detail_distance) {
      return result;
    }
  }
  auto context{prepare(model, view, 3)};
  // September's trail drawer copies the stored palette index straight into
  // the polygon (0x27009). Retail introduced ambient shading on these strips.
  uint8_t const colour{view.dos_demo ? a.material : retail_trail_colour(a.material, colours, view.ambient)};
  vector3s half;
  vector3i toward;
  uint32_t maximum{0};
  for(size_t i{0}; i < 3; ++i) {
    half[i] = narrow16(narrow16(a.history[static_cast<size_t>(a.last)][i] - a.history[static_cast<size_t>(a.first)][i]) >> 1);
    toward[i] = narrow32((narrow32(int64_t{a.position[i]} - view.camera_position[i]) >> 3) + half[i]);
    maximum = std::max(maximum, static_cast<uint32_t>(std::abs(int64_t{toward[i]})));
  }
  int const shift{maximum ? static_cast<int>(std::bit_width(maximum)) - 14 : 0};
  vector3s direction;
  for(size_t i{0}; i < 3; ++i) {
    direction[i] = narrow16(shift >= 0 ? toward[i] >> shift : shift_left(toward[i], static_cast<unsigned>(-shift)));
  }
  auto const side{normalise14(cross14(direction, half)).first};
  int index{a.first};
  int16_t age{narrow16(int64_t{a.age_offset} + a.age)};
  for(;;) {
    int const width{age >> (a.width_shift & 31)};
    vector3s left;
    vector3s right;
    for(size_t i{0}; i < 3; ++i) {
      int16_t const offset{narrow16(side[i] * width >> 14)};
      left[i] = narrow16(a.history[static_cast<size_t>(index)][i] + offset);
      right[i] = narrow16(a.history[static_cast<size_t>(index)][i] - offset);
    }
    result.vertices.push_back(left);
    result.vertices.push_back(right);
    age = narrow16(age + (index == a.first ? (a.active & 3) + 1 : 4));
    if(age >= 240) {
      a.last = narrow16(index);
    }
    if(index == a.last) {
      break;
    }
    index = (index + 1) % a.history_size;
  }
  auto const projected{project_vertices(context, result.vertices)};
  int16_t common{255};
  for(auto const &p : projected) {
    common &= p[3];
  }
  if(common) {
    return result;
  }
  age = narrow16(a.age);
  for(size_t j{0}; j + 1 < result.vertices.size() / 2; ++j) {
    std::array<clip_point, 4> points;
    for(size_t i{0}; i < 4; ++i) {
      if(indices[i] >= 4) {
        throw format_error{"invalid smoke polygon index"};
      }
      points[i] = projected[j * 2 + indices[i]];
    }
    auto xy{clip_project(points, view.centre, true)};
    if(minimum_width > 0) {
      widen_strip(xy, minimum_width);
    }
    if(!xy.empty()) {
      int16_t const pattern{a.flags & 2 ? narrow16(12 - (age >> 3)) : std::max(int16_t{1}, narrow16(14 - (age >> 4)))};
      if((a.flags & 2) && pattern < 1) {
        break;
      }
      result.polygons.push_back({std::move(xy), colour, pattern, effect_sort_depth(projected[j * 2][2], context.scaled_shift, view.detail_distance)});
    }
    age = narrow16(age + (j == 0 ? (a.active & 3) + 1 : 4));
  }
  return result;
}

} // namespace flanker
