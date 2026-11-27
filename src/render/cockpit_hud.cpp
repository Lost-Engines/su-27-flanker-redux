#include "cockpit.h"
#include <algorithm>
#include <cmath>

namespace flanker {
namespace {
using instruments::point;
using instruments::rectangle;

// Map the authored sight coordinates onto the same focal plane as the panel.
struct hud_canvas {
  framebuffer &display;
  double scale, left, top;
  rectangle clip{};
  uint8_t ink{};

  int column(int x) const { return static_cast<int>(std::ceil(left + x * scale - .5)); }
  int row(int y) const { return static_cast<int>(std::ceil(top + y * scale - .5)); }

  void line(point a, point b, int weight = 1) const {
    double const ax{left + (a[0] + .5) * scale}, ay{top + (a[1] + .5) * scale};
    double const dx{(b[0] - a[0]) * scale}, dy{(b[1] - a[1]) * scale};
    double const length2{dx * dx + dy * dy};
    double const edge{.5 + std::max(1., weight * scale) / 2};
    int const y0{std::max(clip[1], static_cast<int>(std::floor(ay + std::min(0., dy) - edge)))};
    int const y1{std::min(clip[3], static_cast<int>(std::ceil(ay + std::max(0., dy) + edge)))};
    for(int y{y0}; y < y1; ++y) {
      // Only visit the part of a diagonal within this scanline's footprint.
      double lo{0}, hi{1};
      if(dy != 0) {
        double const t{(y + .5 - ay) / dy}, dt{edge / std::abs(dy)};
        lo = std::clamp(t - dt, 0., 1.);
        hi = std::clamp(t + dt, 0., 1.);
      }
      double const x0{ax + dx * lo}, x1{ax + dx * hi};
      int const first{std::max(clip[0], static_cast<int>(std::floor(std::min(x0, x1) - edge)))};
      int const end{std::min(clip[2], static_cast<int>(std::ceil(std::max(x0, x1) + edge)))};
      for(int x{first}; x < end; ++x) {
        double const px{x + .5 - ax}, py{y + .5 - ay};
        double const t{length2 ? std::clamp((px * dx + py * dy) / length2, 0., 1.) : 0.};
        display.blend(static_cast<size_t>(y * display.width + x), ink, edge - std::hypot(px - dx * t, py - dy * t));
      }
    }
  }

  void symbol(framebuffer const &mask, point origin) const {
    auto const set{[&](int x, int y){
      return x >= 0 && x < mask.width && y >= 0 && y < mask.height && mask.pixels[static_cast<size_t>(y * mask.width + x)];
    }};
    for(int y{0}; y < mask.height; ++y) {
      for(int x{0}; x < mask.width; ++x) {
        if(!set(x, y)) continue;
        point const p{origin[0] + x, origin[1] + y};
        bool joined{false};
        for(point d : {point{1, 0}, point{0, 1}, point{1, 1}, point{-1, 1}}) {
          if(!set(x + d[0], y + d[1])) continue;
          // Join a diagonal only when the original dots have no right-angle path.
          if(d[0] && d[1] && (set(x + d[0], y) || set(x, y + d[1]))) continue;
          line(p, {p[0] + d[0], p[1] + d[1]});
          joined = true;
        }
        if(!joined) line(p, p);
      }
    }
  }

  void lettering(framebuffer const &mask, point origin) const {
    for(int y{0}; y < mask.height; ++y) {
      int const y0{std::max(clip[1], row(origin[1] + y))};
      int const y1{std::min(clip[3], row(origin[1] + y + 1))};
      for(int x{0}; x < mask.width;) {
        int const start{x};
        while(x < mask.width && mask.pixels[static_cast<size_t>(y * mask.width + x)]) ++x;
        int const x0{std::max(clip[0], column(origin[0] + start))};
        int const x1{std::min(clip[2], column(origin[0] + x))};
        if(x0 < x1) {
          for(int sy{y0}; sy < y1; ++sy) {
            display.fill(static_cast<size_t>(sy * display.width + x0), static_cast<size_t>(x1 - x0), ink);
          }
        }
        ++x;
      }
    }
  }
};
} // anonymous namespace

void cockpit_renderer::hud_commands(framebuffer &display, double const scale, point const from_centre, std::span<instruments::command const> list) {
  hud_canvas canvas{display, scale, display.width / 2. + from_centre[0] * scale, display.height / 2. + from_centre[1] * scale};
  for(auto const &c : list) {
    canvas.clip = {std::max(0, canvas.column(c.clip[0])), std::max(0, canvas.row(c.clip[1])),
                   std::min(display.width, canvas.column(c.clip[2] + 1)), std::min(display.height, canvas.row(c.clip[3] + 1))};
    if(canvas.clip[0] >= canvas.clip[2] || canvas.clip[1] >= canvas.clip[3]) continue;
    canvas.ink = c.colour;
    auto p{c.points.at(0)};
    if(c.kind == instruments::command_kind::line) {
      canvas.line(p, c.points.at(1), std::clamp(c.style, 1, 3));
    } else if(c.kind == instruments::command_kind::bitmap) {
      auto const record{std::span{data.cockpit_resources.at(c.asset)}.subspan(c.offset)};
      binary_view const header{record};
      int const w{header.read<uint16_t>(0)}, h{header.read<uint16_t>(2) & 32767};
      if(!w || !h) continue;
      framebuffer mask{w, h};
      mask.origin = {header.read<int16_t>(4), header.read<int16_t>(6)};
      mask.bitmap(record, {}, 1);
      canvas.symbol(mask, {p[0] - mask.origin[0], p[1] - mask.origin[1]});
    } else if(c.kind == instruments::command_kind::text && !c.text.empty()) {
      auto const &font{c.font == 2 ? large_font : small_font};
      int const rows{1 + static_cast<int>(std::ranges::count(c.text, '\n'))};
      framebuffer mask{static_cast<int>(c.text.size()) * font.width, rows * font.height};
      font.draw(mask, 0, 0, c.text, 1);
      canvas.lettering(mask, p);
    }
  }
}

} // namespace flanker
