#include "navigation.h"
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <limits>
#include "flight/detail/approach.h"

namespace flanker::flight::detail {
namespace {

template<typename type = int16_t>
std::array<type, 3> vector(environment const &e, uint32_t p) {
  return {e.get<type>(p), e.get<type>(p + sizeof(type)), e.get<type>(p + sizeof(type) * 2)};
}

template<typename type>
void set_vector(environment &e, uint32_t p, std::array<type, 3> const &v) {
  for(uint32_t i{0}; i < 3; ++i) {
    e.put<type>(p + static_cast<uint32_t>(sizeof(type)) * i, v[i]);
  }
}

vector3i subtract(vector3i const &a, vector3i const &b) {
  return {narrow32(int64_t{a[0]} - b[0]), narrow32(int64_t{a[1]} - b[1]), narrow32(int64_t{a[2]} - b[2])};
}

std::pair<vector3s, unsigned> shorten(vector3i const &v, bool scale_up) {
  uint64_t maximum{0};
  for(auto value : v) {
    maximum = std::max(maximum, static_cast<uint64_t>(std::abs(int64_t{value})));
  }
  int shift{maximum ? static_cast<int>(std::bit_width(maximum)) - 14 : 0};
  if(!scale_up) {
    shift = std::max(0, shift);
  }
  vector3s out;
  for(size_t i{0}; i < 3; ++i) {
    out[i] = narrow16(shift >= 0 ? v[i] >> shift : shift_left(v[i], static_cast<unsigned>(-shift)));
  }
  return {out, static_cast<unsigned>(std::max(0, shift))};
}

std::pair<vector3s, int32_t> unit_vector(vector3i const &v) {
  auto const [shortened, shift]{shorten(v, false)};
  auto const [unit, length]{normalise14(shortened)};
  return {unit, shift_left(narrow16(length), shift)};
}

uint32_t nearest_airport(environment const &e, vector3i const &position) {
  int32_t best{std::numeric_limits<int32_t>::max()};
  uint32_t result{e.get<uint32_t>(0x463708)};
  for(uint32_t i{0}; i < 6; ++i) {
    uint32_t const airport{e.get<uint32_t>(0x463708 + i * 4)};
    int32_t const distance{approximate_distance(subtract(vector<int32_t>(e, airport + 10), position))};
    if(distance < best) {
      if(distance < 48000) {
        return airport;
      }
      best = distance;
      result = airport;
    }
  }
  return result;
}

uint32_t waypoint(environment const &e, int32_t index) {
  if(index < 0 || index >= e.get<int16_t>(0x481e51)) {
    throw format_error{"navigation waypoint outside mission route"};
  }
  return e.get<uint32_t>(0x481e53) + static_cast<uint32_t>(index) * 18;
}

uint32_t waypoint(environment const &e) {
  return waypoint(e, e.get<int16_t>(0x481e4f));
}

void update_course(state_record c, environment &e) {
  if(c.get<int8_t>(0x4b) == 1 && e.get<int16_t>(0x481e4f) != 0) {
    uint32_t const p{waypoint(e)};
    auto const v{shorten(subtract(vector<int32_t>(e, p), vector<int32_t>(e, p - 18)), true).first};
    c.put<uint16_t>(0, angle_atan2(v[2], v[0], e.motion.atan) & 16383);
  } else {
    c.put<uint16_t>(0, e.get<uint16_t>(c.get<uint32_t>(4) + 0x14));
  }
}

int32_t turn_limit(environment const &e) {
  int32_t const pressure{e.get(0x482060)};
  return pressure >= 1000 ? 2730 : divide(mul(pressure - 1000, 2730), 1000) + 2730;
}

int32_t bounded(int32_t value, int32_t low, int32_t high) {
  return std::max(low, std::min(value, high));
}

void smooth_pitch(state_record c, environment const &e) {
  c.put<int16_t>(0xf, c.get<int16_t>(0xf) + ((e.get<int16_t>(0x481b60) - c.get<int16_t>(0xf) - e.get(0x481f06)) >> 1));
}

int32_t arrival_range(int32_t speed) {
  return narrow32(int64_t{divide(speed, 35)} * speed * 32) >> 1;
}

void route(state_record c, environment &e) {
  bool const skip{(e.get<uint16_t>(0x462a30) & 32) != 0};
  e.put(0x481d30, e.get(0x481d30) | 0x8002);
  e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) & ~32);
  if(skip) {
    int32_t const count{e.get<int16_t>(0x481e51)};
    bool found{false};
    for(int32_t i{0}; i < count; ++i) {
      int32_t index{e.get<int16_t>(0x481e4f) + 1};
      if(index >= count) {
        index = 0;
      }
      e.put<int16_t>(0x481e4f, index);
      auto const command{e.get<int16_t>(waypoint(e) + 14)};
      if(command != 1 && command != 2) {
        found = true;
        break;
      }
    }
    if(!found) {
      throw format_error{"route contains no ordinary waypoint; original skip loop would hang"};
    }
    update_course(c, e);
  }
  uint32_t const p{waypoint(e)};
  waypoint_geometry(c, e, vector<int32_t>(e, p));
  int32_t const speed{e.get<int16_t>(p + 12)};
  c.put<int16_t>(0x11, speed);
  if(c.get(0x1f) < arrival_range(speed)) {
    int32_t const index{e.get<int16_t>(0x481e4f) + 1}; e.put<int16_t>(0x481e4f, index);
    if(index == e.get<int16_t>(0x481e51)) { e.put<int16_t>(0x481e4f, 0); } else if(e.get<int16_t>(waypoint(e) + 14) == 2) { next_navigation_mode(c, e); return; }
    update_course(c, e);
  }
  int32_t const height{e.get(waypoint(e) + 4)};
  c.put(0x17, height);
  c.put<int16_t>(0x13, height >> 5);
  heading_guidance(c, e);
  altitude_guidance(c, e);
  smooth_pitch(c, e);
  c.put<int16_t>(0xd, -c.get<int16_t>(0x23));
  e.put<uint8_t>(0x481b58, e.get<uint8_t>(0x481b58) | 4);
}

