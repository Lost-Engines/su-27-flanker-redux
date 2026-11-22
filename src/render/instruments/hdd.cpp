#include "hdd.h"
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <format>
#include "render/instruments/gauges.h"

namespace flanker::instruments {
namespace {
int32_t qmul(int32_t a, int32_t b) {
  return narrow32(int64_t{a} * b) >> 14;
}
int32_t qdiv(int32_t a, int32_t b) {
  return divide(int64_t{a} * 16384, b);
}
std::string label(state const &e, uint32_t p) {
  std::string text;
  for(size_t i{0}; i < 256; ++i) {
    char const c{static_cast<char>(e.get<uint8_t>(p++))};
    if(!c) {
      return text;
    }
    text += c;
  }
  throw format_error{"unterminated HDD label"};
}
vector3s short_vector(vector3i const &v) {
  uint64_t maximum{0};
  for(auto x : v) {
    maximum = std::max(maximum, static_cast<uint64_t>(std::abs(int64_t{x})));
  }
  int const shift{maximum ? static_cast<int>(std::bit_width(maximum)) - 14 : 0};
  vector3s result;
  for(size_t i{0}; i < 3; ++i) {
    result[i] = narrow16(shift >= 0 ? v[i] >> shift : shift_left(v[i], static_cast<unsigned>(-shift)));
  }
  return result;
}

class display {
public:
  display(std::span<uint8_t const> data, state &e, sine_table const &sines, angle_table const &atans, uint32_t font, rectangle clip)
    : data{data}, e{e}, sines{sines}, atans{atans}, font{font}, clip{clip} {
    ink(e.get<uint8_t>(0x46304c));
  }
  std::span<uint8_t const> data;
  state &e;
  sine_table const &sines;
  angle_table const &atans;
  uint32_t font;
  rectangle clip;
  uint8_t colour{0};
  std::vector<command> out;
  int32_t g(uint32_t p) const {
    return e.get(p);
  }
  int16_t h(uint32_t p) const {
    return e.get<int16_t>(p);
  }
  uint32_t u(uint32_t p) const {
    return e.get<uint32_t>(p);
  }
  void ink(int32_t v) {
    colour = static_cast<uint8_t>(v + e.get<uint8_t>(0x47e35c));
  }
  command &add(command_kind kind) {
    command c;
    c.kind = kind;
    c.colour = colour;
    c.clip = clip;
    out.push_back(std::move(c));
    return out.back();
  }
  void symbol(size_t n, int32_t x = 0, int32_t y = 0) {
    auto &c{add(command_kind::bitmap)};
    c.offset = binary_view{data}.read<uint16_t>(n * 2) - 4U;
    c.asset = "tv.dat";
    c.points = {{x, y}};
  }
  void line(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    add(command_kind::line).points = {{x0, y0}, {x1, y1}};
  }
  void line(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    add(command_kind::line).points = {{x0, y0}, {x1, y1}};
  }
  void thick(point a, point b, int width) {
    line(a[0], a[1], b[0], b[1]);
    point const step{std::abs(b[1] - a[1]) < std::abs(b[0] - a[0]) ? point{0, 1} : point{1, 0}};
    if(width > 1) {
      line(a[0] + step[0], a[1] + step[1], b[0] + step[0], b[1] + step[1]);
    }
    if(width > 2) {
      line(a[0] - step[0], a[1] - step[1], b[0] - step[0], b[1] - step[1]);
    }
  }
  void text(int32_t x, int32_t y, std::string value) {
    auto &c{add(command_kind::text)};
    c.points = {{x, y}};
    c.text = std::move(value);
    c.font = font;
  }
  void polygon(std::vector<point> points) {
    add(command_kind::polygon).points = std::move(points);
  }
  void text(int32_t x, int32_t y, std::string value) {
    auto &c{add(command_kind::text)};
    c.points = {{x, y}};
    c.text = std::move(value);
    c.font = font;
  }
  void polygon(std::vector<point> points) {
    add(command_kind::polygon).points = std::move(points);
  }
  void background(int32_t flags) {
    if(flags & 0x401) {
      ink(flags & 1024 ? 69 : 68);
      polygon({{-66, -64}, {66, -64}, {66, 64}, {-66, 64}});
    }
    if(flags & 512) {
      ink(67);
      polygon({{0, 64}, {-66, 32}, {-66, 64}, {66, 64}, {66, 32}});
    }
    if(flags & 2) {
      ink(76);
      for(int y : {-33, 0, 33}) {
        line(-66, y, 66, y);
      }
      for(int x : {-34, 0, 34}) {
        line(x, -64, x, 64);
      }
    }
    ink(e.get<uint8_t>(0x46304c));
    if(flags & 4) {
      auto s{std::to_string(1U << (g(0x483108) & 31))};
      text(51 - static_cast<int>(s.size()) * 4, 52, s);
    }
    if(flags & 8) {
      auto s{std::to_string(h(0x4830f8))};
      text(-51 - static_cast<int>(s.size()) * 4, 52, s);
    }
    if(flags & 32) {
      symbol(9, narrow16(qmul(h(0x482dc8), 66)), narrow16(qmul(h(0x483100), 64)));
    }
    if(flags & 64) {
      line(-20, -20, 20, -20);
      line(-20, -20, -20, 20);
      line(20, 20, -20, 20);
      line(20, 20, 20, -20);
    }
    if(flags & 128) {
      symbol(11, narrow16(qmul(h(0x482dc8), 61)), -63);
      symbol(10, -65, narrow16(qmul(h(0x483100), 59)));
    }
    if(flags & 256) {
      symbol(9);
    }
  }
  void contact(int32_t flags, point p, int32_t heading) {
    symbol(1U + (static_cast<uint32_t>(flags) & 7U), p[0], p[1]);
    if(flags & 8) {
      int16_t const a{narrow16(heading - g(0x481ddd))};
      int32_t const dx{-sine(a, sines) >> 12};
      int32_t const dy{-sine(a + 4096, sines) >> 12};
      line(p[0] + dx, p[1] + dy, p[0] + 2 * dx, p[1] + 2 * dy);
    }
  }
  void cache() {
    e.put(0x4830fc, g(0x462b70) + 72); e.put(0x46565c, 0);
    uint8_t const team{e.get<uint8_t>(0x481d62)}; int32_t const n{e.get<uint16_t>(0x481b80) & 0x50 ? h(0x481b82) : 0};
    std::vector<uint32_t> pointers; if(n > 0) { for(int32_t j{0}; j < n; ++j) { pointers.push_back(u(0x481b86 + static_cast<uint32_t>(j * 8))); } e.put(0x46565c, h(0x481b84)); } else if(u(0x481bd6)) { pointers.push_back(u(0x481bd6)); }
    std::vector<std::array<int32_t, 6>> rows;
    for(uint32_t p : pointers) {
      auto const position{e.vector<int32_t>(p + 0x25)};
      rows.push_back({e.get<uint16_t>(p + 16), position[0], position[1], position[2], angle_atan2(-h(p + 0x99), h(p + 0x95), atans) & 16383, e.get<uint8_t>(p + 18) == team ? 14 : 13});
    }
    uint32_t const table{u(0x468fd0 + (team & 7U) * 4)};
    int32_t count{g(table + 1)};
    auto const player{e.vector<int32_t>(0x481d75)};
    for(uint32_t p{table + 5}, scanned{0}; count > 0 && scanned < 65536; p += 22, ++scanned) {
      auto const id{e.get<uint16_t>(p)}; if(!id) { continue; } --count; auto const position{e.vector<int32_t>(p + 6)}; vector3i delta;
      for(size_t i{0}; i < 3; ++i) { delta[i] = narrow32(int64_t{position[i]} - player[i]); }
      if(id != e.get<uint16_t>(0x481d60) && approximate_distance(delta) <= 4800000 && std::ranges::none_of(rows, [id](auto const &r){ return r[0] == id; })) {
        rows.push_back({id, position[0], position[1], position[2], h(p + 20), h(p + 18)}); if(rows.size() == 30) { break; }
      }
    }
    if(rows.size() > 30) {
      throw format_error{"too many HDD contacts"};
    }
    for(size_t j{0}; j < rows.size(); ++j) {
      uint32_t const p{0x482dd0 + static_cast<uint32_t>(j * 18)};
      auto const &row{rows[j]};
      e.put<uint16_t>(p, row[0]);
      for(uint32_t k{0}; k < 3; ++k) {
        e.put(p + 2 + k * 4, row[k + 1]);
      }
      e.put<int16_t>(p + 14, row[4]);
      e.put<int16_t>(p + 16, row[5]);
    }
    e.put(0x465658, static_cast<int32_t>(rows.size()));
  }
  void target_angles() {
    auto const position{e.vector<int32_t>(0x481d75)};
    if(e.get<int8_t>(0x481c54) == 5) {
      int32_t const pitch{e.get<uint16_t>(0x481c2e)};
      int32_t const yaw{narrow16(h(0x481c2c) - g(0x481ddd))};
      int32_t const c{sine(pitch + 4096, sines)};
      vector3s const direction{narrow16(qmul(sine(yaw + 4096, sines), c)), narrow16(sine(pitch, sines)), narrow16(qmul(sine(yaw, sines), c))};
      bool const hit{direction[1] < -856};
      e.put<int16_t>(0x481c1e, hit);
      if(hit) {
        int32_t const span{-qdiv(position[1], direction[1])};
        e.set_vector(0x481c20, vector3i{narrow32(int64_t{position[0]} + (int64_t{span} * direction[0] >> 14)), 0, narrow32(int64_t{position[2]} + (int64_t{span} * direction[2] >> 14))});
      }
    }
    auto delta{e.vector<int32_t>(0x481c20)};
    for(size_t i{0}; i < 3; ++i) {
      delta[i] = narrow32(int64_t{delta[i]} - position[i]);
    }
    auto const short_delta{short_vector(delta)};
    vector3s local;
    for(uint32_t j{0}; j < 3; ++j) {
      local[j] = narrow16(dot14(e.vector(0x481d63 + j * 6), short_delta));
    }
    e.put<int16_t>(0x481c34, angle_atan2(local[2], local[0], atans));
    e.put<int16_t>(0x481c36, angle_atan2(local[1], integer_sqrt(static_cast<uint32_t>(local[0] * local[0] + local[2] * local[2])), atans));
  }
  void projection(int16_t left, int16_t top, int16_t right, int16_t bottom, int16_t depth) {
    uint32_t constexpr v{0x482ff0};
    e.put<int16_t>(v + 0xe1, left); e.put<int16_t>(v + 0xe3, top); e.put<int16_t>(v + 0xe5, right); e.put<int16_t>(v + 0xe7, bottom); e.put<int16_t>(v + 0xe9, depth > 0 ? depth : -1);
    int32_t const width{h(v + 8)}, height{h(v + 10)}, x{std::max(std::abs(int{left}), std::abs(int{right}))}, y{std::max(std::abs(int{top}), std::abs(int{bottom}))}, near{std::min(x, y) << 14};
    e.put<int16_t>(v + 4, h(v + 12) + divide(width * left, left - right ? left - right : 1)); e.put<int16_t>(v + 6, h(v + 14) + divide(height * top, top - bottom ? top - bottom : 1));
    e.put<int16_t>(v + 0x20, (width >> 1) + 1); e.put<int16_t>(v + 0x22, (height >> 1) + 1);
    e.set_vector(v + 0x1a, vector3s{narrow16(x < y ? 16384 : divide(near, x)), narrow16(x < y ? divide(near, y) : 16384), narrow16(divide(near, depth > 0 ? depth : -1))});
    auto const b{e.basis(v + 0xa1)};
    auto const p{e.vector<int32_t>(v + 0xb3)};
    int32_t const a{b[0][0]};
    int32_t const bb{b[0][1]};
    int32_t const c{b[0][2]};
    int32_t const d{b[1][0]};
    int32_t const ee{b[1][1]};
    int32_t const f{b[1][2]};
    int32_t const gg{b[2][0]};
    int32_t const hh{b[2][1]};
    int32_t const i{b[2][2]};
    int16_t const determinant{narrow16(qmul(qmul(bb, f), gg) - qmul(qmul(c, ee), gg) - qmul(qmul(bb, d), i) - qmul(qmul(f, a), hh) + qmul(qmul(c, d), hh) + qmul(qmul(ee, a), i))};
    int16_t const scale{narrow16(divide(0x10000000, determinant))};
    basis3s inverse{{{narrow16(qmul(ee, i) - qmul(f, hh)), narrow16(qmul(c, hh) - qmul(bb, i)), narrow16(qmul(bb, f) - qmul(c, ee))}, {narrow16(qmul(f, gg) - qmul(d, i)), narrow16(qmul(i, a) - qmul(c, gg)), narrow16(qmul(c, d) - qmul(f, a))}, {narrow16(qmul(d, hh) - qmul(ee, gg)), narrow16(qmul(bb, gg) - qmul(hh, a)), narrow16(qmul(ee, a) - qmul(bb, d))}}};
    for(auto &column : inverse) {
      for(auto &value : column) {
        value = narrow16(value * scale >> 14);
      }
    }
    vector3i translated;
    for(size_t k{0}; k < 3; ++k) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += int64_t{inverse[j][k]} * p[j];
      }
      translated[k] = narrow32(-sum);
    }
    e.set_basis(v + 0x28, inverse);
    e.set_vector(v + 0x3a, translated);
    e.put<uint32_t>(v + 0x24, v + 0x28);
  }
  void camera(vector3i position, vector3s forward, vector3s up, uint8_t flags) {
    if(flags & 1) {
      forward = normalise14(forward).first;
    }
    if(flags & 2) {
      up = normalise14(up).first;
      int16_t const projection{narrow16(dot14(forward, up))};
      for(size_t j{0}; j < 3; ++j) {
        up[j] = narrow16(up[j] - qmul(forward[j], projection));
      }
      up = normalise14(up).first;
    }
    basis3s const basis{cross14(up, forward), up, forward};
    basis3s inverse;
    vector3i translation;
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        inverse[j][i] = basis[i][j];
        sum += narrow32(int64_t{position[j]} * basis[i][j] >> 14);
      }
      translation[i] = narrow32(-sum);
    }
    e.set_basis(0x483091, basis);
    e.set_vector(0x4830a3, position);
    e.set_basis(0x483018, inverse);
    e.set_vector(0x48302a, translation);
  }
  void world(uint32_t selector) {
    background(1024);
    e.put<uint32_t>(0x4830cd, selector);
    auto &c{add(command_kind::world)};
    c.selector = selector;
    c.world_target = e.vector<int32_t>(0x484d90);
    for(uint32_t j{0}; j < c.world_record.size(); ++j) {
      c.world_record[j] = e.get<uint8_t>(0x482ff0 + j);
    }
  }
  void tv(bool locked) {
    int32_t flags{0};
    if(locked) {
      target_angles();
      auto const target{e.vector<int32_t>(0x481c20)};
      auto const player{e.vector<int32_t>(0x481d75)};
      vector3i delta;
      for(size_t j{0}; j < 3; ++j) {
        delta[j] = narrow32(int64_t{target[j]} - player[j]);
      }
      int32_t const r{approximate_distance(delta)};
      e.put<int16_t>(0x4830f8, r >> 15);
      uint32_t const zoom{static_cast<uint16_t>(h(0x481c1c))};
      if(zoom > 2) {
        throw format_error{"invalid TV zoom"};
      }
      int16_t const depth{h(0x465660 + zoom * 2)};
      flags = e.get<uint16_t>(0x465668 + zoom * 2);
      if(!h(0x481c1e)) {
        flags |= 1;
      }
      for(auto const &a : std::array<std::array<int32_t, 4>, 2>{{{0x481c34, 0x46391e, 0x482dc8, 1}, {0x481c36, 0x463920, 0x483100, -1}}}) {
        int32_t const value{h(static_cast<uint32_t>(a[0]))};
        int32_t const limit{h(static_cast<uint32_t>(a[1]))};
        int32_t v;
        if(value < -limit) {
          flags |= 1;
          v = -16384;
        } else if(value > limit) {
          flags |= 1;
          v = 16384;
        } else {
          v = a[3] * narrow16(qdiv(value, limit));
        }
        e.put<int16_t>(static_cast<uint32_t>(a[2]), v);
      }
      if(!(flags & 1)) {
        int16_t height{narrow16(divide(400 * h(0x482ffa), h(0x482ff8)))};
        height = narrow16(divide(height * h(0x47e29a), h(0x47e29c)));
        projection(-400, narrow16(-height), 400, height, depth);
        vector3s up{e.vector(0x481d63)};
        for(auto &v : up) {
          v = narrow16(-v);
        }
        camera({target[0], r >> 2, target[2]}, {0, -16384, 0}, up, 255);
        e.put<int16_t>(0x483008, 8 - zoom);
        e.set_vector(0x484d90, target);
        world(0x464778);
      }
    } else {
      bool const special{e.get<int8_t>(0x481c55) == 10}; e.put<int16_t>(0x482dc8, qdiv(h(0x481bf8), special ? 682 : 910)); e.put<int16_t>(0x483100, -narrow16(qdiv(h(0x481bfa), special ? 1365 : 910)));
      if(!g(0x481c38)) { flags = 385; } else {
        int16_t height{narrow16(divide(100 * h(0x482ffa), h(0x482ff8)))}; height = narrow16(divide(height * h(0x47e29a), h(0x47e29c)));
        projection(-100, narrow16(-height), 100, height, 3200); e.put<int16_t>(0x483008, 7); flags = u(0x481bda) ? 192 : 384;
        camera(e.vector<int32_t>(0x481d75), e.vector(0x481be2), {0, -16384, 0}, 6); e.set_vector(0x484d90, e.vector<int32_t>(0x481c42)); world(0x464760);
      }
    }
    background(flags);
  }
};
} // anonymous namespace

