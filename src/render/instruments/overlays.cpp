#include "overlays.h"
#include <algorithm>
#include <format>

namespace flanker::instruments {
namespace {
class overlay {
public:
  overlay(address_space const &e, uint8_t index)
    : e{e},
      ink{static_cast<uint8_t>(index + e.get<uint8_t>(0x47e35c))} {}
  address_space const &e;
  uint8_t ink;
  point origin{};
  std::vector<command> result;
  command &add(command_kind kind, std::vector<point> points) {
    command c;
    c.kind = kind;
    c.colour = ink;
    c.clip = {-32768, -32768, 32767, 32767};
    c.points = std::move(points);
    for(auto &p : c.points) {
      p[0] += origin[0];
      p[1] += origin[1];
    }
    result.push_back(std::move(c));
    return result.back();
  }
  void bitmap(std::string asset, point p) {
    add(command_kind::bitmap, {p}).asset = std::move(asset);
  }
  void line(point a, point b, int width = -1) {
    add(command_kind::line, {a, b}).style = width;
  }
  void text(point p, std::string text) {
    auto &c{add(command_kind::text, {p})};
    c.text = std::move(text);
    c.font = e.get<uint32_t>(0x47e354);
  }
};
} // anonymous namespace

// Original 0x401930 visibility and 0x4019ed drawing: the final mixed controls,
// including keyboard, joystick, trim and autopilot, rather than raw device axes.
std::vector<command> control_position(address_space const &e) {
  auto const flags{e.get<uint8_t>(0x47baac)};
  if(!(flags & 8) || (flags & 64)) {
    return {};
  }
  overlay d{e, 10};
  d.line({200, 14}, {240, 14});
  d.line({220, -6}, {220, 56});
  d.line({200, 64}, {240, 64});
  int const x{narrow16(220 - divide(e.get<int16_t>(0x481b72) * 20, 4096))};
  int const y{narrow16(14 - divide(e.get<int16_t>(0x481b70) * 42, 4096))};
  d.add(command_kind::bitmap, {{x, y}}).offset = 0x47bae0;
  int const rudder{narrow16(220 - divide(e.get<int16_t>(0x481b74) * 20, 4096))};
  d.line({rudder, 59}, {rudder, 69});
  return d.result;
}

std::vector<command> view_direction(state const &e, int const y, int const width) {
  overlay d{e, 0};
  d.add(command_kind::polygon, {{-100, -100}, {100, -100}, {100, 100}, {-100, 100}});
  d.ink = static_cast<uint8_t>(e.get<uint8_t>(0x462db0) + e.get<uint8_t>(0x47e35c));
  int const x{-((e.get(0x481ddd) & 16383) + 68) * width / 16384};
  d.bitmap("heye.dat", {x, y});
  return d.result;
}

std::pair<std::vector<command>, int16_t> text_field(state const &e, text_definition const &definition) {
  auto const source{definition.formatter};
  int const x{definition.position[0]};
  int const y{definition.position[1]};
  int const length{definition.previous_length};
  auto const slot{definition.colour_slot};
  auto const fg{e.get<uint8_t>(0x462db0 + slot * 2U)};
  auto const bg{e.get<uint8_t>(0x462db1 + slot * 2U)};
  overlay d{e, bg};
  if(fg != bg && length > 0) {
    d.add(command_kind::polygon, {{x, y}, {narrow16(x + length * 8), y}, {narrow16(x + length * 8), narrow16(y + 7)}, {x, narrow16(y + 7)}});
  }
  std::string text;
  if(source == 0x41bcf0) {
    text = std::format("{:2}", e.get(0x46385c));
  } else if(source == 0x41be90) {
    text = std::format("{:3}", std::min(999, e.get(0x463c80) >> 11));
  } else if(source == 0x41bd50) {
    int const value{e.get<int16_t>(0x481e41) * 100 >> 12};
    int const rem{value % 100};
    for(int ch : {value / 100, -2, rem / 10, rem % 10}) {
      text.push_back(static_cast<char>(static_cast<uint8_t>(ch + 48)));
    }
  } else {
    throw format_error{"unknown cockpit text formatter"};
  }
  d.ink = static_cast<uint8_t>(fg + e.get<uint8_t>(0x47e35c));
  d.text({x, y}, text);
  return {std::move(d.result), narrow16(static_cast<int64_t>(text.size()))};
}

std::vector<command> bar(state const &e, bar_definition const &definition) {
  auto const &b{definition};
  int value{(b.flags & 2 ? e.get(b.source) >> (b.shift & 31) : e.get<int16_t>(b.source)) - b.minimum};
  value = b.span < 1 ? std::clamp(value, b.span, 0) : std::clamp(value, 0, b.span);
  int const size{divide(b.extent * value, b.span)};
  if((b.extent < 1 && size >= 0) || (b.extent >= 1 && size < 1)) {
    return {};
  }
  auto extent{b.size};
  extent[b.flags & 1 ? 0 : 1] = narrow16(size + (b.extent < 1 ? 1 : -1));
  overlay d{e, e.get<uint8_t>(0x462db0 + b.colour_slot * 2U)};
  int const x{b.position[0]};
  int const y{b.position[1]};
  d.add(command_kind::polygon, {{x, y}, {x + extent[0], y}, {x + extent[0], y + extent[1]}, {x, y + extent[1]}});
  return d.result;
}

std::vector<command> mini_hud(state &e, sine_table const &sines) {
  if(!(e.get<uint8_t>(0x4631b4) & 8)) {
    return {};
  }
  overlay d{e, e.get<uint8_t>(0x46318c)};
  d.origin = {narrow16(208 * e.get<int16_t>(0x47e2a2) / 1280 + 320), narrow16(130 * e.get<int16_t>(0x47e2a4) / 780 + 240)};
  d.bitmap("hminihud.dat", {0, 0});
  std::vector<point> points;
  int const count{e.get<int16_t>(0x4657e0)};
  int const width{e.get<int16_t>(0x4657e2)};
  if(count < 0 || count > 128) {
    throw format_error{"invalid mini-HUD vector size"};
  }
  for(int j{0}; j < count; ++j) {
    points.push_back({e.get<int16_t>(0x4657e4 + static_cast<uint32_t>(j) * 4), e.get<int16_t>(0x4657e6 + static_cast<uint32_t>(j) * 4)});
  }
  points = rotate_vectors(std::move(points), e.get(0x481f02), sines, {e.get<int16_t>(0x47e29a), e.get<int16_t>(0x47e29c)});
  for(size_t j{0}; j + 1 < points.size(); j += 2) {
    d.line(points[j], points[j + 1], width);
  }
  int const pitch{e.get(0x481f06) >> 5};
  int const y{narrow32(int64_t{pitch} * 44) >> 7};
  d.line({-44, y}, {60, y});
  d.text({44, y - 10}, std::format("{:2}", std::abs(pitch) * 90 >> 7));
  int const speed{divide(int64_t{e.get(0x481de1)} * 9, 5)};
  d.text({-60, -60}, std::format("{:4}", speed / 10 * 10));
  if(e.get(0x481f0a) < 600) {
    d.text({20, -60}, std::format("{:3}p", std::max(0, e.get(0x481f0a) - (e.get(0x463b84) >> 5))));
  } else {
    d.text({20, -60}, std::format("{:4}", e.get(0x481f12) / 10 * 10));
  }
  d.text({-60, 50}, std::format("{:3}", e.get(0x463c84) * 100 >> 12));
  d.text({36, 50}, std::format("{:3}", e.get(0x463c88) * 100 >> 12));
  e.put<uint16_t>(0x47e2dc, e.get<uint16_t>(0x47e2dc) | 1);
  return d.result;
}

std::vector<command> helmet_cue(state const &e, bool const wide_strokes) {
  if(e.get(0x481d2c) != 5 || (e.get<uint16_t>(0x481b80) & 8) || (e.get<uint16_t>(0x4820e0) & 1024)) {
    return {};
  }
  overlay d{e, static_cast<uint8_t>(e.get<uint8_t>(0x46318c) + 1)};
  int const x{e.get<int16_t>(0x481c04) * 1280 / 5461 + 320};
  int const y{e.get<int16_t>(0x48149e) - e.get<int16_t>(0x481c06) * 780 / 3727};
  bool const blink{(e.get(0x462b70) & 4) != 0};
  if(!e.get<int16_t>(0x481c14) || !blink) {
    d.bitmap("hhelmet.dat", {x, y});
  }
  if((e.get<uint16_t>(0x481b80) & 0x24) && (!(e.get<uint16_t>(0x481d30) & 4096) || !blink)) {
    // The original draws each arm in two adjacent rows or columns. A single
    // two-pixel stroke covers their shared edge when the display scale is fractional.
    for(bool vertical : {false, true}) {
      for(int offset{wide_strokes ? -1 : 0}; offset >= -1; --offset) {
        auto const at{[&](int along) {
          return vertical ? point{x + offset, y + along} : point{x + along, y + offset};
        }};
        d.line(at(28), at(72), wide_strokes ? 2 : -1);
        d.line(at(-28), at(-72), wide_strokes ? 2 : -1);
      }
    }
  }
  return d.result;
}
} // namespace flanker::instruments
