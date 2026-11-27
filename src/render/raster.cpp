#include "raster.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <utility>

namespace flanker {
namespace {

struct edge {
  int16_t x{0};
  int16_t start{0};
  int16_t end{0};
  int16_t error{0};
  int16_t remainder{0};
  int16_t whole{0};
  int16_t direction{1};
  int16_t height{0};

  void step() {
    x = narrow16(x + whole);
    error = narrow16(error - remainder);
    while(error < 0) {
      x = narrow16(x + direction);
      error = narrow16(error + height);
    }
  }
};

std::optional<std::pair<point2s, point2s>> clip_line(point2s a, point2s b, int const width, int const height) {
  auto const code{[&](point2s const &p){
    return (p[0] < 0 ? 1 : p[0] >= width ? 2 : 0) | (p[1] < 0 ? 4 : p[1] >= height ? 8 : 0);
  }};
  int cb{code(b)};
  for(size_t i{0}; i < 32; ++i) {
    int ca{code(a)};
    if(!(ca | cb)) {
      return std::pair{a, b};
    }
    if(ca & cb) {
      return std::nullopt;
    }
    if(ca == 0) {
      std::swap(a, b);
      std::swap(ca, cb);
    }
    if(ca & 3) {
      auto const x{narrow16((ca & 1) ? 0 : width - 1)};
      a = {x, narrow16(divide(narrow16(x - b[0]) * narrow16(a[1] - b[1]), narrow16(a[0] - b[0])) + b[1])};
    } else {
      auto const y{narrow16((ca & 4) ? 0 : height - 1)};
      a = {narrow16(divide(narrow16(a[0] - b[0]) * narrow16(y - b[1]), narrow16(a[1] - b[1])) + b[0]), y};
    }
  }
  throw std::runtime_error{"line clip did not terminate"};
}

} // anonymous namespace

framebuffer::framebuffer(int const width, int const height)
  : width{width},
    height{height},
    origin{narrow16(width / 2), narrow16(height / 2)} {
  if(width < 1 || height < 1 || width > 8192 || height > 8192) {
    throw std::invalid_argument{"framebuffer dimensions"};
  }
  pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
}

void framebuffer::clear(uint8_t const colour) {
  std::fill(pixels.begin(), pixels.end(), colour);
  colour_pixels.clear();
  colour_coverage.clear();
  std::fill(coverage.begin(), coverage.end(), uint8_t{0});
}

void framebuffer::resize(int const new_width, int const new_height) {
  if(width == new_width && height == new_height) {
    return;
  }
  framebuffer replacement{new_width, new_height};
  replacement.inherit_backend(*this);
  *this = std::move(replacement);
}

void framebuffer::composite(framebuffer const &source, double const scale) {
  if(!std::isfinite(scale) || scale <= 0) {
    throw std::invalid_argument{"invalid layer scale"};
  }
  if(!source.colour_coverage.empty() && colour_coverage.empty()) {
    colour_pixels.resize(pixels.size());
    colour_coverage.resize(pixels.size());
  }
  double const left{width / 2. - source.width * scale / 2.};
  double const top{height / 2. - source.height * scale / 2.};
  int const x0{std::max(0, static_cast<int>(std::ceil(left - .5)))};
  int const y0{std::max(0, static_cast<int>(std::ceil(top - .5)))};
  int const x1{std::min(width, static_cast<int>(std::ceil(left + source.width * scale - .5)))};
  int const y1{std::min(height, static_cast<int>(std::ceil(top + source.height * scale - .5)))};
  if(source.colour_coverage.empty() && active_shadow != shadow_layer::shadow && &source != this) {
    // Upscaled indexed artwork repeats source pixels across several columns
    // and rows. Map columns once, then merge equal colours into spans. This
    // also skips transparent stretches without visiting each destination pixel.
    struct column {
      int source;
      int begin;
      int end;
    };
    struct run {
      int begin;
      int end;
      uint8_t colour;
    };
    std::vector<column> columns;
    columns.reserve(static_cast<size_t>(std::max(0, x1 - x0)));
    for(int x{x0}; x < x1; ++x) {
      int const sx{std::clamp(static_cast<int>((x + .5 - left) / scale), 0, source.width - 1)};
      if(!columns.empty() && columns.back().source == sx) {
        columns.back().end = x + 1;
      } else {
        columns.push_back({sx, x, x + 1});
      }
    }
    std::vector<run> runs;
    runs.reserve(columns.size());
    for(int y{y0}; y < y1;) {
      int const sy{std::clamp(static_cast<int>((y + .5 - top) / scale), 0, source.height - 1)};
      int end{y + 1};
      while(end < y1 && std::clamp(static_cast<int>((end + .5 - top) / scale), 0, source.height - 1) == sy) {
        ++end;
      }
      runs.clear();
      for(auto const &c : columns) {
        auto const from{static_cast<size_t>(sy * source.width + c.source)};
        if(!source.coverage.empty() && !source.coverage[from]) {
          continue;
        }
        auto const colour{source.pixels[from]};
        if(!runs.empty() && runs.back().end == c.begin && runs.back().colour == colour) {
          runs.back().end = c.end;
        } else {
          runs.push_back({c.begin, c.end, colour});
        }
      }
      for(; y < end; ++y) {
        for(auto const &r : runs) {
          fill(static_cast<size_t>(y * width + r.begin), static_cast<size_t>(r.end - r.begin), r.colour);
        }
      }
    }
    return;
  }
  for(int y{y0}; y < y1; ++y) {
    int const sy{std::clamp(static_cast<int>((y + .5 - top) / scale), 0, source.height - 1)};
    for(int x{x0}; x < x1; ++x) {
      int const sx{std::clamp(static_cast<int>((x + .5 - left) / scale), 0, source.width - 1)};
      auto const from{static_cast<size_t>(sy * source.width + sx)};
      auto const to{static_cast<size_t>(y * width + x)};
      if(!source.coverage.empty() && !source.coverage[from]) {
        continue;
      }
      write(to, source.pixels[from]);
      if(!source.colour_coverage.empty() && source.colour_coverage[from]) {
        colour_pixels[to] = source.colour_pixels[from];
        colour_coverage[to] = 1;
      }
    }
  }
}
void framebuffer::fit(framebuffer const &source) {
  composite(source, std::min(double(width) / source.width, double(height) / source.height));
}

void framebuffer::blend(size_t const at, uint8_t const ink, double const opacity) {
  if(opacity <= 0) return;
  if(opacity >= 1) {
    write(at, ink);
    return;
  }
  if(colour_coverage.empty()) {
    colour_pixels.resize(pixels.size());
    colour_coverage.resize(pixels.size());
  }
  auto const &base{scene_palette[pixels[at]]};
  auto channels{colour_coverage[at] ? std::bit_cast<std::array<uint8_t, 4>>(colour_pixels[at])
                                    : std::array<uint8_t, 4>{base.red, base.green, base.blue, 255}};
  auto const &colour{scene_palette[ink]};
  auto const mix{[opacity](uint8_t a, uint8_t b){return static_cast<uint8_t>(std::lround(std::lerp(double(a), double(b), opacity)));}};
  channels = {mix(channels[0], colour.red), mix(channels[1], colour.green), mix(channels[2], colour.blue), 255};
  if(opacity >= .5) write(at, ink);
  if(!coverage.empty()) coverage[at] = 1;
  colour_pixels[at] = std::bit_cast<uint32_t>(channels);
  colour_coverage[at] = 1;
}

void framebuffer::tint_colours(int32_t strength, std::array<int32_t, 3> const &colour) {
  if(!strength) {
    return;
  }
  for(size_t i{0}; i < colour_coverage.size(); ++i) {
    if(colour_coverage[i]) {
      auto pixel{std::bit_cast<std::array<uint8_t, 4>>(colour_pixels[i])};
      for(size_t j{0}; j < 3; ++j) {
        pixel[j] = static_cast<uint8_t>(pixel[j] - (narrow32(int64_t{pixel[j] - colour[j]} * strength) >> 14));
      }
      colour_pixels[i] = std::bit_cast<uint32_t>(pixel);
    }
  }
}

void framebuffer::mark_span(size_t const at, size_t const count) {
  if(!shadow_receivers.empty() && (active_shadow == shadow_layer::receiver || active_shadow == shadow_layer::occluder)) {
    std::fill_n(shadow_receivers.begin() + static_cast<ptrdiff_t>(at), count, static_cast<uint8_t>(active_shadow == shadow_layer::receiver));
  }
  if(!coverage.empty()) {
    std::fill_n(coverage.begin() + static_cast<ptrdiff_t>(at), count, uint8_t{1});
  }
  if(!colour_coverage.empty()) {
    std::fill_n(colour_coverage.begin() + static_cast<ptrdiff_t>(at), count, uint8_t{0});
  }
}

void framebuffer::fill(size_t const at, size_t const count, uint8_t const colour) {
  if(active_shadow == shadow_layer::shadow) {
    for(size_t i{at}; i < at + count; ++i) {
      write(i, colour);
    }
    return;
  }
  mark_span(at, count);
  std::fill_n(pixels.begin() + static_cast<ptrdiff_t>(at), count, colour);
}

void framebuffer::copy_span(size_t at, framebuffer const &source, size_t from, size_t count) {
  if(at > pixels.size() || count > pixels.size() - at || from > source.pixels.size() || count > source.pixels.size() - from) {
    throw format_error{"framebuffer copy outside surface"};
  }
  std::copy_n(source.pixels.begin() + static_cast<ptrdiff_t>(from), count, pixels.begin() + static_cast<ptrdiff_t>(at));
  if(!source.coverage.empty()) {
    if(coverage.empty()) {
      coverage.resize(pixels.size(), 1);
    }
    std::copy_n(source.coverage.begin() + static_cast<ptrdiff_t>(from), count, coverage.begin() + static_cast<ptrdiff_t>(at));
  } else if(!coverage.empty()) {
    std::fill_n(coverage.begin() + static_cast<ptrdiff_t>(at), count, uint8_t{1});
  }
  if(!source.colour_coverage.empty()) {
    if(colour_coverage.empty()) {
      colour_coverage.resize(pixels.size(), 0);
      colour_pixels.resize(pixels.size());
    }
    std::copy_n(source.colour_coverage.begin() + static_cast<ptrdiff_t>(from), count, colour_coverage.begin() + static_cast<ptrdiff_t>(at));
    std::copy_n(source.colour_pixels.begin() + static_cast<ptrdiff_t>(from), count, colour_pixels.begin() + static_cast<ptrdiff_t>(at));
  } else if(!colour_coverage.empty()) {
    std::fill_n(colour_coverage.begin() + static_cast<ptrdiff_t>(at), count, uint8_t{0});
  }
}

void framebuffer::polygon(draw_command const &command, std::vector<mesh_span> *const mesh_spans) {
  /// Preserve the original inclusive edge coverage and pattern address phase.
  if(command.points.size() < 2) {
    return;
  }
  std::vector<point2s> points;
  points.reserve(command.points.size());
  for(auto const &p : command.points) {
    points.push_back({narrow16(p[0] + origin[0]), narrow16(p[1] + origin[1])});
  }
  int ymin{32767};
  int ymax{-32768};
  int xmin{32767};
  int xmax{-32768};
  for(auto const &p : points) {
    xmin = std::min(xmin, int{p[0]});
    xmax = std::max(xmax, int{p[0]});
    ymin = std::min(ymin, int{p[1]});
    ymax = std::max(ymax, int{p[1]});
  }
  if(xmin >= width || xmax < 0 || ymin >= height || ymax < 0) {
    return;
  }
  std::vector<edge> edges;
  edges.reserve(points.size());
  for(size_t i{0}; i < points.size(); ++i) {
    auto a{points[i]};
    auto b{points[(i + points.size() - 1) % points.size()]};
    if(a[1] == b[1]) {
      continue;
    }
    if(a[1] > b[1]) {
      std::swap(a, b);
    }
    if(b[1] < 0 || a[1] >= height) {
      continue;
    }
    int16_t const extent{narrow16(b[1] - a[1])};
    int16_t const raw_delta{narrow16(b[0] - a[0])};
    if(extent <= 0) {
      throw std::runtime_error{"polygon exceeds original edge range"};
    }
    int16_t const direction{static_cast<int16_t>(raw_delta < 0 ? -1 : 1)};
    int const delta{std::abs(int{raw_delta})};
    int16_t whole{0};
    int16_t remainder{narrow16(delta)};
    if(delta >= extent) {
      whole = narrow16(divide(narrow16(delta + 1), extent) - 1);
      remainder = narrow16(delta - whole * extent);
      whole = narrow16(whole * direction);
    }
    edge value{a[0], a[1], b[1], 0, remainder, whole, direction, extent};
    int16_t const skip{narrow16(-value.start)};
    if(skip > 0) {
      value.start = narrow16(value.start + skip);
      if(value.remainder != 0) {
        int32_t q{value.remainder * skip / value.height};
        if(value.remainder * skip % value.height == 0) {
          ++q;
          value.error = value.height;
        }
        value.x = narrow16(value.x + value.whole * skip + direction * q);
      }
    }
    edges.push_back(value);
  }
  if(edges.size() < 2) {
    return;
  }
  std::stable_sort(edges.begin(), edges.end(), [](edge const &a, edge const &b){
    return std::pair{a.start, a.x} < std::pair{b.start, b.x};
  });
  int y{std::max(ymin, 0)};
  int last{std::min(ymax, height - 1)};
  int const mesh_scale{command.mesh ? mesh_pixel_size() : 1};
  int const mesh_pitch{command.mesh ? (width + mesh_scale - 1) / mesh_scale : 0};
  std::vector<edge> active;
  std::vector<edge> pending;
  for(auto const &value : edges) {
    (value.start == y ? active : pending).push_back(value);
  }
  for(;;) {
    // Active edges are almost sorted and usually contain only two entries.
    // Stable insertion avoids a temporary heap allocation on every scanline.
    for(size_t i{1}; i < active.size(); ++i) {
      auto value{active[i]};
      size_t j{i};
      while(j && active[j - 1].x > value.x) {
        active[j] = active[j - 1];
        --j;
      }
      active[j] = value;
    }
    for(size_t i{0}; i + 1 < active.size(); i += 2) {
      int const x0{std::max(0, int{active[i].x})};
      int const x1{std::min(width - 1, int{active[i + 1].x})};
      if(x0 > x1) {
        continue;
      }
      size_t const begin{static_cast<size_t>(y * width + x0)};
      int const mode{command.mode & 7};
      if(mode == 0 || mode == 6 || mode == 7) {
        fill(begin, static_cast<size_t>(x1 - x0 + 1), command.colour);
        continue;
      }
      if((mode == 1 || mode == 4) && active_shadow != shadow_layer::shadow) {
        // Opaque stipples repeat every four/eight pixels. Write the repeated
        // bytes in spans, keeping the original absolute pattern phase and the
        // same coverage/shadow bookkeeping as a solid fill.
        auto const count{static_cast<size_t>(x1 - x0 + 1)};
        mark_span(begin, count);
        int const period{mode == 1 ? 4 : 8};
        auto const bits{command.pattern[static_cast<size_t>(y & (period - 1))]};
        size_t const phase{mode == 1 ? begin : static_cast<size_t>(x0)};
        std::array<uint8_t, 8> repeated;
        for(size_t i{0}; i < repeated.size(); ++i) {
          repeated[i] = bits & (1U << ((phase + i) & static_cast<size_t>(period - 1))) ? command.colour : command.background;
        }
        auto written{std::min(count, repeated.size())};
        std::memcpy(pixels.data() + begin, repeated.data(), written);
        while(written < count) {
          auto const chunk{std::min(written, count - written)};
          std::memcpy(pixels.data() + begin + written, pixels.data() + begin, chunk);
          written += chunk;
        }
        continue;
      }
      if(command.mesh) {
        // Sample the DOS 4x4 screen at its original scale. At 4K each dot
        // covers several pixels, and the polygon edges retain full resolution.
        int const row{y / mesh_scale};
        uint8_t const bits{static_cast<uint8_t>(command.pattern[row & 3] & 15)};
        if(bits) {
          for(int x{x0}, column{x0 / mesh_scale}; x <= x1; ++column) {
            int const end{std::min(x1 + 1, (column + 1) * mesh_scale)};
            if(bits & (1U << ((row * mesh_pitch + column) & 3))) {
              fill(static_cast<size_t>(y * width + x), static_cast<size_t>(end - x), command.colour);
              if(mesh_spans) {
                mesh_spans->push_back({x, end, y});
              }
            }
            x = end;
          }
        }
        continue;
      }
      for(int x{x0}; x <= x1; ++x) {
        size_t const pos{static_cast<size_t>(y * width + x)};
        if(mode == 3) {
          if(pixels[pos] == command.background) {
            write(pos, command.colour);
          }
        } else {
          int const size{mode == 1 || mode == 2 ? 4 : 8};
          size_t const column{size == 4 ? pos & 3 : static_cast<size_t>(x & 7)};
          bool const on{(command.pattern[static_cast<size_t>(y & (size - 1))] & (1U << column)) != 0};
          if(on) {
            write(pos, command.colour);
          } else if(mode == 1 || mode == 4) {
            write(pos, command.background);
          }
        }
      }
    }
    if(y >= last) {
      break;
    }
    std::erase_if(active, [y](edge const &value){return value.end <= y;});
    for(auto const &value : pending) {
      if(value.start == y) {
        active.push_back(value);
      }
    }
    std::erase_if(pending, [y](edge const &value){return value.start == y;});
    if(active.size() < 2) {
      break;
    }
    for(auto &value : active) {
      value.step();
    }
    ++y;
  }
}

void framebuffer::line(point2s a, point2s b, uint8_t const colour) {
  for(size_t i{0}; i < 2; ++i) {
    a[i] = narrow16(a[i] + origin[i]);
    b[i] = narrow16(b[i] + origin[i]);
  }
  auto const pair{clip_line(a, b, width, height)};
  if(!pair) {
    return;
  }
  a = pair->first;
  b = pair->second;
  if(a[1] > b[1]) {
    std::swap(a, b);
  }
  int x{a[0]};
  int y{a[1]};
  int dx{b[0] - x};
  int dy{b[1] - y};
  int const step{dx < 0 ? -1 : 1};
  dx = std::abs(dx);
  if(dy == 0) {
    fill(static_cast<size_t>(y * width + std::min(a[0], b[0])), static_cast<size_t>(dx + 1), colour);
  } else if(dx > dy) {
    int error{dx >> 1};
    for(int i{0}; i <= dx; ++i) {
      write(static_cast<size_t>(y * width + x), colour);
      x += step;
      error -= dy;
      if(error < 0) {
        error += dx;
        ++y;
      }
    }
  } else {
    int error{dy >> 1};
    for(int i{0}; i <= dy; ++i) {
      write(static_cast<size_t>(y * width + x), colour);
      ++y;
      error -= dx;
      if(error < 0) {
        error += dy;
        x += step;
      }
    }
  }
}

void framebuffer::bitmap(std::span<uint8_t const> const record, point2s const point, uint8_t const colour, int const scale) {
  binary_view const data{record, "bitmap"};
  auto const w{data.read<uint16_t>(0)};
  auto const hf{data.read<uint16_t>(2)};
  auto const row_bytes{data.read<uint16_t>(8)};
  int const h{hf & 32767};
  int const x0{narrow16(point[0] + origin[0] - data.read<int16_t>(4) * scale) - scale / 2};
  int const y0{narrow16(point[1] + origin[1] - data.read<int16_t>(6) * scale) - scale / 2};
  data.range(10, static_cast<size_t>(h) * row_bytes);
  data.require(row_bytes * 8 >= w, "short bitmap row");
  for(int row{0}; row < h; ++row) {
    int const y{y0 + row * scale};
    if(y + scale <= 0 || y >= height) {
      continue;
    }
    for(int column{0}; column < w; ++column) {
      int const x{x0 + column * scale};
      int const bit{(hf & 32768) ? column & 7 : 7 - (column & 7)};
      if(record[static_cast<size_t>(10 + row * row_bytes + column / 8)] & (1 << bit)) {
        stamp(x, y, scale, colour);
      }
    }
  }
}

void framebuffer::stamp(int x, int y, int size, uint8_t colour) {
  if(size == 1) {
    if(x >= 0 && x < width && y >= 0 && y < height) write(static_cast<size_t>(y * width + x), colour);
    return;
  }
  int const left{std::max(0, x)}, right{std::min(width, x + size)};
  if(left >= right) return;
  for(int row{std::max(0, y)}; row < std::min(height, y + size); ++row) {
    fill(static_cast<size_t>(row * width + left), static_cast<size_t>(right - left), colour);
  }
}

void framebuffer::point(point2s const point, uint8_t const colour, int const size) {
  stamp(point[0] + origin[0] - size / 2, point[1] + origin[1] - size / 2, size, colour);
}

void framebuffer::image(indexed_image const &source, std::array<int, 2> const position) {
  int const x0{position[0] + origin[0] - source.origin_x};
  int const y0{position[1] + origin[1] - source.origin_y};
  int const left{std::max(0, -x0)};
  int const right{std::min(int{source.width}, width - x0)};
  for(int y{std::max(0, -y0)}; y < std::min(int{source.height}, height - y0); ++y) {
    auto const source_row{static_cast<size_t>(y * source.width)};
    auto const target_row{static_cast<size_t>((y + y0) * width)};
    if(active_shadow == shadow_layer::shadow) {
      for(int x{left}; x < right; ++x) {
        if(source.coverage[source_row + static_cast<size_t>(x)]) {
          write(target_row + static_cast<size_t>(x + x0), source.pixels[source_row + static_cast<size_t>(x)]);
        }
      }
    } else {
      for(int x{left}; x < right;) {
        while(x < right && !source.coverage[source_row + static_cast<size_t>(x)]) {
          ++x;
        }
        int const begin{x};
        while(x < right && source.coverage[source_row + static_cast<size_t>(x)]) {
          ++x;
        }
        if(x == begin) {
          break;
        }
        auto const to{target_row + static_cast<size_t>(begin + x0)};
        auto const count{static_cast<size_t>(x - begin)};
        mark_span(to, count);
        std::copy_n(source.pixels.begin() + static_cast<ptrdiff_t>(source_row + static_cast<size_t>(begin)), count, pixels.begin() + static_cast<ptrdiff_t>(to));
      }
    }
  }
}

uint8_t framebuffer::ground_detail_colour(point2s const position) const {
  int const x{narrow16(position[0] + origin[0])};
  int const y{narrow16(position[1] + origin[1])};
  // Native get-pixel (0x45c31d) clips before reading. On rejection its
  // low return byte is the translated X coordinate, still used for tint.
  auto const underneath{x < 0 || x >= width || y < 0 || y >= height
    ? static_cast<uint8_t>(x) : pixels[static_cast<size_t>(y * width + x)]};
  return static_cast<uint8_t>(underneath == 220 || underneath == 226 ? 7 : 0);
}

void framebuffer::draw(std::span<draw_command const> const commands, scene_samples *const samples) {
  if(samples) {
    samples->ground_colours.clear();
    samples->mesh_spans.clear();
  }
  if(std::ranges::any_of(commands, [](auto const &c){return c.shadow == shadow_layer::shadow;})) {
    shadow_receivers.assign(pixels.size(), 1);
  }
  for(auto const &command : commands) {
    active_shadow = shadow_receivers.empty() ? shadow_layer::none : command.shadow;
    switch(command.kind) {
    case drawing_kind::image:
      if(command.image) {
        for(auto const &p : command.points) {
          image(*command.image, {p[0], p[1]});
        }
      }
      break;
    case drawing_kind::fill:
      polygon(command, samples && command.mesh ? &samples->mesh_spans.emplace_back() : nullptr);
      break;
    case drawing_kind::line:
      stroke_segments(command.points, command.closed, command.mesh ? mesh_pixel_size() : command.mark_scale,
        [&](point2s a, point2s b){line(a, b, command.colour);});
      break;
    case drawing_kind::sprite:
      for(auto const &p : command.points) {
        bitmap(command.pattern, p, command.colour, command.mark_scale);
      }
      break;
    case drawing_kind::ground_detail:
      if(!command.ground_marks.empty()) {
        auto const &first{command.ground_marks.front()};
        uint8_t const colour{ground_detail_colour({first[1], first[2]})};
        if(samples) {
          samples->ground_colours.push_back(colour);
        }
        for(auto const &mark : command.ground_marks) {
          if(mark[0] < 1) {
            point({mark[1], mark[2]}, colour);
          } else {
            bitmap(command.ground_bitmaps[static_cast<size_t>(mark[0] & 7)], {mark[1], mark[2]}, colour);
          }
        }
      }
      break;
    case drawing_kind::point:
      for(auto const &p : command.points) {
        point(p, command.colour, command.mark_scale);
      }
      break;
    }
  }
  active_shadow = shadow_layer::none;
  shadow_receivers.clear();
}

void framebuffer::save_ppm(std::filesystem::path const &path, std::array<rgb, 256> const &palette) const {
  std::ofstream file{path, std::ios::binary};
  file << "P6\n" << width << ' ' << height << "\n255\n";
  for(auto const pixel : rgba(palette)) {
    auto const colour{std::bit_cast<std::array<uint8_t, 4>>(pixel)};
    file.put(static_cast<char>(colour[0]));
    file.put(static_cast<char>(colour[1]));
    file.put(static_cast<char>(colour[2]));
  }
  if(!file) {
    throw std::runtime_error{"cannot write " + path.string()};
  }
}

void framebuffer::save_indices(std::filesystem::path const &path) const {
  std::ofstream file{path, std::ios::binary};
  file.write(reinterpret_cast<char const *>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
  if(!file) {
    throw std::runtime_error{"cannot write " + path.string()};
  }
}

void framebuffer::rgba(std::array<rgb, 256> const &palette, std::vector<uint32_t> &result) const {
  std::array<uint32_t, 256> colours;
  for(size_t i{0}; i < colours.size(); ++i) {
    auto const &p{palette[i]};
    colours[i] = std::bit_cast<uint32_t>(std::array<uint8_t, 4>{p.red, p.green, p.blue, 255});
  }
  result.resize(pixels.size());
  if(colour_coverage.empty()) {
    for(size_t i{0}; i < pixels.size(); ++i) {
      result[i] = colours[pixels[i]];
    }
  } else {
    for(size_t i{0}; i < pixels.size(); ++i) {
      result[i] = colour_coverage[i] ? colour_pixels[i] : colours[pixels[i]];
    }
  }
}

std::vector<uint32_t> framebuffer::rgba(std::array<rgb, 256> const &palette) const {
  std::vector<uint32_t> result;
  rgba(palette, result);
  return result;
}

} // namespace flanker
