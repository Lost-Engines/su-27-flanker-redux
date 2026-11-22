#include "mirrors.h"
#include <algorithm>

namespace flanker {

mirror_geometry::mirror_geometry(std::span<uint8_t const> const resource, sine_table const &sines, std::array<int, 2> const aspect) {
  binary_view const data{resource, "mirror"};
  std::array<int16_t, 13> h;
  for(size_t j{0}; j < h.size(); ++j) {
    h[j] = data.read<int16_t>(j * 2);
  }
  width = h[2];
  height = h[3];
  stride = (width + 3) & ~3;
  position = {h[0], h[1]};
  show_aircraft = h[12] != 0;
  data.require(width > 0 && width <= 1024 && height > 0 && height <= 1024 && h[4] >= 0 && aspect[0] > 0 && aspect[1] > 0, "invalid dimensions");
  local.basis = {{{-16384, 0, 0}, {0, -16384, 0}, {0, 0, 16384}}};
  local.position = {h[5], h[6], h[7]};
  rotate(local.basis, 2, h[8], sines);
  rotate(local.basis, 1, h[9], sines);
  int const x{height < width ? h[11] : narrow16(divide(divide(width * h[11], height) * aspect[1], aspect[0]))};
  int const y{height < width ? narrow16(divide(divide(height * h[11], width) * aspect[0], aspect[1])) : h[11]};
  frustum = {narrow16(x), narrow16(y), 17320};
  int const ax{std::abs(x)};
  int const ay{std::abs(y)};
  data.require(ax > 0 || ay > 0, "invalid projection");
  int const near{std::min(ax, ay) * 16384};
  scales = {narrow16(ax < ay ? 16384 : near / ax), narrow16(ax < ay ? near / ay : 16384), narrow16(near / 17320)};
  for(int j{0}; j < h[4]; ++j) {
    size_t const at{26 + static_cast<size_t>(j) * 6};
    std::array<int16_t, 3> span{data.read<int16_t>(at), data.read<int16_t>(at + 2), data.read<int16_t>(at + 4)};
    data.require(span[0] >= 0 && span[0] < height && span[1] >= 0 && span[1] <= span[2] && span[2] < width, "span outside mirror");
    spans.push_back(span);
  }
}

model_transform mirror_geometry::camera(model_transform const &aircraft, view_context &view, vector3s const light) const {
  basis3s basis;
  for(size_t col{0}; col < 3; ++col) {
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += int32_t{aircraft.basis[j][i]} * local.basis[col][j];
      }
      basis[col][i] = narrow16(narrow32(sum) >> 14);
    }
  }
  auto const eye{transform_position(aircraft, local.position)};
  // These small images do not need the main view's extended scenery/model LOD
  // range. Keep native detail at low settings, without exceeding the main view.
  view.detail_distance = std::min(view.detail_distance, std::max(1.0, view.detail_distance / 4.0));
  view.frustum = frustum;
  view.viewport_size = {narrow16(width), narrow16(height)};
  view.scales = scales;
  view.centre = {narrow16(width / 2 + 1), narrow16(height / 2 + 1)};
  return camera_transform(view, eye, {basis[2], basis[1], basis[0]}, light);
}

bool mirror_geometry::visible(framebuffer const &target, std::array<int, 2> const origin) const {
  int const x{position[0] + origin[0]};
  int const y{position[1] + origin[1]};
  if(x >= target.width || y >= target.height || x + width <= 0 || y + height <= 0) {
    return false;
  }
  // The rectangular resource includes space outside the curved glass. Avoid a
  // complete scene render when only that empty border intersects the screen.
  return std::ranges::any_of(spans, [&](auto const &span){
    int const row{y + span[0]};
    return row >= 0 && row < target.height && x + span[1] < target.width && x + span[2] >= 0;
  });
}

void mirror_geometry::blit(framebuffer &target, framebuffer const &source, std::array<int, 2> const origin) const {
  blit(target, source, origin, {0, 0, target.width - 1, target.height - 1});
}

void mirror_geometry::blit(framebuffer &target, framebuffer const &source, std::array<int, 2> const origin, std::array<int, 4> const clip) const {
  if(source.width < width || source.height < height) {
    throw format_error{"mirror source is too small"};
  }
  int const x{position[0] + origin[0]};
  int const y{position[1] + origin[1]};
  for(auto const &span : spans) {
    int const row{y + span[0]};
    if(row < std::max(0, clip[1]) || row > std::min(target.height - 1, clip[3])) {
      continue;
    }
    int const left{std::max({int{span[1]}, clip[0] - x, -x})};
    int const right{std::min({int{span[2]}, clip[2] - x, target.width - 1 - x})};
    if(left <= right) {
      target.copy_span(static_cast<size_t>(row * target.width + x + left), source, static_cast<size_t>(span[0] * source.width + left), static_cast<size_t>(right - left + 1));
    }
  }
}
} // namespace flanker
