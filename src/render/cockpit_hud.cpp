#include "cockpit.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numbers>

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

  // Include pixel centres on the top and left edges of a filled span.
  static int first_pixel(double edge) { return static_cast<int>(std::ceil(edge - .5)); }
  int column(int x) const { return first_pixel(left + x * scale); }
  int row(int y) const { return first_pixel(top + y * scale); }
  double centre_x(double x) const { return left + (x + .5) * scale; }
  double centre_y(double y) const { return top + (y + .5) * scale; }

  void span(int y, double x0, double x1) const {
    int const first{std::max(clip[0], first_pixel(x0))};
    int const end{std::min(clip[2], first_pixel(x1))};
    if(first < end) {
      display.fill(static_cast<size_t>(y * display.width + first), static_cast<size_t>(end - first), ink);
    }
  }

  using vertex = std::array<double, 2>;
  void convex(std::initializer_list<vertex> vertices) const {
    auto const [lo, hi]{std::ranges::minmax(vertices, {}, [](vertex const &v) { return v[1]; })};
    int const end{std::min(clip[3], first_pixel(hi[1]))};
    for(int y{std::max(clip[1], first_pixel(lo[1]))}; y < end; ++y) {
      double const sample{y + .5};
      double x0{static_cast<double>(clip[2])}, x1{static_cast<double>(clip[0])};
      auto a{vertices.end() - 1};
      for(auto const &b : vertices) {
        if((sample >= (*a)[1]) != (sample >= b[1])) {
          double const x{(*a)[0] + (sample - (*a)[1]) * (b[0] - (*a)[0]) / (b[1] - (*a)[1])};
          x0 = std::min(x0, x);
          x1 = std::max(x1, x);
        }
        a = &b;
      }
      span(y, x0, x1);
    }
  }

  void line(double x0, double y0, double x1, double y1, double weight = 1) const {
    double const dx{x1 - x0}, dy{y1 - y0}, length{std::hypot(dx, dy)};
    double const half{std::max(1., weight * scale) / 2};
    double const tx{length ? half * dx / length : half}, ty{length ? half * dy / length : 0.};
    double const ax{centre_x(x0) - tx}, ay{centre_y(y0) - ty};
    double const bx{centre_x(x1) + tx}, by{centre_y(y1) + ty};
    convex({{ax - ty, ay + tx}, {bx - ty, by + tx}, {bx + ty, by - tx}, {ax + ty, ay - tx}});
  }

  // Range frames sweep clockwise from twelve o'clock in 30-degree steps.
  void ring(double x, double y, double radius, double weight = 1, int twelfths = 12) const {
    double const cx{centre_x(x)}, cy{centre_y(y)};
    double const half{std::max(1., weight * scale) / 2};
    double const outer{radius * scale + half}, inner{std::max(0., radius * scale - half)};
    double const sweep{2 * std::numbers::pi * twelfths / 12};
    double const end_x{std::sin(sweep)}, end_y{-std::cos(sweep)};
    int const end_row{std::min(clip[3], first_pixel(cy + outer))};
    for(int row{std::max(clip[1], first_pixel(cy - outer))}; row < end_row; ++row) {
      double const dy{row + .5 - cy};
      double const outside{std::sqrt(std::max(0., outer * outer - dy * dy))};
      double const inside{std::sqrt(std::max(0., inner * inner - dy * dy))};
      auto const band{[&](double l, double r) {
        if(twelfths == 12) {
          span(row, cx + l, cx + r);
          return;
        }
        int const end{std::min(clip[2], first_pixel(cx + r))};
        for(int col{std::max(clip[0], first_pixel(cx + l))}; col < end; ++col) {
          double const dx{col + .5 - cx};
          bool const after_start{dx >= 0}, before_end{dx * end_y >= dy * end_x};
          if(twelfths <= 6 ? after_start && before_end : after_start || before_end) {
            display.write(static_cast<size_t>(row * display.width + col), ink);
          }
        }
      }};
      band(-outside, -inside);
      band(inside, outside);
    }
  }

  // Each outer edge encloses the indicated native pixel. Leave the interior clear.
  void box(int x0, int y0, int x1, int y1, bool filled = false) const {
    double const cx{centre_x((x0 + x1) * .5)}, cy{centre_y((y0 + y1) * .5)};
    double const hw{std::max(1., (x1 - x0 + 1) * scale) * .5}, hh{std::max(1., (y1 - y0 + 1) * scale) * .5};
    double const l{cx - hw}, r{cx + hw}, t{cy - hh}, b{cy + hh}, stroke{std::max(1., scale)};
    int const end{std::min(clip[3], first_pixel(b))};
    for(int y{std::max(clip[1], first_pixel(t))}; y < end; ++y) {
      if(filled || hw <= stroke || y + .5 < t + stroke || y + .5 >= b - stroke) {
        span(y, l, r);
      } else {
        span(y, l, l + stroke);
        span(y, r - stroke, r);
      }
    }
  }

  void heading_pointer() const {
    double const cx{centre_x(3)}, base{top + 6 * scale}, half_width{2.5 * scale};
    convex({{cx, top}, {cx + half_width, base}, {cx - half_width, base}});
  }

  void path(std::initializer_list<point> vertices) const {
    for(size_t i{1}; i < vertices.size(); ++i) {
      auto const &a{vertices.begin()[i - 1]}, &b{vertices.begin()[i]};
      line(a[0], a[1], b[0], b[1]);
    }
  }

  void mirrored_marks(int axis, std::initializer_list<rectangle> marks) const {
    for(auto const &[x0, y0, x1, y1] : marks) {
      line(x0, y0, x1, y1);
      line(2 * axis - x0, y0, 2 * axis - x1, y1);
    }
  }

  void crosshair(int x, int y, int extent) const {
    line(x - extent, y, x - 2, y);
    line(x + 2, y, x + extent, y);
    line(x, y - extent, x, y - 2);
    line(x, y + 2, x, y + extent);
  }

  bool draw_symbol(instruments::command const &c, int width, int height, point anchor) const;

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

