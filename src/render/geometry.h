#pragma once
#include <array>
#include <optional>
#include <span>
#include <vector>
#include "render/types.h"
#include "resources/data_tables.h"

namespace flanker {

class materials {
public:
  explicit materials(data_tables const &image);
  void remap(data_tables const &image, uint32_t mapping_address, uint32_t gains_address);
  uint8_t flat(uint16_t material, int16_t ambient) const;
  uint8_t normal(uint16_t material, view_context const &view, basis3s const &basis, vector3s const &normal) const;
  std::array<uint8_t, 32> mapping;
  uint8_t base{0};
  std::optional<std::array<uint8_t, 32>> shade_gains;

private:
  uint8_t shade(uint8_t family, int16_t brightness) const;
  std::array<uint16_t, 16> levels;
  std::array<uint8_t, 16> families;
};

// Symmetric form of the original 0x402d20 / 0x402e70 viewport setup.
void set_projection(view_context &view, point2s viewport, vector3s frustum);
uint8_t scale_shift(vector3i const &position);

prepared_model prepare(model_transform const &model, view_context const &view, int16_t coordinate_shift);
void fast_projection(prepared_model &model, view_context const &view);
void clipped_projection(prepared_model &model);
int32_t outcode(int32_t x, int32_t y, int32_t z);
// May disable model.fast for the entire batch; callers must then clip its polygons.
std::vector<clip_point> project_vertices(prepared_model &model, std::span<vector3s const> points);
// Convert a normalized effect vertex back to the world's 1/32 depth units
// before applying the same detail scale as the terrain and actor queues.
int16_t effect_sort_depth(int32_t z, int precision_shift, double detail_distance);
int32_t facing(prepared_model const &model, vector3s const &point, vector3s const &normal);
int32_t model_distance(prepared_model const &model, vector3s const &point, int16_t detail_shift, double distance_multiplier = 1.0);
// Limit authored model complexity by projected pixel density. Visibility, light
// sizes, effects and painter-order keys continue to use the original distance.
int32_t screen_lod_distance(view_context const &view, vector3i const &position, int32_t distance);

} // namespace flanker
