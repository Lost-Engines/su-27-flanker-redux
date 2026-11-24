#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "resources/shape.h"

namespace flanker {

struct scenery_placement {
  vector3s position{};
  uint16_t model{0};
  uint16_t angle{0};
  uint32_t live_actor{0};                                                      // Runtime association; absent from the ten-byte disk record.
};

struct terrain_face {
  vector3s normal{};
  std::vector<uint16_t> indices;
  std::vector<uint16_t> triangle_indices;
};

struct terrain_node {
  uint16_t kind{0};
  size_t offset{0};
  size_t stored_size{0};
  std::vector<terrain_node> children;
  std::vector<scenery_placement> placements;
  int16_t material{0};
  int16_t cutoff{0};
  uint16_t radius{0};
  uint8_t colour{0};
  std::vector<vector3s> vertices;
  std::array<int16_t, 6> bounds{};
  vector3s centre{};
  uint16_t edge_radius{0};
  std::array<uint16_t, 3> vertex_counts{};
  std::array<uint16_t, 3> face_counts{};
  std::vector<terrain_face> faces;
  std::optional<uint16_t> trailing_word;
};

struct terrain_cell {
  std::optional<terrain_node> geometry;
  std::optional<terrain_node> placements;
};

struct terrain_tile {
  uint16_t flags{0};
  bool detailed{false};
  std::vector<int16_t> height_bounds;
  std::optional<terrain_node> geometry;
  std::array<terrain_cell, 16> cells;
};

terrain_tile decode_terrain(std::span<uint8_t const> data, std::string const &name, bool alternate = false);
std::string cell_filename(int32_t east, int32_t north, int level);
std::array<int32_t, 2> cell_origin(int32_t east, int32_t north, int level = 2);

} // namespace flanker
