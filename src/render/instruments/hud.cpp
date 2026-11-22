#include "hud.h"
#include <algorithm>
#include <cstdlib>
#include <format>

namespace flanker::instruments {
namespace {

int32_t qmul(int32_t const a, int32_t const b) {
  return narrow32(int64_t{a} * b) >> 14;
}
int32_t qdiv(int32_t const a, int32_t const b) {
  return divide(int64_t{a} * 16384, b);
}

std::string cstring(state const &e, uint32_t address) {
  std::string result;
  for(size_t i{0}; i < 256; ++i) {
    uint8_t const value{e.get<uint8_t>(address++)};
    if(!value) {
      return result;
    }
    result.push_back(static_cast<char>(value));
  }
  throw format_error{"unterminated instrument label"};
}

class hud_draw {
public:
  hud_draw(std::span<uint8_t const> data, state &e, sine_table const &sines, rectangle clip, uint32_t font)
    : data{data},
      e{e},
      sines{sines},
      clip{clip},
      font{font} {
    for(size_t i{0}; i < h.size(); ++i) {
      h[i] = binary_view{data}.read<int16_t>(i * 2);
    }
    colour = static_cast<uint8_t>(e.get<uint8_t>(0x46318c) + e.get<uint8_t>(0x47e35c));
  }
  std::span<uint8_t const> data;
  state &e;
  sine_table const &sines;
  std::array<int16_t, 79> h;
  std::vector<command> commands;
  point origin{};
  rectangle clip;
  uint32_t font;
  uint8_t colour;

