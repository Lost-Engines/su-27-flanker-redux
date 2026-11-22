#include "gauges.h"
#include <algorithm>
#include <cstdlib>
#include <format>

namespace flanker::instruments {
namespace {
rectangle constexpr unbounded{-32768, -32768, 32767, 32767};
uint8_t colour(state const &e, uint8_t index) {
  return static_cast<uint8_t>(index + e.get<uint8_t>(0x47e35c));
}
command line(point a, point b, uint8_t colour, int32_t style = -1) {
  command c;
  c.kind = command_kind::line;
  c.colour = colour;
  c.clip = unbounded;
  c.points = {a, b};
  c.style = style;
  return c;
}
}

std::vector<command> needle(needle_geometry const &g, int32_t const angle, state const &e, sine_table const &sines) {
  int32_t const c{sine(angle + 4096, sines)};
  int32_t const s{divide(sine(angle, sines) * e.get<int16_t>(0x47e29c), e.get<int16_t>(0x47e29a))};
  uint8_t const ink{colour(e, e.get<uint8_t>(0x462db0 + g.colour_slot * 2U))};
  point const a{g.centre[0] + (g.inner * c >> 14), g.centre[1] + (g.inner * s >> 14)};
  point const b{g.centre[0] + (g.outer * c >> 14), g.centre[1] + (g.outer * s >> 14)};
  std::vector<command> result{line(a, b, ink)};
  if(g.width > 1) {
    point const step{std::abs(b[1] - a[1]) < std::abs(b[0] - a[0]) ? point{0, 1} : point{1, 0}};
    result.push_back(line({a[0] + step[0], a[1] + step[1]}, {b[0] + step[0], b[1] + step[1]}, ink));
    if(g.width > 2) {
      result.push_back(line({a[0] - step[0], a[1] - step[1]}, {b[0] - step[0], b[1] - step[1]}, ink));
    }
  }
  return result;
}

std::vector<command> dial(dial_definition const &d, state const &e, sine_table const &sines) {
  int32_t value{d.shift ? e.get(d.source) >> (d.shift & 31) : e.get<int16_t>(d.source)};
  int32_t angle;
  if(d.period) {
    angle = narrow16(divide(shift_left(value % d.period, 14), d.period) - 4096);
  } else {
    value = narrow16(value);
    if(d.count < 1) {
      throw format_error{"empty instrument calibration curve"};
    }
    auto const at{[&](int32_t n, int32_t offset){return e.get<int16_t>(d.curve + static_cast<uint32_t>(n * 4 + offset));}};
    if(value <= at(0, 0)) {
      angle = at(0, 2);
    } else if(value >= at(d.count - 1, 0)) {
      angle = at(d.count - 1, 2);
    } else {
      int32_t end{1};
      while(at(end, 0) < value) {
        ++end;
      }
      int32_t const x0{at(end - 1, 0)};
      int32_t const y0{at(end - 1, 2)};
      int32_t const x1{at(end, 0)};
      int32_t const y1{at(end, 2)};
      angle = narrow16(y0 + divide(narrow32(int64_t{y1 - y0} * narrow16(value - x0)), x1 - x0));
    }
  }
  return needle(d.needle, angle, e, sines);
}

std::vector<command> compass(std::span<uint8_t const> const data, state const &e, sine_table const &sines, angle_table const &atans) {
  binary_view const raw{data};
  std::array<int16_t, 64> h;
  for(size_t i{0}; i < h.size(); ++i) {
    h[i] = raw.read<int16_t>(i * 2);
  }
  std::vector<command> out;
  uint8_t ink{colour(e, e.get<uint8_t>(0x462db0))};
  auto const bitmap{[&](uint32_t offset, int32_t x, int32_t y){
    command c;
    c.kind = command_kind::bitmap;
    c.asset = "hkurs.dat";
    c.offset = offset;
    c.points = {{x, y}};
    c.colour = ink;
    c.clip = unbounded;
    out.push_back(std::move(c));
  }};
  point const aspect{e.get<int16_t>(0x47e29a), e.get<int16_t>(0x47e29c)};
  auto const vector{[&](uint32_t offset, int32_t angle){
    int16_t const count{raw.read<int16_t>(offset)};
    int16_t const width{raw.read<int16_t>(offset + 2)};
    std::vector<point> points;
    for(int32_t i{0}; i < count; ++i) {
      points.push_back({raw.read<int16_t>(offset + 4 + static_cast<uint32_t>(i * 4)), raw.read<int16_t>(offset + 6 + static_cast<uint32_t>(i * 4))});
    }
    points = rotate_vectors(std::move(points), angle, sines, aspect);
    for(size_t i{0}; i + 1 < points.size(); i += 2) {
      out.push_back(line(points[i], points[i + 1], ink, width));
    }
  }};
  int32_t const index{divide(narrow32(int64_t{e.get(0x481ddd)} + 56), 113)};
  int32_t const frame{index / 2 % 6};
  int32_t heading{index * 113};
  bitmap(static_cast<uint16_t>(h.at(static_cast<size_t>(frame + 10))) - 4U, 0, 0);
  int32_t label{divide(heading + 682, 1365) % 12};
  int32_t angle{heading - 4096};
  for(int32_t j{0}; j < 4; ++j) {
    int32_t const x{h[2] * sine(angle + 4096, sines) >> 14};
    int32_t const y{h[2] * divide(sine(angle, sines) * aspect[1], aspect[0]) >> 14};
    bitmap(static_cast<uint16_t>(h.at(static_cast<size_t>(label + j * 12 + 16))) - 4U, x, y);
    label = (label + 3) % 12;
    angle += 4096;
  }
  heading -= 4096;
  vector(static_cast<uint16_t>(h[8]) - 4U, e.get<int16_t>(0x482090) + heading);
  ink = colour(e, e.get<uint8_t>(0x462db2));
  vector(static_cast<uint16_t>(h[7]) - 4U, heading - e.get<int16_t>(0x4820a5));
  ink = colour(e, e.get<uint8_t>(0x462db0));
  vector3s direction;
  vector3s local;
  for(uint32_t i{0}; i < 3; ++i) {
    direction[i] = e.get<int16_t>(0x481f4e + i * 2);
  }
  for(uint32_t i{0}; i < 3; ++i) {
    int64_t sum{0};
    for(uint32_t j{0}; j < 3; ++j) {
      sum += e.get<int16_t>(0x481d63 + (i * 3 + j) * 2) * direction[j];
    }
    local[i] = narrow16(narrow32(sum) >> 14);
  }
  vector(static_cast<uint16_t>(h[9]) - 4U, local[0] > 20 ? angle_atan2(local[2], local[0], atans) : 0);
  int32_t x{-1};
  int32_t y{1};
  if(e.get(0x481d2c) == 0 && e.get<int8_t>(0x48209c) == 2) {
    x = divide(std::clamp(int{e.get<int16_t>(0x4820b7)}, -273, 273) * h[3], 273);
    y = divide(std::clamp(int{e.get<int16_t>(0x4820b9)}, -273, 273) * h[4], 273);
  }
  int32_t const vertical{raw.read<uint8_t>(static_cast<uint16_t>(h[5]) - 4U + static_cast<uint32_t>(std::abs(x)))};
  int32_t const horizontal{raw.read<uint8_t>(static_cast<uint16_t>(h[6]) - 4U + static_cast<uint32_t>(std::abs(y)))};
  out.push_back(line({x, -vertical}, {x, vertical}, ink));
  out.push_back(line({-horizontal, y}, {horizontal, y}, ink));
  command text;
  text.kind = command_kind::text;
  text.clip = unbounded;
  text.colour = ink;
  text.font = e.get<uint32_t>(0x47e354);
  text.points = {{h[0], h[1]}};
  text.text = std::format("{:3}", std::min(999, divide(e.get(0x4820af), 1000) >> 5));
  out.push_back(std::move(text));
  return out;
}


std::vector<command> attitude(state &e, sine_table const &sines, bool const image_visible, bool const smooth_slip) {
  std::vector<command> out;
  auto const g{[&](uint32_t a){return e.get(a);}};
  auto const h{[&](uint32_t a){return e.get<int16_t>(a);}};
  auto const fg{[&](uint32_t a){return colour(e, e.get<uint8_t>(a));}};
  uint8_t const primary{fg(0x462db0)};
  uint8_t const secondary{fg(0x462db2)};
  if(image_visible) {
    command c;
    c.kind = command_kind::image;
    c.asset = "htan.img";
    c.clip = {-14, -28, 14, 28};
    c.points = {{0, divide(g(0x481f06) * 180, 4096)}};
    out.push_back(std::move(c));
  }
  int32_t const xguide{g(0x481d28) ? divide(std::clamp(-int{h(0x4820b3)}, -227, 227) * 14, 227) : 0};
  int32_t const bankguide{g(0x481d28) ? std::clamp((h(0x481b62) - g(0x481f02)) * 2, -1365, 1365) : 0};
  int32_t const yguide{g(0x481d28) ? std::clamp(-divide(h(0x48209f) * 180, 4096) >> 2, -28, 28) : 28};
  int32_t height_guide{0};
  if((e.get<uint16_t>(0x481d34) & 256) || !g(0x481d2c)) {
    int32_t const reference{e.get<uint16_t>(0x481d34) & 256 ? g(0x481b78) : g(0x4820a7)};
    height_guide = divide(std::clamp(g(0x481d79) - reference, -6400, 6400) * 16, 6400);
  }
  out.push_back(line({-14, yguide}, {14, yguide}, secondary));
  std::vector<point> points;
  for(uint32_t j{0}; j < 10; ++j) {
    points.push_back({h(0x4637a0 + j * 4), h(0x4637a2 + j * 4)});
  }
  point const aspect{h(0x47e29a), h(0x47e29c)};
  points = rotate_vectors(std::move(points), g(0x481f02), sines, aspect);
  command marker;
  marker.kind = command_kind::bitmap;
  marker.offset = 0x463788;
  marker.points = {{0, 0}};
  marker.colour = primary;
  marker.clip = unbounded;
  out.push_back(marker);
  for(uint32_t j{0}; j < 8; ++j) {
    out.push_back(line(points.at(static_cast<size_t>(h(0x4637c8 + j * 4))), points.at(static_cast<size_t>(h(0x4637ca + j * 4))), primary));
  }
  auto const guide{rotate_vectors({{h(0x46379c), h(0x46379e)}}, bankguide, sines, aspect).at(0)};
  out.push_back(line({0, 28}, {guide[0], guide[1] + 28}, secondary));
  out.push_back(line({xguide, -39}, {xguide, -32}, secondary));
  out.push_back(line({-37, height_guide}, {-32, height_guide}, secondary));
  int32_t const slip{std::clamp(g(0x48208a), -546, 546)};
  int32_t const step{narrow32(int64_t{slip} - g(0x463808)) >> 4};
  /// The original tests an uninitialised stack word here. Select its smoothing
  /// branch explicitly; retain the snap variant for original-code comparisons.
  e.put(0x463808, !smooth_slip || step == -1 ? slip : g(0x463808) + step);
  int32_t const x{divide(g(0x463808) * -25, 546)};
  marker.offset = 0x463770;
  marker.colour = colour(e, 0);
  marker.points = {{x, e.get<uint8_t>(0x4637e8 + static_cast<uint32_t>(std::abs(x)))}};
  out.push_back(marker);
  return out;
}

std::vector<command> turn_slip(state &e, sine_table const &sines) {
  int32_t const slip{std::clamp(e.get(0x48208a), -546, 546)};
  int32_t const old{e.get(0x463f60)};
  e.put(0x463f60, old + (narrow32(int64_t{slip} - old) >> 4));
  int32_t const x{divide(e.get(0x463f60) * -14, 546)};
  command marker;
  marker.kind = command_kind::bitmap;
  marker.offset = 0x463f00;
  marker.colour = colour(e, 0);
  marker.clip = unbounded;
  marker.points = {{x, e.get<uint8_t>(0x463f50 + static_cast<uint32_t>(std::abs(x)))}};
  int64_t rate{0};
  for(uint32_t j{0}; j < 3; ++j) {
    rate += e.get<int16_t>(0x481e43 + j * 2) * e.get<int16_t>(0x48202c + j * 2);
  }
  e.put<int16_t>(0x463f48, narrow32(rate) >> 14);
  std::vector<command> out{marker};
  for(auto const &definition : std::array<dial_definition, 2>{{{{{0, 26}, 40, 0, 2, 1}, 0x463f48, 0x463f40, 2}, {{{0, 0}, 24, 2, 1, 0}, 0x481de7, 0x463f10, 11}}}) {
    auto const list{dial(definition, e, sines)};
    out.insert(out.end(), list.begin(), list.end());
  }
  return out;
}

std::vector<command> indicators(uint32_t const source, uint16_t const mask, uint32_t const table, state const &e) {
  std::vector<command> out;
  uint16_t bits{static_cast<uint16_t>(e.get<uint16_t>(source) & mask)};
  uint32_t index{0};
  while(bits) {
    uint32_t const p{table + index * 10};
    auto const old{e.get<uint8_t>(p)};
    auto const next{e.get<uint8_t>(p + 1)};
    if((bits & 1) && old != next) {
      command c;
      c.kind = command_kind::polygon;
      c.clip = unbounded;
      c.colour = colour(e, next);
      c.background = colour(e, old);
      c.mode = 3;
      int32_t const x0{e.get<int16_t>(p + 2)};
      int32_t const y0{e.get<int16_t>(p + 4)};
      int32_t const x1{e.get<int16_t>(p + 6)};
      int32_t const y1{e.get<int16_t>(p + 8)};
      c.points = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
      out.push_back(std::move(c));
    }
    bits >>= 1;
    ++index;
  }
  return out;
}

} // namespace flanker::instruments