void return_to_airport(state_record c, environment &e) {
  bool const skip{(e.get<uint16_t>(0x462a30) & 32) != 0};
  e.put(0x481d30, e.get(0x481d30) | 0x8002);
  e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) & ~32);
  if(skip) {
    int32_t index{c.get<int16_t>(2) + 1};
    if(index > 5) {
      index = 0;
    }
    c.put<int16_t>(2, index);
    c.put<uint32_t>(4, build_approach(e, e.get<uint32_t>(0x463708 + static_cast<uint32_t>(index) * 4)));
    update_course(c, e);
  }
  uint32_t const p{c.get<uint32_t>(4)};
  waypoint_geometry(c, e, vector<int32_t>(e, p + 0x1c));
  int32_t const distance{c.get(0x1f)};
  int32_t const speed{distance < 1280000 ? 278 : distance < 3200000 ? 333 : 389};
  int32_t const height{narrow32(int64_t{e.get(p + 0x20)} + (distance < 1280000 ? 32000 : distance < 3200000 ? 64000 : 128000))};
  c.put<int16_t>(0x11, speed);
  c.put(0x17, height);
  c.put<int16_t>(0x13, height >> 5);
  altitude_guidance(c, e);
  heading_guidance(c, e);
  smooth_pitch(c, e);
  c.put<int16_t>(0xd, -c.get<int16_t>(0x23));
  if(distance < arrival_range(speed)) {
    next_navigation_mode(c, e);
  }
}

