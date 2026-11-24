#include "plumes.h"
#include <algorithm>
#include <bit>
#include <cstdlib>
#include "math/attitude.h"
#include "render/geometry.h"
#include "render/world.h"

namespace flanker {
namespace {
int classify(vector3i const &p, int32_t const radius) {
  auto const limit{narrow32(int64_t{p[2]} + radius)};
  if(limit <= 0 || std::abs(int64_t{p[0]}) > limit || std::abs(int64_t{p[1]}) > limit) {
    return -1;
  }
  return narrow32(int64_t{radius} * 2) >= limit;
}
vector3s scaled(vector3s v, int16_t const scale) {
  for(auto &x : v) {
    x = narrow16(x * scale >> 14);
  }
  return v;
}
vector3s transformed(basis3s const &basis, vector3s const &v) {
  vector3s r;
  for(size_t i{0}; i < 3; ++i) {
    int64_t sum{0};
    for(size_t j{0}; j < 3; ++j) {
      sum += int32_t{basis[j][i]} * v[j];
    }
    r[i] = narrow16(narrow32(sum) >> 14);
  }
  return r;
}
} // anonymous namespace

std::vector<plume_disc> project_plume(smoke_plume const &a, view_context const &view, model_transform const &camera) {
  std::vector<plume_disc> result;
  if(a.age < 0) {
    return result;
  }
  auto p{transform_position(camera, a.position)};
  p[2] = narrow32(int64_t{p[2]} * view.scales[2] >> 14);
  if(p[2] >= (a.radius + 1) * 256 * view.detail_distance) {
    return result;
  }
  for(size_t i{0}; i < 2; ++i) {
    p[i] = narrow32(int64_t{p[i]} * view.scales[i] >> 14);
  }
  int const classification{classify(p, a.radius * 32)};
  if(classification < 0) {
    return result;
  }
  int16_t radius{a.radius};
  int16_t step_radius{a.radius};
  int16_t colour{0xce};
  int16_t pattern{14};
  int16_t const projection{narrow16(view.scales[0] * view.centre[0] >> 14)};
  // A second range limit came from fitting the far edge into five shifts.
  // The projection still uses the physical position and radius at every LOD.
  if(p[2] >= ((1 << 20) - a.radius * 32) * view.detail_distance) {
    return result;
  }
  auto const far_edge{static_cast<uint32_t>(a.radius * 32 + p[2])};
  int const shift{std::max(0, static_cast<int>(std::bit_width(far_edge)) - 15)};
  if(shift > 0) {
    for(auto &v : p) {
      v >>= shift;
    }
    radius = narrow16(radius >> shift);
    step_radius = narrow16(step_radius >> shift);
  }
  vector3s drift;
  vector3s acceleration;
  vector3s side;
  vector3s forward;
  int growth;
  if(a.attached) {
    vector3s reverse;
    for(size_t i{0}; i < 3; ++i) {
      reverse[i] = narrow16(-a.velocity[i]);
    }
    drift = scaled(normalise14(reverse).first, step_radius);
    for(size_t i{0}; i < 3; ++i) {
      acceleration[i] = narrow16(drift[i] >> 2);
    }
    step_radius = narrow16(step_radius >> 1);
    side = scaled(a.basis[1], step_radius);
    forward = scaled(a.basis[2], step_radius);
    growth = 4;
  } else {
    drift = {0, step_radius, 0};
    step_radius = narrow16(step_radius >> 2);
    acceleration = {0, step_radius, step_radius};
    side = {step_radius, 0, 0};
    forward = {0, 0, step_radius};
    growth = 3;
  }
  auto basis{camera.basis};
  for(auto &column : basis) {
    for(size_t i{0}; i < 3; ++i) {
      column[i] = narrow16(column[i] * view.scales[i] >> 14);
    }
  }
  drift = transformed(basis, drift);
  acceleration = transformed(basis, acceleration);
  side = transformed(basis, side);
  forward = transformed(basis, forward);
  int16_t age{narrow16(a.age)};
  for(size_t guard{0}; pattern > 0 && age > 0; age = narrow16(age - 1)) {
    if(++guard > 64) {
      throw format_error{"unbounded plume drawing"};
    }
    vector3s point;
    for(size_t i{0}; i < 3; ++i) {
      point[i] = narrow16(p[i]);
    }
    if(colour == 8) {
      auto const &offset{(age & 3) == 0 || (age & 3) == 3 ? side : forward};
      int const sign{(age & 3) < 2 ? 1 : -1};
      for(size_t i{0}; i < 3; ++i) {
        point[i] = narrow16(point[i] + sign * offset[i]);
      }
    }
    int const local{classification ? classify({point[0], point[1], point[2]}, radius) : 0};
    if(local >= 0) {
      int16_t projected_radius;
      if(local > 0) {
        point = {};
        projected_radius = 540;
      } else {
        for(size_t i{0}; i < 2; ++i) {
          point[i] = narrow16(divide(point[i] * view.centre[i], point[2]));
        }
        projected_radius = narrow16(divide(projection * radius, point[2]));
        point[2] = effect_sort_depth(narrow16(point[2] - radius * 4), shift, view.detail_distance);
      }
      result.push_back({{point[0], point[1]}, projected_radius, narrow16((pattern & 12) + 2), colour, point[2]});
    }
    if(a.age == age) {
      int const fraction{age & 7};
      age = narrow16(age >> 3);
      for(size_t i{0}; i < 3; ++i) {
        p[i] = narrow32(int64_t{p[i]} + (drift[i] * fraction >> 3));
      }
      radius = narrow16(radius + ((radius >> growth) * fraction >> 3));
    } else {
      if(colour == 8) {
        pattern = narrow16(pattern - 1);
      } else if(pattern < (a.attached ? 6 : 14)) {
        colour = 8;
        pattern = 12;
      } else {
        pattern = narrow16(pattern - (a.attached ? 4 : 10));
      }
      for(size_t i{0}; i < 3; ++i) {
        p[i] = narrow32(int64_t{p[i]} + drift[i]);
        drift[i] = narrow16(drift[i] + acceleration[i]);
      }
      radius = narrow16(radius + (radius >> growth));
    }
  }
  return result;
}

std::vector<point2s> plume_outline(plume_disc const &disc) {
  int const r{std::min(540, int{disc.radius})};
  int16_t const x{narrow16(r * 59 >> 6)};
  int16_t const y{narrow16(r * 17 >> 6)};
  int16_t const a{narrow16(r * 24 >> 6)};
  int16_t const b{narrow16(r * 42 >> 6)};
  std::vector<point2s> result{{x, y}, {a, b}, {narrow16(-a), b}, {narrow16(-x), y}, {narrow16(-x), narrow16(-y)}, {narrow16(-a), narrow16(-b)}, {a, narrow16(-b)}, {x, narrow16(-y)}};
  for(auto &p : result) {
    for(size_t i{0}; i < 2; ++i) {
      p[i] = narrow16(p[i] + disc.centre[i]);
    }
  }
  return result;
}

} // namespace flanker
