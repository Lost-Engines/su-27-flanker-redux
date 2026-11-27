#include "video.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include "render/geometry.h"

namespace flanker {
std::optional<point2s> parse_resolution(std::string_view const text) {
  if(text == "auto" || text == "window") {
    return {};
  }
  auto const separator{text.find_first_of("xX")};
  if(separator == std::string_view::npos) {
    throw std::invalid_argument{"--resolution must be auto or WIDTHxHEIGHT"};
  }
  point2s size;
  std::array<std::string_view, 2> const parts{text.substr(0, separator), text.substr(separator + 1)};
  for(size_t i{0}; i < 2; ++i) {
    int value{0};
    auto const part{parts[i]};
    auto const result{std::from_chars(part.data(), part.data() + part.size(), value)};
    if(result.ec != std::errc{} || result.ptr != part.data() + part.size() || value < 320 || value > 8192) {
      throw std::invalid_argument{"--resolution dimensions must be integers from 320 to 8192"};
    }
    size[i] = static_cast<int16_t>(value);
  }
  return size;
}
double parse_fov(std::string_view const text) {
  double value{0.0};
  auto const result{std::from_chars(text.data(), text.data() + text.size(), value)};
  if(result.ec != std::errc{} || result.ptr != text.data() + text.size() || !std::isfinite(value) || value < 30 || value > 150) {
    throw std::invalid_argument{"--fov must be a horizontal angle from 30 to 150 degrees"};
  }
  return value;
}
double parse_detail_distance(std::string_view const text) {
  double value{0.0};
  auto const result{std::from_chars(text.data(), text.data() + text.size(), value)};
  if(result.ec != std::errc{} || result.ptr != text.data() + text.size() || !std::isfinite(value) || value < minimum_detail_distance || value > maximum_detail_distance) {
    throw std::invalid_argument{"detail distance must be a multiplier from 0.25 to 16"};
  }
  return value;
}
int parse_damage_fragment_multiplier(std::string_view const text) {
  int value{};
  auto const result{std::from_chars(text.data(), text.data() + text.size(), value)};
  if(result.ec != std::errc{} || result.ptr != text.data() + text.size() || value < 0 || value > maximum_damage_fragment_multiplier) {
    throw std::invalid_argument{"damage fragment multiplier must be a whole number from 0 to 64"};
  }
  return value;
}
void perspective(view_context &view, point2s const size, std::optional<double> const horizontal_fov) {
  if(size[0] <= 0 || size[1] <= 0) {
    throw std::invalid_argument{"invalid perspective dimensions"};
  }
  if(horizontal_fov && (!std::isfinite(*horizontal_fov) || *horizontal_fov < 30 || *horizontal_fov > 150)) {
    throw std::invalid_argument{"invalid field of view"};
  }
  double const aspect{double(size[0]) / size[1]};
  double const right{horizontal_fov ? std::tan(*horizontal_fov * std::numbers::pi / 360.) : (7500. / 17320.) * aspect};
  double const bottom{right / aspect};
  double const unit{std::min(17320., 30000. / std::max({1., right, bottom}))};
  set_projection(view, size, {static_cast<int16_t>(std::lround(right * unit)), static_cast<int16_t>(std::lround(bottom * unit)), static_cast<int16_t>(std::lround(unit))});
}
} // namespace flanker
