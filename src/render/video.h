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
  std::optional<double> detail_distance;
};
std::optional<point2s> parse_resolution(std::string_view text);
inline double constexpr default_detail_distance{12.0};
inline double constexpr minimum_detail_distance{0.25}, maximum_detail_distance{16.0};
double parse_fov(std::string_view text);
double parse_detail_distance(std::string_view text);
inline constexpr int default_damage_fragment_multiplier{4}, maximum_damage_fragment_multiplier{64};
int parse_damage_fragment_multiplier(std::string_view text);
void perspective(view_context &view, point2s size, std::optional<double> horizontal_fov = {});
} // namespace flanker
