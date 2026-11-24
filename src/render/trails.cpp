#include "trails.h"
#include <algorithm>
#include <bit>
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

} // anonymous namespace

trail_drawing render_trail(smoke_trail &a, view_context const &view, model_transform const &camera,
  materials const &colours, std::array<uint16_t, 4> const &indices) {
  trail_drawing result;
  if(!a.active || a.first == a.last) {
    return result;
  }
  if(a.first < 0 || a.first >= 40 || a.last < 0 || a.last >= 40) {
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
    index = (index + 1) % 40;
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