// Draw in the artwork's native coordinates. The caller applies the record's
// hotspot, the instrument clip and the same focal-plane scale as the panel.
bool hud_canvas::draw_symbol(instruments::command const &c, int width, int height, point anchor) const {
  if(c.asset == "hhelmet.dat") {
    ring(anchor[0], anchor[1], 49.5, 3);
    return true;
  }
  if(c.asset == "hminihud.dat") {
    line(0, 5, 12, 5);
    line(80, 5, 91, 5);
    line(41, 5, 51, 5);
    line(46, 0, 46, 10);
    mirrored_marks(46, {{4, 17, 11, 15}, {8, 28, 17, 23}, {25, 43, 30, 34}});
    return true;
  }
  if(c.asset == "hrdist.dat") {
    auto const [x, y]{anchor};
    crosshair(x, y, 8);
    box(x, y - 17, x + 1, y - 11, true);
    if(c.bitmap_index) ring(x, y, 13.5, 2, static_cast<int>(c.bitmap_index));
    return true;
  }
  if(c.asset != "hsu27hud.dat") return false;
  // These are header slots, so two slots can refer to the same artwork.
  switch(c.bitmap_index) {
  case 0: // Broken cross
    crosshair(8, 8, 8);
    break;
  case 1: // Fixed bank scale
    mirrored_marks(63, {{0, 0, 16, 0}, {7, 5, 16, 4}, {8, 10, 16, 8},
      {3, 16, 17, 12}, {10, 30, 23, 23}, {33, 52, 41, 38}});
    break;
  case 2: // Steering circle
  case 3: // Circle with centre cross
    ring(10, 10, 10);
    if(c.bitmap_index == 3) {
      line(9, 10, 11, 10);
      line(10, 9, 10, 11);
    }
    break;
  case 4: // Contact and designation boxes
  case 6:
  case 15:
    box(0, 0, width - 1, height - 1);
    break;
  case 5:
    box(0, 0, 1, 2, true);
    box(0, 6, 1, 8, true);
    break;
  case 7: // Diamond and crossed diamond
  case 8:
    path({{7, 0}, {13, 6}, {7, 12}, {1, 6}, {7, 0}});
    if(c.bitmap_index == 8) {
      line(1, 0, 13, 12);
      line(13, 0, 1, 12);
    }
    break;
  case 9:
    ring(19, 18, 18.5);
    box(19, 18, 19, 18, true);
    break;
  case 10: // Open course chevron
    line(1.5, 4, 5, 0, 1.5);
    line(5, 0, 8.5, 4, 1.5);
    break;
  case 11:
    line(1, 0, 1, 4);
    line(5, 0, 5, 4);
    break;
  case 12:
    box(1, 0, 6, 1, true);
    break;
  case 44: // Fixed heading index
    heading_pointer();
    break;
  case 45: // Moving heading tape
    box(0, height - 1, width - 1, height - 1, true);
    for(int x{21}; x < width; x += 30) {
      box(x, 0, x, height - 2, true);
    }
    break;
  case 65: // Range scale
    line(4, 0, 4, 145);
    for(int y{0}; y <= 145; y += 29) line(0, y, 4, y);
    break;
  case 66: // The landing and range scales share a hollow arrow.
  case 73:
    path({{0, 4}, {5, 4}, {10, 0}, {10, 2}, {20, 2}, {20, 6}, {10, 6}, {10, 8}, {5, 4}});
    break;
  case 72: // Approach scale, including its engraved 10 and -10 labels
    line(0, 8, 0, 136);
    for(int i{0}; i <= 8; ++i) line(0, 8 + 16 * i, i % 2 ? 2 : 5, 8 + 16 * i);
    for(auto const &[x, y] : {point{13, 0}, point{14, 138}}) {
      path({{x - 1, y + 2}, {x, y + 1}, {x, y + 8}});
      line(x, y, x, y + 1);
      path({{x + 5, y}, {x + 7, y}, {x + 8, y + 1}, {x + 8, y + 7},
        {x + 7, y + 8}, {x + 5, y + 8}, {x + 4, y + 7}, {x + 4, y + 1}, {x + 5, y}});
    }
    line(7, 142, 10, 142);
    break;
  default:
    return false;
  }
  return true;
}
} // anonymous namespace

