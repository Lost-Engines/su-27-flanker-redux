#pragma once
#include <span>
#include <vector>
#include "render/types.h"

namespace flanker {
// SCE alternate terrain loader 0x43d130 and convex splitter 0x45b3d0.
// Returned indices refer to the original authored vertex array.
std::vector<std::vector<uint16_t>> partition_flat_terrain(std::span<point2s const> vertices);
// Split a height-mesh face in its horizontal plane, before camera clipping.
std::vector<uint16_t> triangulate_terrain_face(std::span<vector3s const> vertices, std::span<uint16_t const> indices);
}