void landing(state_record c, environment &e) {
  uint32_t const p{c.get<uint32_t>(4)}; auto const position{vector<int32_t>(e, 0x481d75)};
  auto const delta{subtract(position, vector<int32_t>(e, p + 0x2c))}; auto v{unit_vector(delta).first};
  int32_t const distance{approximate_distance({delta[0], 0, delta[2]})}; c.put(0x1f, distance);
  int32_t const alignment{dot14(v, vector(e, p + 0x38))}, phase{c.get<int8_t>(0xc)};
  auto const flat_direction{[](vector3i const &a, vector3i const &b){ auto d{subtract(a, b)}; d[1] = 0; return unit_vector(d); }};
  if(phase == 1) {
    e.put(0x481d30, e.get(0x481d30) | 2);
    c.put<uint16_t>(0x15, angle_atan2(v[2], -v[0], e.motion.atan) & 16383);
    if(distance < e.get(p + 0x4e)) {
      v = flat_direction(vector<int32_t>(e, p + 0x2c), position).first;
      c.put<uint16_t>(0x15, angle_atan2(-v[2], v[0], e.motion.atan) & 16383);
      if(e.get<int16_t>(p + 0x52) < alignment && e.get(0x482050) > 10) {
        c.put<uint8_t>(0xc, 2);
        e.put<uint8_t>(0x481b58, e.get<uint8_t>(0x481b58) | 12);
        int32_t const weight{e.get(0x48207c)};
        c.put<uint32_t>(8, weight < 11468 ? 0x462b68 : weight <= 13597 ? 0x462b60 : 0x462b58);
      }
    }
    int32_t error{(c.get<uint16_t>(0x15) - e.get(0x481ddd)) & 16383};
    if(error > 8192) {
      error -= 16384;
    }
    c.put<int16_t>(0x23, error);
    c.put<int16_t>(0xf, 0);
    c.put<int16_t>(0xd, -error);
    c.put<int16_t>(0x11, e.get(0x481de1));
    e.put<int16_t>(0x481b60, e.get(0x481f06));
    e.put<int16_t>(0x481b62, e.get(0x481f02));
    return;
  }
  if(phase == 2) {
    e.put(0x481d30, e.get(0x481d30) | 32768);
    auto const axis{vector(e, p + 0x62)};
    v = flat_direction(vector<int32_t>(e, p + 0x3e), position).first;
    auto const side{cross14(axis, v)};
    c.put<uint16_t>(0x15, angle_atan2(-v[2], v[0], e.motion.atan) & 16383);
    int32_t const angle{-angle_atan2(side[1], dot14(v, axis), e.motion.atan)};
    c.put<int16_t>(0x27, angle);
    c.put<int16_t>(0x23, angle);
    v = unit_vector(delta).first;
    vector3s reverse;
    for(size_t i{0}; i < 3; ++i) {
      reverse[i] = narrow16(-axis[i]);
    }
    int32_t const along{dot14(reverse, v)};
    c.put<int16_t>(0x29, angle_atan2(v[1], along, e.motion.atan) - e.get<int16_t>(p + 0x54));
    auto const [direction, length]{flat_direction(position, vector<int32_t>(e, p + 0x56))};
    v = direction;
    c.put(0x43, int64_t{length} * dot14(vector(e, p + 0x68), v) >> 14);
    int32_t const height{narrow32(int64_t{e.get(p + 0x5a)} + (int64_t{distance} * e.get<int16_t>(p + 0x3a) >> 14))};
    c.put(0x17, height);
    c.put<int16_t>(0x13, height >> 5);
    int32_t const h{c.get<int16_t>(0x13) - (e.get(p + 0x5a) >> 5)};
    uint32_t const table{c.get<uint32_t>(8)};
    c.put<int16_t>(0x11, e.get<int16_t>(table + (h > 350 ? 0U : h > 200 ? 2U : h > 50 ? 4U : 6U)));
    if(along < e.get<int16_t>(p + 0x52) || distance > e.get(p + 0x4e)) {
      c.put<uint8_t>(0xc, 1);
      e.put<int16_t>(0x481b6a, 0);
      e.put<uint16_t>(0x481b58, e.get<uint16_t>(0x481b58) & ~12);
    }
    localiser_guidance(c, e);
    altitude_guidance(c, e);
    smooth_pitch(c, e);
    c.put<int16_t>(0xd, c.get<int16_t>(0x23));
    if(dot14(v, axis) > 0) {
      c.put(0x43, -int64_t{c.get(0x43)});
      c.put(0x17, e.get(p + 0x5a));
      c.put<int16_t>(0x13, e.get(p + 0x5a) >> 5);
      e.put<int16_t>(0x481b62, 0);
      c.put<uint8_t>(0xc, 3);
      c.put(0x47, 240);
      c.put<int16_t>(0x11, e.get<int16_t>(table + 6));
    }
  } else if(phase == 3) {
    c.put(0x47, int64_t{c.get(0x47)} - 1);
    e.put(0x481d30, e.get(0x481d30) | 2);
    int16_t const heading{narrow16(16384 - e.get<int16_t>(p + 0x14))};
    c.put<int16_t>(0x15, heading);
    int32_t error{(heading - e.get(0x481ddd)) & 16383};
    if(error > 8192) {
      error -= 16384;
    }
    c.put<int16_t>(0x23, error);
    altitude_guidance(c, e);
    heading_guidance(c, e);
    smooth_pitch(c, e);
    c.put<int16_t>(0xd, -c.get<int16_t>(0x23));
    if(e.get(0x481f28) == 0 || c.get(0x47) == 0) {
      e.put<uint16_t>(0x481b58, e.get<uint16_t>(0x481b58) & ~12);
      c.put<uint8_t>(0xc, 1);
    }
  }
}

} // anonymous namespace

