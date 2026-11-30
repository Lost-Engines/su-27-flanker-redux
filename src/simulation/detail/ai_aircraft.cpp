#include "ai_aircraft.h"
#include <algorithm>
#include <cstdlib>
#include "simulation/detail/formation.h"

namespace flanker::simulation::detail {
namespace {
vector3s direction(vector3i value) {
  uint64_t maximum{0};
  for(auto v : value) {
    maximum = std::max(maximum, static_cast<uint64_t>(std::abs(int64_t{v})));
  }
  int const shift{maximum ? static_cast<int>(std::bit_width(maximum)) - 14 : 0};
  vector3s out;
  for(size_t i{0}; i < 3; ++i) {
    out[i] = narrow16(shift >= 0 ? value[i] >> shift : shift_left(value[i], static_cast<unsigned>(-shift)));
  }
  return normalise14(out).first;
}
}

void ai_aircraft::correct_basis() {
  if(e.get<uint32_t>(0x4643f8) > 0x32314d46) {
    e.set_basis(a + 0x13, orthonormalise14(e.basis(a + 0x13)));
    e.set_basis(a + 0x4f, orthonormalise17(e.basis<int32_t>(a + 0x4f)));
  }
}

void ai_aircraft::set_level_up() {
  e.set_vector(a + 0x19, vector3s{0, 16384, 0});
  e.set_vector(a + 0x5b, vector3i{0, 131072, 0});
}
void ai_aircraft::set_forward(vector3s const &v) {
  set_vector(0x13, v);
  e.set_vector(a + 0x4f, vector3i{v[0] * 8, v[1] * 8, v[2] * 8});
}

int32_t ai_aircraft::bank_to_up() {
  auto wanted{vector(0x1c2)};
  auto const forward{vector(0x13)};
  auto const up{vector(0x19)};
  int16_t const amount{narrow16(-narrow16(dot14(wanted, forward)))};
  for(size_t i{0}; i < 3; ++i) {
    wanted[i] = narrow16(wanted[i] + (forward[i] * amount >> 14));
  }
  wanted = normalise14(wanted).first;
  auto const side{cross14(up, wanted)};
  int32_t const angle{std::clamp(angle_atan2(dot14(side, forward), dot14(up, wanted), angles), -4096, 4096)};
  int32_t const limit{e.get(get<uint32_t>(0xfb) + 0x17)};
  put<int16_t>(0x1f8, std::clamp(angle * 4, -limit, limit));
  return angle;
}

int32_t ai_aircraft::level_attitude() {
  auto forward{vector(0x13)};
  if(e.get<uint32_t>(0x4643f8) >= 0x31314d47 && forward[0] == 0 && forward[2] == 0) {
    forward = vector(0x19);
  }
  auto const wanted{normalise14({forward[0], 0, forward[2]}).first};
  set_vector(0x1bc, wanted);
  int16_t const alignment{narrow16(dot14(wanted, vector(0x13)))};
  set_vector(0x1c2, alignment < 14849 ? wanted : vector3s{0, 16384, 0});
  int32_t const bank{bank_to_up()};
  int32_t const angle{angle_atan2(dot14(wanted, vector(0x19)), alignment, angles)};
  put<int16_t>(0x1fc, angle * 4);
  if(get<int16_t>(0x1fc) || narrow16(std::abs(bank)) > 135) {
    return 0;
  }
  set_level_up();
  set_forward(wanted);
  correct_basis();
  put<int16_t>(0x1f8, 0);
  return 1;
}

std::pair<int16_t, vector3s> ai_aircraft::direction_change() const {
  auto delta{vector(0x1bc)};
  auto const forward{vector(0x13)};
  uint32_t square{0};
  for(size_t i{0}; i < 3; ++i) {
    delta[i] = narrow16(narrow16(delta[i] - forward[i]) >> 1);
    square += static_cast<uint32_t>(delta[i] * delta[i]);
  }
  int16_t const length{std::min<int16_t>(16382, narrow16(integer_sqrt(square)))};
  return {narrow16(length * 2), delta};
}

int32_t ai_aircraft::altitude(int32_t target, int32_t limit) {
  switch(get(0x1e8)) {
  case 1:
    if(level_attitude()) {
      put(0x1e8, 2);
    }
    break;
  case 2:
    set_vector(0x1c2, {0, 16384, 0});
    if(std::abs(bank_to_up()) < 136) {
      put(0x1e8, 3);
    }
    break;
  case 3:
    {
    if(get(0x216) & 64) {
      target = std::max(target, get(0x1a4));
    }
    int32_t const error{narrow32(int64_t{target} - get(0x29))};
    auto wanted{normalise14({get<int16_t>(0x13), 0, get<int16_t>(0x17)}).first};
    set_vector(0x1bc, wanted);
    int32_t const deceleration{divide(narrow32(int64_t{get<int16_t>(0x15)} * get<int16_t>(0x97) * 3), 5)};
    put<int16_t>(0x1fc, get<int16_t>(0x97) < 1 ? get(0x1cc) : 30);
    if(divide(deceleration, get<int16_t>(0x1fc)) < std::abs(int64_t{error}) && std::abs(int64_t{error}) > 319) {
      auto const definition{get<uint32_t>(0xfb)};
      if(!limit) {
        limit = e.get(definition + 0x1b);
      }
      wanted[1] = narrow16(std::clamp(std::clamp(error >> 5, -1000, 1000) * 32, e.get(definition + 0x1f), limit));
      wanted = normalise14(wanted).first;
      set_vector(0x1bc, wanted);
      auto const [amount, delta]{direction_change()};
      put<int16_t>(0x1fc, delta[1] > 0 ? amount : -amount);
    } else {
      put(0x1e8, 4);
    }
    break;
  }
  case 4:
    {
    auto const wanted{normalise14({get<int16_t>(0x13), 0, get<int16_t>(0x17)}).first};
    set_vector(0x1bc, wanted);
    auto const [amount, delta]{direction_change()};
    put<int16_t>(0x1fc, delta[1] > 0 ? amount : -amount);
    set_level_up();
    if(narrow16(std::abs(int{get<int16_t>(0x1fc)})) < 5) {
      put<int16_t>(0xf7, 0);
      put<int16_t>(0x1fc, 0);
      set_forward(wanted);
      correct_basis();
      put(0x1e8, 1);
      return 1;
    }
    correct_basis();
    break;
  }
  default:
    break;
  }
  return 0;
}

int32_t ai_aircraft::toward_waypoint(vector3i const &waypoint) {
  vector3i const delta{narrow32(int64_t{waypoint[0]} - get(0x25)), 0, narrow32(int64_t{waypoint[2]} - get(0x2d))};
  auto const wanted{direction(delta)};
  set_vector(0x1bc, wanted);
  put(0x1f4, (800 - get<int16_t>(0xef)) >> 2);
  auto const definition{get<uint32_t>(0xfb)};
  switch(get(0x1e8)) {
  case 1:
    if(level_attitude()) {
      put(0x1e8, 2);
    }
    break;
  case 2:
    {
    auto const forward{vector(0x13)};
    int32_t bank{e.get(definition + 0x13)};
    vector3s const side{narrow16(-forward[2]), 0, forward[0]};
    vector3s up;
    if(e.waypoint_steering_mode() == flight::waypoint_steering::dos) {
      up = {narrow16(-forward[2]), narrow16(bank), forward[0]};
      if(dot14(wanted, side) < 0) {
        up = {forward[2], narrow16(bank), narrow16(-forward[0])};
      }
    } else {
      int32_t const alignment{dot14(forward, wanted)};
      if(alignment > 16380) {
        put(0x1e8, 4);
        return 0;
      }
      if(alignment > 16200) {
        put<int16_t>(0x1fa, angle_atan2(-dot14(wanted, vector(0x1f)), alignment, angles) * 4);
        return 0;
      }
      if(alignment < 16001) {
        bank >>= 1;
      }
      if(bank && approximate_distance(delta) < divide(narrow32(int64_t{narrow32(int64_t{bank} * get(0x91) * get(0x91)) >> 15} * 3), 2)) {
        put(0x1dc, 2);
        put(0x1e8, 4);
        set_vector(0x1c2, {0, 16384, 0});
        return 0;
      }
      up = {narrow16(-forward[2] >> 1), narrow16(bank), narrow16(forward[0] >> 1)};
      if(dot14(wanted, side) < 0) {
        up = {narrow16(forward[2] >> 1), narrow16(bank), narrow16(-forward[0] >> 1)};
      }
    }
    set_vector(0x1c2, normalise14(up).first);
    if(narrow16(std::abs(int{narrow16(bank_to_up())})) < 136) {
      put(0x53, 0);
      put<int16_t>(0x15, 0);
      put(0x1e8, 3);
      correct_basis();
    }
    break;
  }
  case 3:
    {
    put(0x53, 0);
    put<int16_t>(0x15, 0);
    correct_basis();
    put<int16_t>(0x97, 0);
    int32_t amount{direction_change().first};
    int32_t const inverse_speed{divide(20090, std::max(1, get(0x91)))};
    int16_t const up{get<int16_t>(0x1b)};
    int16_t const pitch{narrow16(narrow32(int64_t{narrow16(narrow16(divide(2097152, up)) * 4 - (up >> 5))} * inverse_speed) >> 9)};
    int16_t const yaw{narrow16(narrow32(int64_t{get<int16_t>(0x21) >> 5} * inverse_speed) >> 9)};
    put<int16_t>(0x1fc, pitch);
    put<int16_t>(0x1fa, yaw);
    amount = std::min(amount, 16384);
    uint32_t const angular{integer_sqrt(static_cast<uint32_t>(int64_t{pitch} * pitch + int64_t{yaw} * yaw))};
    if(!angular) {
      throw format_error{"AI turn has zero angular demand"};
    }
    if(approximate_distance(delta) < (divide(narrow32(int64_t{amount} * get(0x91) * 3), angular) >> 1)) {
      put(0x1dc, 2);
    }
    if(amount < pitch || get(0x1dc) == 2) {
      set_vector(0x1c2, {0, 16384, 0});
      put(0x1e8, 4);
    }
    break;
  }
  case 4:
    if(narrow16(std::abs(int{narrow16(bank_to_up())})) < 136) {
      set_level_up();
      put<int16_t>(0x15, 0);
      put(0x53, 0);
      correct_basis();
      put(0x1e8, 1);
      put<int16_t>(0x1f8, 0);
      if(dot14(vector(0x13), vector(0x1bc)) < 1 || get(0x1dc) == 2) {
        put(0x1dc, 1);
        return 2;
      }
      return 1;
    }
    break;
  default:
    break;
  }
  return 0;
}

int32_t ai_aircraft::pass_waypoint(vector3i const &waypoint) {
  put(0x1f4, (800 - get<int16_t>(0xef)) >> 2);
  auto const wanted{[&]{
    vector3i const delta{narrow32(int64_t{waypoint[0]} - get(0x25)), 0, narrow32(int64_t{waypoint[2]} - get(0x2d))};
    auto const v{direction(delta)};
    set_vector(0x1bc, v);
    return std::pair{v, approximate_distance(delta)};
  }};
  switch(get(0x1e0)) {
  case 0:
    if(get(0x198) < 1) {
      auto const [v, length]{wanted()};
      if(narrow16(dot14(vector(0x13), v)) < 1) {
        put(0x1e0, 1);
      } else {
        put(0x198, std::min(160, divide(length, get(0x91)) & 65535));
      }
    } else if(altitude(waypoint[1])) {
      put(0x1e0, 2);
    }
    break;
  case 1:
    if(altitude(get(0x29))) {
      put(0x1e0, 0);
      return -1;
    }
    break;
  case 2:
    {
    int32_t const result{toward_waypoint(waypoint)};
    if(result == 1) {
      put(0x1e0, 3);
      return -2;
    }
    if(result == 2) {
      put(0x1e0, 0);
      return -1;
    }
    break;
  }
  case 3:
    if(get(0x1ec) < 1) {
      auto const [v, length]{wanted()};
      set_level_up();
      int16_t const alignment{narrow16(dot14(vector(0x13), v))};
      if(e.early_aircraft_motion() ? alignment <= 0 : narrow32(int64_t{length} - int64_t{get(0x91)} * 32) < 1 || alignment < 15528) {
        put(0x1e0, 0);
        correct_basis();
        return -1;
      }
      set_forward(v);
      correct_basis();
    }
    break;
  default:
    break;
  }
  return 0;
}

int32_t ai_aircraft::follow_route(vector3i const &waypoint, int32_t const command) {
  int32_t result{0};
  put(0x216, get<uint32_t>(0x216) | 64);
  if(get(0x1d8) == 1) {
    if(e.early_aircraft_motion()) {
      put(0x202, get(0x29));
    }
    int32_t const turn{toward_waypoint(waypoint)};
    if(turn == 1) {
      put(0x1d8, 2);
      put(0x198, 16);
      put(0x202, waypoint[1]);
    } else if(turn == 2) {
      result = -1;
    }
  } else if(get(0x1d8) == 2) {
    result = pass_waypoint(waypoint);
  }
  if(result == -1) {
    if(command == 11) {
      put(0x216, get<uint32_t>(0x216) | 256);
      put<uint8_t>(0x184, get<uint8_t>(0x184) | 3);
    } else if(command == 12) {
      put(0x216, get<uint32_t>(0x216) & ~256U);
      put<uint8_t>(0x184, get<uint8_t>(0x184) & ~3U);
    }
  }
  return result;
}

int32_t ai_aircraft::special_manoeuvre() {
  int32_t const phase{get(0x1d8)};
  int16_t const rate{get<int16_t>(0x1cc)};
  if(phase == 1) {
    if(get<int16_t>(0x15) > 15395) {
      put<int16_t>(0x13, get<int16_t>(0x13) + rate);
      put<int16_t>(0x17, get<int16_t>(0x17) + rate);
    } else {
      put(0x1d8, phase + 1);
    }
  } else if(phase == 2) {
    put<int16_t>(0x15, get<int16_t>(0x15) + (rate * -16383 >> 14));
    if(get<int16_t>(0x15) <= -12551) {
      put(0x1d8, phase + 1);
    }
  }
  auto const basis{e.basis(a + 0x13)};
  basis3i fine;
  for(size_t i{0}; i < 3; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      fine[i][j] = basis[i][j] * 8;
    }
  }
  e.set_basis(a + 0x4f, fine);
  correct_basis();
  return 0;
}

int32_t ai_aircraft::release_formation(vector3i const &waypoint, int32_t const command) {
  if(get(0x1e4) == 1) {
    if(follow_route(waypoint, command) == -1) {
      put(0x1e4, 2);
    }
    return 0;
  }
  if(get(0x1e4) != 2) {
    return 0;
  }
  put(0x21e, int64_t{get(0x21e)} - 1);
  if(get(0x21e) > 0) {
    return 0;
  }
  int16_t const index{get<int16_t>(0xff)};
  if(index >= get<int16_t>(0x101) - 1 || e.get<int16_t>(get<uint32_t>(0x103) + static_cast<uint32_t>(index) * 18 + 32) == 10) {
    return -1;
  }
  auto const flags{get<uint16_t>(0x17b)};
  if((flags & 1) && !(flags & 2) && !get<uint32_t>(0x171) && request_follower(e, a, 16, 0)) {
    put(0x21e, 128);
    return 0;
  }
  put<uint32_t>(0x216, get<uint32_t>(0x216) & ~64U);
  return -1;
}

} // namespace flanker::simulation::detail
