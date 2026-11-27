#pragma once
#include <optional>
#include "render/types.h"

namespace flanker {
struct opengl_polygon {
  std::vector<std::array<int32_t, 2>> points;
  std::vector<uint8_t> colours;
  std::vector<uint8_t> alphas;
  bool smooth{false};
  bool blend{false};
  bool stipple{false};
  bool radial{false};
  uint8_t alpha{255};
  std::array<uint8_t, 128> mask{};
};
// Screen-space submission at 0x43df07 / 0x43e63b, independent of a GL context.
std::optional<opengl_polygon> prepare_opengl_polygon(draw_command const &command, int width, int height, point2s origin);
struct opengl_marks {
  std::vector<std::array<int32_t, 2>> points;
  bool line{false};
  int point_size{1};
};
// Scene outlines, distant points and bitmap substitutes at 0x43ec1d/0x43f421/0x43eea3.
std::optional<opengl_marks> prepare_opengl_marks(draw_command const &command, int width, int height, point2s origin);
} // namespace flanker
