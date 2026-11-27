#include "mirrors.h"
#include <algorithm>
#include <cmath>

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

model_transform mirror_geometry::camera(model_transform const &aircraft, view_context &view, vector3s const light, std::optional<point2s> const viewport) const {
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
  // The reflected scene keeps its own detail range at every display resolution.
  view.detail_distance = std::min(view.detail_distance, std::max(1.0, view.detail_distance / 4.0));
  view.frustum = frustum;
  view.viewport_size = viewport.value_or(point2s{narrow16(width), narrow16(height)});
  view.scales = scales;
  view.centre = {narrow16(view.viewport_size[0] / 2 + 1), narrow16(view.viewport_size[1] / 2 + 1)};
  return camera_transform(view, eye, {basis[2], basis[1], basis[0]}, light);
}

mirror_viewport mirror_geometry::layout(std::array<double, 2> const panel_origin, double const scale, std::array<int, 4> const clip) const {
  // Use the pixel centres sampled by framebuffer::composite for the surrounding artwork.
  auto const edge{[&](size_t axis, int offset){
    return static_cast<int>(std::ceil(panel_origin[axis] + (position[axis] + offset) * scale - .5));
  }};
  int const x{edge(0, 0)}, y{edge(1, 0)}, end_x{edge(0, width)}, end_y{edge(1, height)};
  int const left{std::max(x, clip[0])}, top{std::max(y, clip[1])};
  int const right{std::min(end_x, clip[2])}, bottom{std::min(end_y, clip[3])};
  mirror_viewport result;
  if(left >= right || top >= bottom) return result;

  result.projection_size = {narrow16(end_x - x), narrow16(end_y - y)};
  if(scale == 1.) {
    // The original surface has a four-byte row stride, also used by native callers.
    result.surface_size = {narrow16(stride), narrow16(height)};
    result.destination = {x, y};
  } else {
    result.surface_size = {narrow16(right - left), narrow16(bottom - top)};
    result.destination = {left, top};
  }
  result.origin = {narrow16(x + result.projection_size[0] / 2 - result.destination[0]),
                   narrow16(y + result.projection_size[1] / 2 - result.destination[1])};
  result.glass.reserve(spans.size());
  for(auto const &[row, first, last] : spans) {
    int const y0{std::max(top, edge(1, row))}, y1{std::min(bottom, edge(1, row + 1))};
    int const x0{std::max(left, edge(0, first))}, x1{std::min(right, edge(0, last + 1))};
    if(x0 < x1 && y0 < y1) result.glass.push_back({x0, y0, x1, y1});
  }
  return result;
}

void mirror_viewport::blit(framebuffer &target, framebuffer const &source) const {
  for(auto const &[x0, y0, x1, y1] : glass) {
    for(int y{y0}; y < y1; ++y) {
      auto const from{static_cast<size_t>((y - destination[1]) * source.width + x0 - destination[0])};
      target.copy_span(static_cast<size_t>(y * target.width + x0), source, from, static_cast<size_t>(x1 - x0));
    }
  }
}

bool mirror_geometry::visible(framebuffer const &target, std::array<int, 2> const origin) const {
  return !layout({double(origin[0]), double(origin[1])}, 1., {0, 0, target.width, target.height}).glass.empty();
}

void mirror_geometry::blit(framebuffer &target, framebuffer const &source, std::array<int, 2> const origin) const {
  blit(target, source, origin, {0, 0, target.width - 1, target.height - 1});
}

void mirror_geometry::blit(framebuffer &target, framebuffer const &source, std::array<int, 2> const origin, std::array<int, 4> const clip) const {
  if(source.width < width || source.height < height) {
    throw format_error{"mirror source is too small"};
  }
  layout({double(origin[0]), double(origin[1])}, 1., {std::max(0, clip[0]), std::max(0, clip[1]),
    std::min(target.width - 1, clip[2]) + 1, std::min(target.height - 1, clip[3]) + 1}).blit(target, source);
}
} // namespace flanker