uint32_t build_approach(environment &e, uint32_t airport) {
  return prepare_approach(e, airport, e.motion.sine);
}

void initialise_navigation(state_record c, environment &e) {
  c.put<uint8_t>(0xc, 1);
  c.put<uint8_t>(0x4b, 0);
  uint32_t const airport{nearest_airport(e, vector<int32_t>(e, waypoint(e, e.get<int16_t>(0x481e51) - 1)))};
  for(uint32_t i{0}; i < 6; ++i) {
    if(e.get<uint32_t>(0x463708 + i * 4) == airport) {
      c.put<int16_t>(2, i);
      break;
    }
  }
  c.put<uint32_t>(4, build_approach(e, airport));
  e.put<uint32_t>(0x481f38, e.get<uint16_t>(0x481e57) & 1 ? nearest_airport(e, vector<int32_t>(e, 0x481d75)) : 0);
}

void next_navigation_mode(state_record c, environment &e) {
  e.put<uint16_t>(0x481b58, 0x2f);
  e.put<int16_t>(0x481b6a, 0);
  e.put<int16_t>(0x481b62, 0);
  e.put<int16_t>(0x481b60, 0);
  c.put<int16_t>(0x25, 0);
  c.put<int16_t>(0xf, 0);
  c.put(0x17, e.get(0x481d79));
  c.put(0x1b, 0);
  e.put<uint8_t>(0x48209c, 1);
  int32_t mode{e.get(0x481d28)};
  if(mode == 0) {
    e.put(0x481d28, 1);
    c.put<uint8_t>(0x4b, 1);
    if(e.get<int16_t>(0x481e51) <= e.get<int16_t>(0x481e4f)) {
      e.put<int16_t>(0x481e4f, 0);
    }
    while(e.get<int16_t>(0x481e4f) < e.get<int16_t>(0x481e51)) {
      auto const command{e.get<int16_t>(waypoint(e) + 14)};
      if(command != 1 && command != 2) {
        break;
      }
      e.put<int16_t>(0x481e4f, e.get<int16_t>(0x481e4f) + 1);
    }
    if(e.get<int16_t>(0x481e4f) >= e.get<int16_t>(0x481e51)) {
      mode = 1;
    }
  }
  if(mode == 1) {
    e.put(0x481d28, 2);
    c.put<uint8_t>(0x4b, 2);
    e.put<int16_t>(0x481b6c, 0);
  } else if(mode == 2) {
    e.put<uint16_t>(0x481b58, 0x23);
    e.put(0x481d28, 3);
    c.put<uint8_t>(0xc, 1);
    c.put<uint8_t>(0x4b, 3);
    e.put<int16_t>(0x481b6c, 0);
  } else if(mode == 3) {
    e.put<uint16_t>(0x481b58, 0x23);
    e.put(0x481d28, 0);
    c.put<uint8_t>(0x4b, 0);
  }
  if(mode == 1) { e.put(0x481d28, 2); c.put<uint8_t>(0x4b, 2); e.put<int16_t>(0x481b6c, 0); } else if(mode == 2) { e.put<uint16_t>(0x481b58, 0x23); e.put(0x481d28, 3); c.put<uint8_t>(0xc, 1); c.put<uint8_t>(0x4b, 3); e.put<int16_t>(0x481b6c, 0); } else if(mode == 3) { e.put<uint16_t>(0x481b58, 0x23); e.put(0x481d28, 0); c.put<uint8_t>(0x4b, 0); }
  update_course(c, e);
}

