#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include "math/fixed.h"
#include "resources/demo_edition.h"

namespace flanker {

struct indexed_image;

using point2s = std::array<int16_t, 2>;
// A transformed vertex can extend beyond its 16-bit model origin, especially on long trails.
using clip_point = std::array<int32_t, 4>;

struct model_transform {
  basis3s basis{identity_basis()};
  vector3i position{};
  int16_t projection_mode{1};
};

struct view_context {
  uint16_t flags{0x301b};
  vector3i camera_position{};
  vector3i terrain_focus{};
  basis3s camera_basis{identity_basis()};
  int16_t detail_shift{5};
  // Extend visibility and distance sort keys without moving geometry. Model
  // LOD also observes the view's pixel density. Non-flight views keep 1.0.
  double detail_distance{1.0};
  // Default 90-degree view: scales and frustum describe the same projection.
  vector3s scales{12288, 16384, 12288};
  point2s centre{321, 241};
  point2s viewport_size{640, 480};
  vector3s frustum{16384, 12288, 16384};                                       // Right, bottom and depth.
  int16_t ambient{12000};
  int16_t diffuse{10000};
  vector3s light{0, 12000, -10000};
  bool shadows{false};
  basis3s shadow_basis{identity_basis()};
  vector3i shadow_position{};
  bool smooth{false};
  std::array<double, 4> ground_plane{0, 1, 0, 0};
  demo_edition showcase{demo_edition::none};
};

struct prepared_model {
  model_transform source;
  basis3s scaled;
  vector3i position{};
  basis3s projected;
  vector3i projected_position{};
  vector3s to_camera{};
  uint8_t coordinate_shift{0};
  uint8_t scaled_shift{0};
  uint8_t normal_shift{0};
  bool fast{false};
};

enum class drawing_kind {
  fill,
  line,
  sprite,
  point,
  ground_detail,
  image
};

enum class shadow_layer {
  none,
  receiver,
  occluder,
  shadow
};

// Centred screen coordinates before the perspective divide. Retaining w lets
// OpenGL clip the original triangle and interpolate its palette colours.
struct terrain_vertex {
  int32_t x;
  int32_t y;
  int32_t w;
  uint8_t colour;
};

struct draw_command {
  shadow_layer shadow{shadow_layer::none};
  drawing_kind kind{drawing_kind::fill};
  std::vector<point2s> points;
  uint8_t colour{0};
  uint8_t background{0};
  uint8_t mode{0};
  bool closed{false};
  int mark_scale{1}; // Display pixels per authored pixel for effect lines, dots and sprites.
  std::array<uint8_t, 16> pattern{};
  indexed_image const *image{nullptr};
  std::vector<vector3s> ground_marks;
  std::array<std::array<uint8_t, 16>, 8> ground_bitmaps{};
  std::vector<uint8_t> shades;                                                 // Alternate backend: one palette colour per vertex.
  std::vector<terrain_vertex> terrain_triangles;
  bool mesh{false};                                                            // Outlined SSH panels with a transparent pixel pattern.
  bool radial{false};                                                          // Blast plume: opaque centre fading to transparent edges in GL.
};

} // namespace flanker