std::vector<command> hdd(std::span<uint8_t const> data, state &e, sine_table const &sines, angle_table const &atans, uint32_t font, rectangle clip, std::function<std::string(uint32_t)> target_name) {
  display d{data, e, sines, atans, font, clip}; auto const g{[&](uint32_t p){ return e.get(p); }}; auto const h{[&](uint32_t p){ return e.get<int16_t>(p); }}; auto const u{[&](uint32_t p){ return e.get<uint32_t>(p); }};
  int32_t scale{std::clamp(g(0x483108), 3, 8)}; e.put(0x483108, scale); int32_t const mode{g(0x481d2c)}, nav{g(0x481d28)}, bits{e.get<uint16_t>(0x481b80)}; int32_t mask{4}, background{7}; bool forward{true};
  if(e.get<uint16_t>(0x4820e0) & 16384) { d.background(1); return d.out; }
  if(mode == 0) { scale = std::max(4, scale); e.put(0x483108, scale); mask |= nav == 1 ? 3 : 2; } else if(mode == 1 || mode == 2 || mode == 4 || mode == 5) {
    if(mode != 1) { forward = false; } mask |= 8;
    if(bits & 0x24) { forward = true; mask |= 32; } else if(mode == 1) { e.put<int16_t>(0x482dc8, qdiv(h(0x481c2c), 1365)); e.put<int16_t>(0x483100, qdiv(h(0x481c2e), -2503)); background |= 128; }
  } else if(mode == 3) {
    if(bits & 16) { d.tv(true); return d.out; }
    if(e.get<int8_t>(0x481c55) == 3 || e.get<int8_t>(0x481c55) == 10) { d.tv(false); return d.out; } mask |= 1;
  }
  if(mode == 0) {
    scale = std::max(4, scale);
    e.put(0x483108, scale);
    mask |= nav == 1 ? 3 : 2;
  } else if(mode == 1 || mode == 2 || mode == 4 || mode == 5) {
    if(mode != 1) {
      forward = false;
    }
    mask |= 8;
    if(bits & 0x24) {
      forward = true;
      mask |= 32;
    } else if(mode == 1) {
      e.put<int16_t>(0x482dc8, qdiv(h(0x481c2c), 1365));
      e.put<int16_t>(0x483100, qdiv(h(0x481c2e), -2503));
      background |= 128;
    }
  } else if(mode == 3) {
    if(bits & 16) {
      d.tv(true);
      return d.out;
    }
    if(e.get<int8_t>(0x481c55) == 3 || e.get<int8_t>(0x481c55) == 10) {
      d.tv(false);
      return d.out;
    }
    mask |= 1;
  }
  int32_t const a{g(0x481ddd) & 0xffc0};
  int32_t const c{sine(a + 4096, sines)};
  int32_t const s{-sine(a, sines)};
  int32_t const span{narrow16(62 << scale)};
  std::array<int16_t, 4> const m{narrow16(-divide(s * 132, span)), narrow16(-divide(c * 128, span)), narrow16(divide(c * 132, span)), narrow16(-divide(s * 128, span))};
  int32_t x{g(0x481d75)}, z{g(0x481d7d)}; if(forward) { x = narrow32(int64_t{x} + (int64_t{span << 7} * c >> 14)); z = narrow32(int64_t{z} + (int64_t{span << 7} * s >> 14)); }
  auto const point_at{[&](uint32_t p){ int16_t const dx{narrow16(narrow32(int64_t{g(p)} - x) >> 9)}, dz{narrow16(narrow32(int64_t{g(p + 8)} - z) >> 9)}; return point{narrow16(qmul(m[0], dx) + qmul(m[2], dz)), narrow16(qmul(m[1], dx) + qmul(m[3], dz))}; }};
  d.background(background); d.ink(e.get<uint8_t>(0x46304c)); d.symbol(0, 0, forward ? 33 : 0);
  if(mask & 1) {
    uint32_t const waypoints{u(0x481e53)};
    int32_t const count{h(0x481e51)};
    if(count < 1 || count > 32) {
      throw format_error{"invalid HDD route"};
    }
    std::vector<point> points;
    for(int32_t j{0}; j < count; ++j) {
      points.push_back(point_at(waypoints + static_cast<uint32_t>(j * 18)));
    }
    d.ink(e.get<uint8_t>(0x463050));
    d.add(command_kind::polyline).points = points;
    d.ink(e.get<uint8_t>(0x46304c));
    for(size_t j{0}; j < points.size(); ++j) {
      int32_t const kind{h(waypoints + static_cast<uint32_t>(j * 18 + 14))};
      if(kind != 1 && kind != 2) {
        auto &p{points[j]};
        d.symbol(j + 16, p[0], p[1]);
        if(kind >= 3 && kind <= 8) {
          p[1] = narrow16(p[1] - 2);
          d.symbol(15, p[0], p[1]);
        } else {
          d.symbol(14, p[0], p[1]);
        }
      }
    }
    auto const p{points.at(static_cast<size_t>(h(0x481e4f)))};
    d.symbol(12, p[0], p[1]);
    d.line(0, 33, p[0], p[1]);
  }
  if(mask & 2) {
    for(uint32_t j{0}; j < 6; ++j) {
      uint32_t const airport{u(0x463708 + j * 4)};
      if(!airport) {
        continue;
      }
      auto const p{point_at(airport + 10)};
      int16_t const a{narrow16(-g(0x481ddd) - h(airport + 30))};
      int16_t const dx{narrow16(qmul(sine(a, sines), 7))};
      int16_t const dy{narrow16(divide(narrow16(qmul(sine(a + 4096, sines), 7)) * h(0x47e29c), h(0x47e29a)))};
      d.thick({p[0] - dx, p[1] - dy}, {p[0] + dx, p[1] + dy}, 3);
    }
    if(mode == 0 && (nav == 2 || nav == 3)) {
      auto const airport{u(0x482094)};
      auto const p{point_at(airport)};
      d.symbol(12, p[0], p[1]);
      if(nav == 2) {
        auto const q{point_at(airport + 28)};
        d.line(p[0], p[1], q[0], q[1]);
        d.line(0, 33, q[0], q[1]);
      } else {
        d.line(0, 33, p[0], p[1]);
      }
    }
  }
  if((mask & 4) && !(e.get<uint8_t>(0x4820e0) & 2)) {
    for(int32_t j{0}; j < h(0x481cc0); ++j) {
      auto const p{point_at(u(0x481c70 + static_cast<uint32_t>(j * 8)) + 0x25)};
      d.symbol(13, p[0], p[1]);
    }
  }
  if(mask & 32) {
    uint32_t const target{u(0x481bd6)};
    uint32_t const p{0x482dd0 + static_cast<uint32_t>(g(0x46565c) * 18)};
    e.set_vector(p + 2, e.vector<int32_t>(target + 0x25));
    if(e.get<uint16_t>(p + 16) & 2) {
      d.text(-56, 52, "C");
    }
    if(!(e.get<uint16_t>(0x481d30) & 4096)) {
      auto const name{e.get<uint8_t>(target + 0x89) & 1 ? label(e, u(target + 0xfb) + 8) : target_name ? target_name(target) : std::string{}};
      d.text(-static_cast<int>(name.size()) * 4, 52, name);
      d.text(-61, -62, std::format("{}00", divide(g(target + 0x29), 3200)));
      d.text(-61, -52, std::format("{}0", divide(g(target + 0x91) * 9, 50)));
      int16_t const v{narrow16(divide(g(0x481be8), 3200))};
      d.text(-61, -42, std::format("{}.{}", v / 10, v % 10));
      d.text(-61, -32, std::format("{}0", divide(g(0x481bec) * -9, 50)));
    }
  }
  if(mask & 8) {
    if(narrow32(int64_t{g(0x4830fc)} - g(0x462b70)) < 1) {
      d.cache();
    }
    for(int32_t j{0}; j < g(0x465658); ++j) {
      uint32_t const p{0x482dd0 + static_cast<uint32_t>(j * 18)};
      d.contact(h(p + 16), point_at(p + 2), h(p + 14));
    }
    if(!(mask & 32) && h(0x481b82) > 0 && (bits & 0x50)) {
      auto const p{point_at(0x482dd2 + static_cast<uint32_t>(h(0x481b84) * 18))};
      d.symbol(12, p[0], p[1]);
    }
  }
  return d.out;
}

} // namespace flanker::instruments