void cockpit_renderer::hud_commands(framebuffer &display, double const scale, point const from_centre, std::span<instruments::command const> list) {
  hud_canvas canvas{display, scale, display.width / 2. + from_centre[0] * scale, display.height / 2. + from_centre[1] * scale};
  for(auto const &c : list) {
    canvas.clip = {std::max(0, canvas.column(c.clip[0])), std::max(0, canvas.row(c.clip[1])),
                   std::min(display.width, canvas.column(c.clip[2] + 1)), std::min(display.height, canvas.row(c.clip[3] + 1))};
    if(canvas.clip[0] >= canvas.clip[2] || canvas.clip[1] >= canvas.clip[3]) continue;
    canvas.ink = c.colour;
    auto const p{c.points.at(0)};
    if(c.kind == instruments::command_kind::line) {
      auto const q{c.points.at(1)};
      // The native width-two stroke adds a row below, or a column to the right.
      bool const horizontal{std::abs(q[0] - p[0]) > std::abs(q[1] - p[1])};
      double const dx{c.style == 2 && !horizontal ? .5 : 0.};
      double const dy{c.style == 2 && horizontal ? .5 : 0.};
      canvas.line(p[0] + dx, p[1] + dy, q[0] + dx, q[1] + dy, std::clamp(c.style, 1, 3));
    } else if(c.kind == instruments::command_kind::bitmap) {
      auto const record{std::span{data.cockpit_resources.at(c.asset)}.subspan(c.offset)};
      binary_view const header{record};
      int const w{header.read<uint16_t>(0)}, h{header.read<uint16_t>(2) & 32767};
      if(!w || !h) continue;
      point const anchor{header.read<int16_t>(4), header.read<int16_t>(6)};
      auto artwork{canvas};
      artwork.left += (p[0] - anchor[0]) * scale;
      artwork.top += (p[1] - anchor[1]) * scale;
      if(artwork.draw_symbol(c, w, h, anchor)) continue;
      // Preserve optional artwork with no known geometric interpretation.
      framebuffer mask{w, h};
      mask.origin = {narrow16(anchor[0]), narrow16(anchor[1])};
      mask.bitmap(record, {}, 1);
      artwork.lettering(mask, {});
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
