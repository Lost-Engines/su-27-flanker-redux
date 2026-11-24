#include "geometry.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace flanker {
namespace {

uint8_t shade_palette(int32_t const family, int32_t shade, uint8_t const base) {
  int32_t ramp{family == 14 ? 7 : family & 7};
  if(ramp == 7 && family != 14) {
    ramp = 0;
  }
  shade = std::clamp(shade, 0, 255);
  int32_t const index{ramp == 0 ? 16 + (shade >> 3) : (ramp + 2) * 16 + (shade >> 4)};
  return static_cast<uint8_t>(index + base);
}

uint8_t scale_shift(vector3i const &position) {
  uint32_t largest{0};
  for(auto const value : position) {
    largest = std::max(largest, static_cast<uint32_t>(std::abs(int64_t{value})));
  }
  return static_cast<uint8_t>(std::max(0, static_cast<int>(std::bit_width(largest)) - 14));
}

} // anonymous namespace

materials::materials(data_tables const &image) {
  auto const map{image.read(0x4647e0, mapping.size())};
  std::copy(map.begin(), map.end(), mapping.begin());
  auto const raw_levels{image.read(0x464838, 32)};
  binary_view const data{raw_levels};
  for(size_t i{0}; i < levels.size(); ++i) {
    levels[i] = data.read<uint16_t>(i * 2);
  }
  auto const raw_families{image.read(0x464858, families.size())};
  std::copy(raw_families.begin(), raw_families.end(), families.begin());
}

void materials::remap(data_tables const &image, uint32_t mapping_address, uint32_t gains_address) {
  if(!mapping_address) {
    mapping_address = 0x4647e0;
  }
  auto const bytes{image.read(mapping_address, 32)};
  std::copy(bytes.begin(), bytes.end(), mapping.begin());
  shade_gains.reset();
  if(mapping_address == 0x4647e0) {
    return;
  }
  auto const gains{image.read(gains_address, 32)};
  shade_gains.emplace();
  std::copy(gains.begin(), gains.end(), shade_gains->begin());
  // Five-bit family indices can reach the pointers after the sixteen-byte table.
  // Read a bounded window and supply the original active pointer values.
  for(uint32_t i{0}; i < shade_gains->size(); ++i) {
    auto const at{gains_address + i};
    if(at >= 0x464830 && at < 0x464838) {
      uint32_t const pointer{at < 0x464834 ? mapping_address : gains_address};
      (*shade_gains)[i] = static_cast<uint8_t>(pointer >> ((at & 3U) * 8));
    }
  }
}

uint8_t materials::shade(uint8_t family, int16_t brightness) const {
  if(shade_gains) {
    if(family >= shade_gains->size()) {
      throw format_error{"TV shade family outside the original five-bit lookup"};
    }
    brightness = narrow16(int32_t{shade_gains->at(family)} * 64 * brightness >> 14);
    family = mapping.at(family);
  }
  return shade_palette(family, brightness, base);
}

uint8_t materials::flat(uint16_t const material, int16_t const ambient) const {
  uint8_t const family{mapping[material & 31]};
  int32_t const level{(material & 0xf00) >> 4};
  if((material & 16) || level == 0) {
    return static_cast<uint8_t>(family + base);
  }
  return shade(family, narrow16(ambient * level >> 14));
}

uint8_t materials::normal(uint16_t const material, view_context const &view, basis3s const &basis, vector3s const &normal) const {
  int32_t family{material & 31};
  int16_t brightness{view.ambient};
  if(view.diffuse != 0) {
    int32_t dot{0};
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += int32_t{basis[j][i]} * normal[j];
      }
      dot += narrow16(narrow32(sum) >> 14) * view.light[i] >> 14;
    }
    int16_t const d{narrow16(dot)};
    if(d > 0) {
      brightness = narrow16(brightness + (view.diffuse * d >> 14));
    }
  }
  int32_t level{(material & 0xf00) >> 4};
  if(level == 0) {
    level = levels[material & 15];
    family = families[material & 15];
  }
  return shade(static_cast<uint8_t>(family), narrow16(brightness * level >> 14));
}

void set_projection(view_context &view, point2s const viewport, vector3s const frustum) {
  if(viewport[0] <= 0 || viewport[1] <= 0 || frustum[0] <= 0 || frustum[1] <= 0 || frustum[2] <= 0) {
    throw std::invalid_argument{"projection dimensions must be positive"};
  }
  int32_t const near{std::min({frustum[0], frustum[1], frustum[2]}) * 16384};
  view.viewport_size = viewport;
  view.frustum = frustum;
  view.centre = {narrow16(viewport[0] / 2 + 1), narrow16(viewport[1] / 2 + 1)};
  for(size_t i{0}; i < 3; ++i) {
    view.scales[i] = narrow16(divide(near, frustum[i]));
  }
}

prepared_model prepare(model_transform const &model, view_context const &view, int16_t const coordinate_shift) {
  prepared_model result;
  result.source = model;
  result.coordinate_shift = static_cast<uint8_t>(coordinate_shift);
  vector3i position;
  for(size_t i{0}; i < 3; ++i) {
    position[i] = model.position[i] >> (coordinate_shift & 31);
  }
  result.normal_shift = scale_shift(position);
  vector3s local;
  for(size_t i{0}; i < 3; ++i) {
    local[i] = narrow16((-int64_t{position[i]}) >> result.normal_shift);
  }
  for(size_t column{0}; column < 3; ++column) {
    int64_t sum{0};
    for(size_t i{0}; i < 3; ++i) {
      sum += int32_t{model.basis[column][i]} * local[i];
      result.scaled[column][i] = narrow16(model.basis[column][i] * view.scales[i] >> 14);
    }
    result.to_camera[column] = narrow16(narrow32(sum) >> 14);
    result.position[column] = narrow32(int64_t{position[column]} * view.scales[column] >> 14);
  }
  auto const shift{scale_shift(result.position)};
  result.scaled_shift = static_cast<uint8_t>(coordinate_shift + shift);
  if(shift != 0) {
    for(size_t column{0}; column < 3; ++column) {
      for(auto &value : result.scaled[column]) {
        value = static_cast<int16_t>(value >> shift);
      }
      result.position[column] >>= shift;
    }
  }
  result.projected = result.scaled;
  result.projected_position = result.position;
  return result;
}

