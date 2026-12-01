#pragma once
#include "render/geometry.h"

namespace flanker {

constexpr int trail_history_size(demo_edition edition) { return edition == demo_edition::none ? 40 : 60; }

struct smoke_trail {
  vector3i position{};
  uint8_t flags{0};
  uint8_t width_shift{0};
  uint8_t material{0};
  int32_t active{0};
  int32_t age{0};
  int32_t age_offset{0};
  int16_t first{0};
  int16_t last{0};
  int history_size{trail_history_size(demo_edition::none)};
  std::array<vector3s, trail_history_size(demo_edition::dos)> history{};
};

struct trail_polygon {
  std::vector<point2s> points;
  uint8_t colour{0};
  int16_t pattern{0};
  int16_t depth{0}; // Original projected depth. The world queue sorts against actors at the segment midpoint.
  vector3i midpoint{};
};

struct trail_drawing {
  std::vector<vector3s> vertices;
  std::vector<trail_polygon> polygons;
};

trail_drawing render_trail(smoke_trail &trail, view_context const &view,
  model_transform const &camera, materials const &colours, std::array<uint16_t, 4> const &indices, double minimum_width = 0);

} // namespace flanker
