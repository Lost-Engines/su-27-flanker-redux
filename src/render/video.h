#pragma once
#include <optional>
#include <string_view>
#include "render/types.h"

namespace flanker {
// FOV is horizontal. Without an override, retain the original vertical view
// and reveal more scenery at the sides of a widescreen window.
struct video_options {
  std::optional<point2s> resolution;
  std::optional<double> horizontal_fov;
};
std::optional<point2s> parse_resolution(std::string_view text);
double parse_fov(std::string_view text);
void perspective(view_context &view, point2s size, std::optional<double> horizontal_fov = {});
} // namespace flanker
