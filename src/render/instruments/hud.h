#pragma once
#include <array>
#include <string>
#include <vector>
#include "math/attitude.h"
#include "render/instruments/state.h"

namespace flanker::instruments {

using point = std::array<int32_t, 2>;
using rectangle = std::array<int32_t, 4>;
enum class command_kind {
  line,
  bitmap,
  text,
  polygon,
  image,
  polyline,
  world
};

struct command {
  command_kind kind{command_kind::line};
  uint8_t colour{0};
  uint8_t background{0};
  uint8_t mode{0};
  rectangle clip{};
  std::vector<point> points;
  int32_t style{-1};
  uint32_t offset{0};
  size_t bitmap_index{0}; // Slot in the sight artwork table, shared by raster and vector presentations.
  uint32_t font{0};
  bool closed{false};
  uint32_t selector{0};
  std::array<uint8_t, 0x108> world_record{};
  vector3i world_target{};
  std::string asset;
  std::string text;
};

std::vector<point> rotate_vectors(std::vector<point> points, int32_t angle, sine_table const &sines, point aspect);
std::vector<command> hud(std::span<uint8_t const> data, std::span<uint8_t const> range_data, state &values, sine_table const &sines, angle_table const &atans, std::array<uint32_t, 2> fonts, rectangle clip = {-127, -127, 127, 116});

} // namespace flanker::instruments