void fast_projection(prepared_model &model, view_context const &view) {
  model.fast = true;
  for(size_t axis{0}; axis < 2; ++axis) {
    for(size_t column{0}; column < 3; ++column) {
      model.projected[column][axis] = narrow16(model.scaled[column][axis] * view.centre[axis] >> 14);
    }
    model.projected_position[axis] = narrow32(int64_t{model.position[axis]} * view.centre[axis]);
  }
}

void clipped_projection(prepared_model &model) {
  model.fast = false;
  model.projected = model.scaled;
  model.projected_position = model.position;
}

int16_t outcode(int16_t const x, int16_t const y, int16_t const z) {
  return static_cast<int16_t>((z < 2 ? 16 : 0) | (x >= z ? 2 : 0) | (y >= z ? 8 : 0) | (x <= narrow16(-z) ? 1 : 0) | (y <= narrow16(-z) ? 4 : 0));
}

std::vector<clip_point> project_vertices(prepared_model &model, std::span<vector3s const> const points) {
  std::vector<clip_point> result;
  result.reserve(points.size());
  auto const retry_clipped{[&]{
    // The distance-based fast-path choice cannot guarantee that every vertex is
    // in front of the camera, especially when passing close to scenery. Restart
    // the whole batch so no polygon mixes screen and homogeneous coordinates.
    clipped_projection(model);
    return project_vertices(model, points);
  }};
  for(auto const &point : points) {
    vector3i dot;
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += int32_t{model.projected[j][i]} * point[j];
      }
      dot[i] = narrow32(sum);
    }
    clip_point output;
    if(model.fast) {
      auto const z{narrow16((dot[2] >> 14) + model.projected_position[2])};
      if(z < 2) {
        return retry_clipped();
      }
      for(size_t i{0}; i < 2; ++i) {
        int32_t const value{divide(narrow32(int64_t{dot[i]} + model.projected_position[i]), z)};
        if(value < -32767 || value > 32767) {
          return retry_clipped();
        }
        output[i] = static_cast<int16_t>(value);
      }
      output[2] = 0;
      output[3] = 0;
    } else {
      for(size_t i{0}; i < 3; ++i) {
        output[i] = narrow16((dot[i] >> 14) + model.projected_position[i]);
      }
      output[3] = outcode(output[0], output[1], output[2]);
    }
    result.push_back(output);
  }
  return result;
}

int16_t effect_sort_depth(int16_t const z, int const precision_shift, double const detail_distance) {
  int const shift{precision_shift - 5};
  int const depth{shift > 0 ? shift_left(z, static_cast<unsigned>(shift)) : z >> -shift};
  return static_cast<int16_t>(std::clamp(depth / detail_distance, -32768.0, 32767.0));
}

int32_t facing(prepared_model const &model, vector3s const &point, vector3s const &normal) {
  int64_t sum{0};
  for(size_t i{0}; i < 3; ++i) {
    sum += int32_t{narrow16(model.to_camera[i] - (point[i] >> (model.normal_shift & 31)))} * normal[i];
  }
  return narrow32(sum) >> 14;
}

int32_t model_distance(prepared_model const &model, vector3s const &point, int16_t const detail_shift, double const distance_multiplier) {
  vector3i delta;
  for(size_t i{0}; i < 3; ++i) {
    delta[i] = std::abs(model.to_camera[i] - (point[i] >> (model.normal_shift & 31)));
  }
  std::sort(delta.begin(), delta.end());
  int32_t const value{delta[2] + delta[1] / 3 + (delta[0] >> 2)};
  int16_t const shift{narrow16(model.coordinate_shift + model.normal_shift - detail_shift)};
  if(distance_multiplier != 1.0) {
    // Scale before the original 16-bit cap, or distant objects stop getting
    // farther away at 32767 and can never reach their enlarged cutoff.
    double const distance{std::ldexp(static_cast<double>(value), shift)};
    return static_cast<int32_t>(std::clamp(distance / distance_multiplier, 0.0, 32767.0));
  }
  return shift > 0 ? std::min(32767, shift_left(value, static_cast<unsigned>(shift))) : value >> ((-shift) & 31);
}

int32_t screen_lod_distance(view_context const &view, vector3i const &position, int32_t const distance) {
  // Retain twice the original 640x480/60-degree pixel detail. Increasing draw
  // distance alone need not retain every tiny surface, while zooming in or
  // increasing resolution earns proportionally more of the authored detail.
  double constexpr reference_focal{321.0 * 12288 / 7094};
  double const focal{double(view.centre[0]) * view.scales[0] / view.scales[2]};
  double const pixel_range{std::max(1.0, 2 * focal / reference_focal)};
  if(view.detail_distance <= pixel_range || position[2] <= 0 || distance <= 0) {
    return distance;
  }
  auto const radial{approximate_distance(position)};
  if(radial <= 0) {
    return distance;
  }
  // At a wide FOV the sides project larger than a radial-distance test suggests.
  // Use camera depth to avoid simplifying those objects too early.
  double const factor{std::max(1.0, view.detail_distance / pixel_range * position[2] / radial)};
  return static_cast<int32_t>(std::min(65535.0, distance * factor));
}

} // namespace flanker