  uint32_t offset(size_t index) const {
    return static_cast<uint16_t>(h.at(index)) - 4U;
  }
  point translated(int32_t x, int32_t y) const {
    return {x + origin[0], y + origin[1]};
  }
  command &add(command_kind kind) {
    command c;
    c.kind = kind;
    c.colour = colour;
    c.clip = clip;
    commands.push_back(std::move(c));
    return commands.back();
  }
  void bitmap(uint32_t offset, int32_t x, int32_t y, std::string asset = "hsu27hud.dat") {
    auto &c{add(command_kind::bitmap)};
    c.asset = std::move(asset);
    c.offset = offset;
    c.points = {translated(x, y)};
  }
  void symbol(size_t n, int32_t x = 0, int32_t y = 0) {
    bitmap(offset(n), x, y);
  }
  void symbol(size_t n, int32_t x = 0, int32_t y = 0) {
    bitmap(offset(n), x, y);
  }
  void line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t width = -1) {
    auto &c{add(command_kind::line)};
    c.points = {translated(x0, y0), translated(x1, y1)};
    c.style = width;
  }
  void text(int32_t x, int32_t y, std::string text) {
    auto &c{add(command_kind::text)};
    c.points = {translated(x, y)};
    c.text = std::move(text);
    c.font = font;
  }
  void at(size_t n, std::string text) {
    this->text(h.at(n), h.at(n + 1), std::move(text));
  }
  void at(size_t n, std::string text) {
    this->text(h.at(n), h.at(n + 1), std::move(text));
  }
  bool narrow(rectangle rect) {
    for(size_t i{0}; i < 4; ++i) {
      rect[i] = narrow16(rect[i] + origin[i % 2]);
    }
    for(size_t i{0}; i < 2; ++i) {
      clip[i] = std::max(clip[i], rect[i]);
      clip[i + 2] = std::min(clip[i + 2], rect[i + 2]);
    }
    return clip[0] <= clip[2] && clip[1] <= clip[3];
  }
  void ruler(int32_t value) {
    auto const previous_origin{origin};
    auto const previous_clip{clip};
    origin = {narrow16(origin[0] + h[33]), narrow16(origin[1] + h[34])};
    auto const s{std::span{h}.subspan(35)};
    if(narrow({s[0], s[1], s[2], s[3]})) {
      if(s[9]) {
        bitmap(static_cast<uint16_t>(s[9]) - 4U, 0, 0);
      }
      value = std::clamp(s[5] ? divide(int64_t{value} * s[4], s[5]) : value, int{s[7]}, int{s[8]});
      int32_t const remainder{value % s[6]}; value -= remainder; int32_t x{-divide(remainder * s[11], s[6])};
      if(s[10]) { bitmap(static_cast<uint16_t>(s[10]) - 4U, x, 0); }
      x += s[14]; int32_t const next_value{value + s[6]}, next_x{x + s[11]};
      auto const label{[](int32_t v){
        v /= 100; while(v < 0) { v += 36; } while(v > 36) { v -= 36; } return std::format("{:02}", v);
      }};
      for(int j{0}; j <= s[12]; ++j) {
        text(x, s[15], label(value));
        value -= s[6];
        if(value < s[7]) {
          break;
        }
        x -= s[11];
      }
      value = next_value;
      x = next_x;
      for(int j{0}; j < s[13]; ++j) {
        text(x, s[15], label(value));
        value += s[6];
        if(value > s[8]) {
          break;
        }
        x += s[11];
      }
    }
    origin = previous_origin;
    clip = previous_clip;
  }
  void heading_marker(int32_t value) {
    auto const s{std::span{h}.subspan(35)};
    value = std::clamp(s[5] ? divide(int64_t{value} * s[4], s[5]) : value, int{s[7]}, int{s[8]});
    int32_t const x{std::clamp(-divide(int64_t{value} * s[11], s[6]), int{s[0]}, int{s[2]})};
    symbol(10, x + h[33], h[34]);
  }
  void scale(size_t start, uint32_t bitmap, int32_t x, int32_t y, int32_t value) {
    auto const s{std::span{h}.subspan(start)};
    int32_t const v{std::clamp(value - s[0], 0, s[1] - s[0])};
    this->bitmap(bitmap, x, y + divide(v * s[2], s[1] - s[0]));
  }
  void range_mark(size_t index, int32_t value) {
    scale(62, offset(index), h[58], h[59], value);
  }
  void vector(size_t index, int32_t angle) {
    binary_view const raw{data};
    auto const at{offset(index)};
    int16_t const count{raw.read<int16_t>(at)};
    int16_t const width{raw.read<int16_t>(at + 2)};
    std::vector<point> points;
    for(int i{0}; i < count; ++i) {
      points.push_back({raw.read<int16_t>(at + 4 + static_cast<size_t>(i) * 4), raw.read<int16_t>(at + 6 + static_cast<size_t>(i) * 4)});
    }
    points = rotate_vectors(std::move(points), angle, sines, {e.get<int16_t>(0x47e29a), e.get<int16_t>(0x47e29c)});
    for(size_t i{0}; i + 1 < points.size(); i += 2) {
      line(points[i][0], points[i][1], points[i + 1][0], points[i + 1][1], width);
    }
  }
};

} // anonymous namespace

std::vector<point> rotate_vectors(std::vector<point> points, int32_t const angle, sine_table const &sines, point const aspect) {
  if(std::abs(angle) < 45) {
    return points;
  }
  int32_t const s{sine(angle, sines)};
  int32_t const c{sine(angle + 4096, sines)};
  for(auto &p : points) {
    auto const [x, y]{p};
    p = {narrow16((x * c >> 14) - (y * divide(s * aspect[0], aspect[1]) >> 14)), narrow16((x * divide(s * aspect[1], aspect[0]) >> 14) + (y * c >> 14))};
  }
  return points;
}

