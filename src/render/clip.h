#pragma once
#include <span>
#include <vector>
#include "render/types.h"

namespace flanker {

// A geometric outline suitable for expanding narrow or collapsed smoke strips.
std::vector<point2s> clip_project_quad(std::array<clip_point, 4> const &points, point2s scales);
std::vector<point2s> clip_project(std::span<clip_point const> points, point2s scales, bool closed);

} // namespace flanker