void altitude_guidance(state_record c, environment &e) {
  int32_t const height{bounded(narrow32(int64_t{e.get(0x481d79)} - c.get(0x17)) >> 1, -20000, 20000)};
  int32_t const taper{20000 - std::abs(height)};
  int32_t const v{(mul(e.get(0x481f44) >> 10, e.get<int16_t>(0x481f6e)) & -12289) >> 12};
  int32_t const damping{mul(divide(mul(v, taper), 20000), taper)}, error{narrow32(int64_t{height} + divide(damping, 20000))};
  if(std::abs(int64_t{error}) > 511 && !(e.get(0x481d28) == 3 && c.get<int8_t>(0xc) == 2)) { c.put(0x1b, 0); } else { c.put(0x1b, bounded(narrow32(int64_t{c.get(0x1b)} + (height >> 4)), -15000, 15000)); }
  int32_t const cosine{std::max(5603, sine(narrow16(e.get(0x481f02)) + 4096, e.motion.sine))};
  int32_t const low{e.get(0x481de1) <= 399 ? -546 : divide(-218400, e.get(0x481de1))};
  int32_t const target{((16384 - cosine) >> 4) + e.get<int16_t>(0x481e3b) - (c.get(0x1b) >> 3) - error};
  e.put<int16_t>(0x481b60, bounded(target, low, 1365));
}

void heading_guidance(state_record c, environment &e) {
  int32_t error{c.get<uint16_t>(0x23) & 16383};
  if(error > 8192) {
    error -= 16384;
  }
  error = narrow16(error - e.get<int16_t>(0x481e3d));
  c.put<int16_t>(0x23, error);
  int32_t const limit{turn_limit(e)};
  int32_t const bank{bounded(error * -4, -limit, limit)};
  if(std::abs(bank) < 365) {
    int32_t const correction{narrow32((int64_t{divide(e.get<int16_t>(0x481e45) * 9, 6)} + error * 3 + e.get(0x481f40)) * 2) >> 3};
    int16_t const rudder{narrow16(e.get<int16_t>(0x481b6c) + bounded(correction, -2048, 2048))};
    e.put<int16_t>(0x481b6c, bounded(rudder, -1360, 1360));
    e.put<int16_t>(0x481b62, 0);
  } else {
    e.put<int16_t>(0x481b6c, 0);
    e.put<int16_t>(0x481b62, bank);
  }
  if(!(e.get(0x481d34) & 128)) {
    e.put<int16_t>(0x481b6c, 0);
  }
}

void localiser_guidance(state_record c, environment &e) {
  int32_t const lateral{bounded(c.get(0x43) >> 1, -8000, 8000)};
  int32_t const side{dot14(vector(e, 0x481f6c), vector(e, c.get<uint32_t>(4) + 0x68))};
  uint32_t square{0};
  for(auto v : vector(e, 0x482080)) {
    square += static_cast<uint32_t>(v * v);
  }
  int32_t const wind{narrow16(integer_sqrt(square))};
  int32_t const v{(mul(narrow32(int64_t{wind} * 16 + (e.get(0x481f44) >> 10)), side) & -12289) >> 12};
  int32_t const bank{-(lateral + bounded(v, -9600, 9600)) >> 2};
  int32_t const limit{turn_limit(e)};
  e.put<int16_t>(0x481b62, bounded(bank, -limit, limit));
}

void waypoint_geometry(state_record c, environment &e, vector3i const &position) {
  auto const delta{subtract(position, vector<int32_t>(e, 0x481d75))};
  auto const v{normalise14(shorten(delta, true).first).first};
  auto const forward{normalise14({e.get<int16_t>(0x481f4e), 0, e.get<int16_t>(0x481f52)}).first};
  auto const side{cross14(forward, v)};
  c.put<int16_t>(0x23, angle_atan2(side[1], dot14(v, forward), e.motion.atan));
  c.put<uint16_t>(0x15, angle_atan2(-v[2], v[0], e.motion.atan) & 16383);
  c.put(0x1f, approximate_distance({delta[0], 0, delta[2]}));
}

void update_navigation(state_record c, environment &e) {
  e.put(0x481d30, 0);
  switch(c.get<int8_t>(0x4b)) {
  case 0:
    c.put<int16_t>(0xf, 0);
    c.put<int16_t>(0xd, 0);
    break;
  case 1:
    route(c, e);
    break;
  case 2:
    return_to_airport(c, e);
    break;
  case 3:
    landing(c, e);
    break;
  default:
    throw format_error{"unknown navigation mode"};
  }
  if(e.get(0x481f28) == 0) {
    e.put<int16_t>(0x481b60, 0);
    e.put<int16_t>(0x481b62, 0);
    e.put(0x481d30, e.get(0x481d30) & ~32768);
  }
}

} // namespace flanker::flight::detail