std::vector<command> hud(std::span<uint8_t const> const data, std::span<uint8_t const> const range_data, state &e, sine_table const &sines, angle_table const &atans, std::array<uint32_t, 2> const fonts, rectangle const clip) {
  hud_draw d{data, e, sines, clip, fonts[0]}; auto const &h{d.h};
  auto const g{[&](uint32_t address){ return e.get(address); }};
  auto const sh{[&](uint32_t address)->int32_t { return e.get<int16_t>(address); }};
  auto const uh{[&](uint32_t address)->int32_t { return e.get<uint16_t>(address); }};
  int32_t const sx{sh(0x463184)}, sy{sh(0x463188)}, wx{narrow16(divide(sx * 8, 25))}, wy{narrow16(divide(sy * 8, 25))};
  int32_t const bits{uh(0x481b80)}, flags{uh(0x481d30)}, mode{g(0x481d2c)}, nav{g(0x481d28)};
  int32_t lock{(bits & 0x24) != 0}, range_label{0};
  if(uh(0x4820e0) & 0x2000) { return {}; }
  if(mode < 0 || mode > 5 || nav < 0 || nav > 3) { throw format_error{"invalid HUD mode"}; }
  e.put<uint16_t>(0x47e2dc, uh(0x47e2dc) & ~1);
  uint32_t text_address{e.get<uint32_t>(0x4628f0 + static_cast<uint32_t>(mode * 4))};
  int32_t mask{-1};
  if(mode == 0) {
    text_address = e.get<uint32_t>(0x462908 + static_cast<uint32_t>(nav * 4));
    if(nav == 3) {
      d.symbol(72, h[67], h[68]);
      d.scale(69, d.offset(73), h[67], h[68], sh(0x481f50));
    }
    mask = nav == 0 ? 0x1c00 : 0x5c00;
    int32_t x{narrow16(divide(sh(0x48209d) * sx, 1138) >> 4)};
    int32_t y{narrow16(divide(sh(0x48209f) * sy, 1138) >> 4)};
    if(flags & 2) {
      d.symbol(2, x, -y);
    }
    if(flags & 0x8000) {
      int32_t const speed{narrow16(divide(sh(0x4820a1) * 9 + 45, 5))};
      int32_t const altitude{sh(0x4820a3)};
      d.at(21, std::format("{:4}", speed - speed % 10));
      d.at(23, std::format("{:4}", altitude - altitude % 10));
    }
    if(e.get<int8_t>(0x48209c) == 2) {
      x = narrow16(divide(sx * std::clamp(sh(0x4820b7), -364, 364), 1138));
      y = narrow16(divide(sy * std::clamp(sh(0x4820b9), -364, 364), 1138));
      d.line(x, -wy, x, wy);
      d.line(wx, y, -wx, y);
      for(int j{-2}; j < 3; ++j) {
        d.line((wx >> 1) * j, y + 3, (wx >> 1) * j, y - 3);
      }
      for(int j{-2}; j < 3; ++j) {
        d.line(x + 3, (wy >> 1) * j, x - 3, (wy >> 1) * j);
      }
    } else {
      mask |= 0x200;
    }
  } else if((mode == 1 || mode == 2 || mode == 5) && !lock && !(bits & 8)) {
    if(uh(0x462a30) & 16) {
      lock = 2;
    }
    if(mode == 1) {
      mask = 0x48;
      range_label = 150;
      for(int j{0}; j < sh(0x481b82); ++j) {
        int32_t const x{narrow16(qmul(wx, sh(0x481b8c + static_cast<uint32_t>(j * 8))))};
        int32_t const r{narrow16(qdiv(sh(0x481b8a + static_cast<uint32_t>(j * 8)), 18750))};
        d.scale(62, d.offset(4), x, h[59], r);
        if(j == sh(0x481b84)) {
          d.scale(62, d.offset(bits & 16 ? 6 : 15), x, h[59], r);
        }
      }
    } else {
      mask = 0x1e48;
      range_label = 25;
      if(sh(0x481c50)) {
        d.symbol(2, narrow16(divide(sh(0x481c00) * sx, 1138)), -narrow16(divide(sh(0x481c02) * sy, 1138)));
      }
    }
  } else if(mode == 3) {
    mask = 0x1e48;
    d.symbol(3, narrow16(divide(sh(0x481c00) * sx, 1138)), -narrow16(divide(sh(0x481c02) * sy, 1138)));
    if(bits & 16) {
      int32_t x{sh(0x481c34)};
      int32_t y{narrow16(-sh(0x481c36))};
      size_t const index{std::abs(x) > 500 || std::abs(y) > 500 ? 8U : 7U};
      x = std::clamp(x, -500, 500);
      y = std::clamp(y, -500, 500);
      d.symbol(index, divide(x * sx, 1138), divide(y * sy, 1138));
    }
  } else if(mode == 4 && !(bits & 8)) {
    mask = 0x11e42;
    if(e.get<int8_t>(0x481c55) == 2) {
      if(sh(0x481c50)) { d.symbol(2, narrow16(divide(sh(0x481c00) * sx, 1138)), -narrow16(divide(sh(0x481c02) * sy, 1138))); } else { d.symbol(9); }
    }
  }
  if(mask == -1) {
    if(!lock) {
      mask = 0x240;
      std::vector<std::array<int32_t, 3>> points;
      for(int32_t distance{200}; distance <= 700; distance += 100) {
        int16_t t{narrow16(divide(distance * 16, 1720))};
        t = narrow16(t * 20090 >> 9);
        int16_t ax{narrow16(sh(0x482048) * 4 - (sh(0x481f94) >> 5))};
        int16_t ay{narrow16(sh(0x482046) * 4 - (sh(0x481f74) >> 5))};
        ax = narrow16(qmul(ax, t));
        ay = narrow16(qmul(ay, t));
        int32_t const x{angle_atan2(-ax, g(0x481de1), atans)};
        int32_t const y{angle_atan2(ay, g(0x481de1), atans)};
        int32_t const a{angle_atan2(15, distance, atans)};
        points.push_back({narrow16(divide((x + a) * sx, 1138)), narrow16(divide((x - a) * sx, 1138)), narrow16(divide(y * sy, 1138))});
      }
      for(size_t i{1}; i < points.size(); ++i) {
        auto const &a{points[i - 1]};
        auto const &b{points[i]};
        d.line(a[0], a[2], b[0], b[2]);
        d.line(a[1], a[2], b[1], b[2]);
      }
    } else if(!(bits & 8)) {
      mask = 0x1b64b;
      d.symbol(2, narrow16(qmul(wx, sh(0x481c00))), -narrow16(qmul(wy, sh(0x481c02))));
      d.symbol(4, narrow16(qmul(wx, sh(0x481bfc))), -narrow16(qmul(wy, sh(0x481bfe))));
    } else {
      d.symbol(2, narrow16(divide(sx * std::clamp(sh(0x481bf8), -500, 500), 1138)), -narrow16(divide(sy * std::clamp(sh(0x481bfa), -500, 500), 1138)));
      mask = 0x18040;
      if(g(0x481be8) < 44800) {
        int32_t v{narrow16((g(0x481be8) >> 5) - 200)};
        v = v > 0 ? narrow16(qdiv(v, 1200)) : 0;
        int32_t const frame{std::clamp(qmul(v, 13), 0, 12)};
        uint32_t const offset{binary_view{range_data}.read<uint16_t>(static_cast<size_t>(frame * 2)) - 4U};
        d.bitmap(offset, divide(sh(0x481c08) * sx, 1138), -divide(sh(0x481c0a) * sy, 1138), "hrdist.dat");
      } else {
        mask = 0x1a0c8;
      }
    }
  }
  if(uh(0x463820) & 8192) {
    int32_t const x{narrow16(divide(sx * 364, 1138))};
    int32_t const y{narrow16(divide(sy * 364, 1138))};
    d.line(-x, -y, x, y);
    d.line(-x, y, x, -y);
  }
  int32_t speed{narrow16(g(0x481de1))};
  if(g(0x481f28)) { speed = std::max(speed, int{narrow16(integer_sqrt(static_cast<uint32_t>(divide(30 << 18, g(0x482054)))))}); }
  d.font = fonts[1]; int32_t v{narrow16(divide(speed * 9, 5))}; v = narrow16(v - v % 10); d.at(17, std::format("{:4}", v));
  if(g(0x481f0a) < 600) { d.at(19, std::format("{:3}p", narrow16(std::max(0, g(0x481f0a) - (g(0x463b84) >> 5))))); } else { v = narrow16(g(0x481f12)); d.at(19, std::format("{:4}", v - v % 10)); }
  d.font = fonts[0]; d.ruler(g(0x481ddd));
  if(mask & 32) { d.heading_marker(g(0x481ddd)); }
  if(mask & 4096) { d.symbol(0); }
  if(mask & 2048) { d.symbol(1); }
  if(mask & 1024) { d.vector(16, g(0x481f02)); }
  d.font = e.get<uint32_t>(0x47e350);
  if(lock && ((lock & 1) || (g(0x462b70) & 4))) { d.text(-114, -30, "\x80"); }
  if(bits & 16) { d.text(-114, -4, "\x88"); } else if(bits & 64) { d.text(-114, -4, "\x92"); }
  if(flags & 2048) { d.text(-114, 22, "\x91"); }
  if(flags & 4096) {
    if(!(bits & 8) && g(0x481c14) && (g(0x462b70) & 4)) { d.text(-8, 52, "\x8f\x90"); }
  } else {
    v = narrow16(g(0x481f12));
    d.at(19, std::format("{:4}", v - v % 10));
  }
  d.font = fonts[0];
  d.ruler(g(0x481ddd));
  if(mask & 32) {
    d.heading_marker(g(0x481ddd));
  }
  if(mask & 4096) {
    d.symbol(0);
  }
  if(mask & 2048) {
    d.symbol(1);
  }
  if(mask & 1024) {
    d.vector(16, g(0x481f02));
  }
  d.font = e.get<uint32_t>(0x47e350);
  if(lock && ((lock & 1) || (g(0x462b70) & 4))) {
    d.text(-114, -30, "\x80");
  }
  if(bits & 16) {
    d.text(-114, -4, "\x88");
  } else if(bits & 64) {
    d.text(-114, -4, "\x92");
  }
  if(flags & 2048) {
    d.text(-114, 22, "\x91");
  }
  if(flags & 4096) {
    if(!(bits & 8) && g(0x481c14) && (g(0x462b70) & 4)) {
      d.text(-8, 52, "\x8f\x90");
    }
  } else {
    if(flags & 16) {
      d.text(-8, 52, "\x8f\x90");
    }
    if(flags & 256) {
      d.text(-12, 68, "\x8e\x92\x82");
    }
  }
  d.font = e.get<uint32_t>(0x47e354);
  if(mask & 512) {
    int32_t pitch{narrow16(g(0x481f06))};
    if(!h[13]) {
      pitch >>= 5;
      int32_t const y{narrow16(h[55] * pitch >> 7)};
      d.line(h[53], y, h[54], y);
      d.at(56, std::format("{:2}", std::abs(pitch) * 90 >> 7));
      d.commands.back().points[0][1] += y;
    } else {
      auto const old_clip{d.clip};
      if(d.narrow({h[53], -h[55], h[54], h[55]})) {
        int32_t const y{narrow16(-narrow16(divide(pitch * sy, 1138)))};
        d.line(h[53], std::clamp(y, -int{h[55]}, int{h[55]}), h[54] - 16, std::clamp(y, -int{h[55]}, int{h[55]}));
        d.symbol(13, h[56], h[57] + y);
      }
      d.clip = old_clip;
    }
  }
  if(mask & 8) {
    d.symbol(65, h[58], h[59]);
    if(range_label == 0) {
      int32_t span{6250};
      if(!(flags & 4096)) {
        int32_t const value{narrow16(e.get<uint32_t>(0x481be8) >> 8)};
        span = 18750;
        range_label = 150;
        for(auto const &[limit, label] : std::array<std::array<int32_t, 2>, 5>{{{625, 5}, {1250, 10}, {3125, 25}, {6250, 50}, {12500, 100}}}) {
          if(value <= limit) {
            span = limit;
            range_label = label;
            break;
          }
        }
        d.range_mark(66, narrow16(qdiv(value, span)));
      } else {
        range_label = 50;
      }
      int32_t const maximum{sh(0x481bee)};
      int32_t const minimum{sh(0x481bf0)};
      if(maximum > 0) {
        d.range_mark(12, maximum > span ? 16384 : narrow16(qdiv(maximum, span)));
      }
      if(minimum > 0 && minimum <= span) {
        d.range_mark(12, narrow16(qdiv(minimum, span)));
      }
    }
    d.at(60, std::format("{:3}", range_label));
  }
  if(!(flags & 4096)) {
    if(mask & 8192) {
      int32_t x{narrow16(qmul(sine(uh(0x481bf2), sines), h[76]))};
      int32_t y{narrow16(qmul(sine(uh(0x481bf2) + 4096, sines), h[76]))};
      y = narrow16(divide(y * sh(0x47e29c), sh(0x47e29a)));
      int32_t const px{narrow16(h[74] + x)};
      int32_t const py{narrow16(h[75] + y)};
      x >>= 2;
      y >>= 2;
      d.line(h[74], h[75], px, py);
      d.line(px, py, px - x - (y >> 1), py - y + (x >> 1));
      d.line(px, py, px - x + (y >> 1), py - y - (x >> 1));
    }
    if(mask & 32768) {
      uint32_t const target{e.get<uint32_t>(0x481bd6)};
      v = narrow16(divide(g(target + 0x91) * 9, 5));
      d.at(21, std::format("{:4}", v - v % 10));
      d.at(23, std::format("{:3}0", divide(g(target + 0x29), 320)));
    }
    if((mask & 128) || (flags & 128)) {
      v = narrow16(g(0x481c10));
      d.at(27, std::format("{:2}.{}", v >> 4, ((v & 15) * 10) >> 4));
    }
  }
  if(mask & 16384) {
    v = narrow16(divide(g(0x4820af), 3200));
    d.at(29, std::format("{:3}.{:1}", v / 10, v % 10));
  }
  std::string label;
  for(uint32_t i{0}; i < 5; ++i) {
    label.push_back(static_cast<char>(e.get<uint8_t>(text_address + i)));
  }
  d.at(31, label);
  if((mask & 64) && sh(0x481c52)) {
    uint32_t const selected{e.get<uint32_t>(0x481e6f)};
    if(g(selected + 1) == 256) { d.at(25, std::format("{:3}", sh(0x481c4e))); } else if(sh(0x481e73)) {
      std::string const text{std::format("{:2} {}", sh(0x481c4e), cstring(e, selected + 5))}; d.text(h[25] - 12, h[26], text);
      if(bits & 128) {
        int32_t const x{h[25] - 12};
        int32_t const y{h[26]};
        int32_t const end{x + narrow16(static_cast<int64_t>(text.size()) * 8) + 2};
        d.line(x - 2, y - 2, end, y - 2);
        d.line(x - 2, y - 2, x - 2, y + 9);
        d.line(end, y + 9, x - 2, y + 9);
        d.line(end, y + 9, end, y - 2);
      }
    }
  }
  binary_view const raw{data};
  if(h[14]) {
    int32_t bits{(uh(0x481c52) & 126) >> 1};
    auto offset{d.offset(77)};
    while(bits) {
      if(bits & 1) {
        d.symbol(14, raw.read<int16_t>(offset), raw.read<int16_t>(offset + 2));
      }
      offset += 4;
      bits >>= 1;
    }
    bits = (uh(0x481c50) & 126) >> 1;
    offset = d.offset(78);
    int32_t index{1};
    while(bits) {
      if(bits & 1) {
        d.text(raw.read<int16_t>(offset), raw.read<int16_t>(offset + 2), std::to_string(index));
      }
      offset += 4;
      ++index;
      bits >>= 1;
    }
  }
  e.put<uint16_t>(0x47e2dc, uh(0x47e2dc) | 1);
  return d.commands;
}

} // namespace flanker::instruments
