#include <algorithm>
#include <cstdlib>
#include "player_sensors.h"
#include "simulation/ballistics.h"
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation::detail {
namespace {
vector3s world_direction(basis3s const &basis, vector3s const &v) {
  vector3s result;
  for(size_t i{0}; i < 3; ++i) {
    result[i] = narrow16((int64_t{basis[0][i]} * v[0] + int64_t{basis[1][i]} * v[1] + int64_t{basis[2][i]} * v[2]) >> 14);
  }
  return result;
}
vector3s body_direction(basis3s const &basis, vector3s const &v) {
  vector3s result;
  for(size_t i{0}; i < 3; ++i) {
    result[i] = narrow16(dot14(basis[i], v));
  }
  return result;
}
std::array<int32_t, 2> direction_angles(vector3s const &v, angle_table const &table) {
  return {angle_atan2(v[2], v[0], table), angle_atan2(v[1], integer_sqrt(static_cast<uint32_t>(v[0] * v[0] + v[2] * v[2])), table)};
}
} // anonymous namespace
void player_sensors::infrared_boresight() {
  e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 4096);
  auto const definition{e.get<uint32_t>(0x481e6f)};
  if(get<uint16_t>(0xd0)) {
    auto const target{get<uint32_t>(0x5a)};
    if(e.get<uint8_t>(target + 0x12) != e.get<uint8_t>(0x481d62)) {
      put<int16_t>(0x94, 1);
    } else {
      e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 2048);
    }
    geometry(target);
    angles(false);
    put<int16_t>(0x80, get<int16_t>(0x78) >> 2);
    put<int16_t>(0x82, get<int16_t>(0x7a) >> 2);
    bool release{e.get<int16_t>(definition + 49) > get<int16_t>(0x74) || get(0x68) > 320000 || (e.get<uint32_t>(target + 0x87) & 0x8001) != 0x8001};
    if(!release) {
      auto const events{e.get<uint16_t>(0x462a30)};
      e.put<uint16_t>(0x462a30, events & ~16);
      release = (events & 16) != 0;
    }
    if(release) {
      put<int16_t>(0xd0, 0);
      e.reference(s + 0x5a, 0);
      put<int16_t>(0x80, 0);
      put<int16_t>(0x82, 0);
    }
    return;
  }
  if(!(e.get<uint16_t>(0x462a30) & 16)) {
    return;
  }
  auto cursor{e.get<uint32_t>(0x482450)};
  size_t guard{0};
  while(auto const target = e.next_actor(cursor, 0x1000)) {
    if(++guard > 100000) {
      throw format_error{"cyclic boresight target list"};
    }
    if(!(e.get<uint32_t>(target + 0x87) & 1) || target == s) {
      continue;
    }
    geometry(target);
    angles(false);
    if(get(0x68) > 320000 || e.get<int16_t>(definition + 49) > get<int16_t>(0x74)) {
      continue;
    }
    if(e.get(0x481d2c) == 4) {
      if(get<int16_t>(0x74) <= 0x3fe9) {
        continue;
      }
    } else if((e.get<uint32_t>(0x4820e0) & 1024) || std::abs(int{get<int16_t>(0x78)} - get<int16_t>(0x84)) >= 136 || std::abs(int{get<int16_t>(0x7a)} - get<int16_t>(0x86)) >= 136) {
      continue;
    }
    e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) & ~16);
    put<uint16_t>(0xd0, get<uint16_t>(0xd2));
    e.reference(s + 0x5a, target);
  }
}
bool player_sensors::object_launch_solution(uint32_t const target) {
  auto const definition{e.get<uint32_t>(0x481e6f)};
  geometry(target);
  angles(false);
  put<int16_t>(0x80, get<int16_t>(0x78) >> 2);
  put<int16_t>(0x82, get<int16_t>(0x7a) >> 2);
  put(0x90, divide(get(0x68), e.get<int16_t>(definition + 53)));
  e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 128);
  int16_t const range{narrow16(get(0x68) >> 8)};
  if(range <= get<int16_t>(0x70) && e.get<int16_t>(definition + 49) <= get<int16_t>(0x74)) {
    if(get<int16_t>(0x6e) > range) {
      e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 256);
    } else {
      put<int16_t>(0x94, 1);
      e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 16);
      put<uint16_t>(0xd0, get<uint16_t>(0xd2));
    }
    return true;
  }
  put<int16_t>(0xd0, 0);
  put<int16_t>(0x80, 0);
  put<int16_t>(0x82, 0);
  return false;
}
void player_sensors::radar_ground_launch() {
  if(!(get<uint16_t>(0) & 4)) {
    put<uint8_t>(0xd5, 11);
    put<int16_t>(0xd0, 0);
    return;
  }
  if(!get<uint16_t>(0xd2)) {
    put<uint8_t>(0xd5, 11);
    return;
  }
  auto const definition{e.get<uint32_t>(0x481e6f)};
  put<int16_t>(0x70, e.get<int16_t>(definition + 45));
  put<int16_t>(0x6e, e.get<int16_t>(definition + 47));
  object_launch_solution(get<uint32_t>(0x56));
}
bool player_sensors::weapon_sight_intersection() {
  auto const direction{normalise14(world_direction(e.basis(0x481d63), e.vector(s + 0xbc))).first};
  e.set_vector(s + 0x62, direction);
  if(direction[1] > -857 || narrow32(direction[1] * 64LL + e.get(0x481d79)) > 0) {
    put(0x68, 159996);
    put<int16_t>(0xb8, 0);
    return false;
  }
  auto point{e.vector<int32_t>(s + 0xc2)};
  bool const valid{sight_ground_intersection(point, e.vector<int32_t>(0x481d75), direction)};
  e.set_vector(s + 0xc2, point);
  put<int16_t>(0xb8, valid);
  put(0x68, approximate_distance(ai_difference(point, e.vector<int32_t>(0x481d75))));
  return valid;
}
bool player_sensors::weapon_sight_slew() {
  auto const controls{e.get<uint16_t>(0x462a32)};
  if(!(get<uint16_t>(0) & 16) && (controls & 0xf000)) {
    auto yaw{get<int16_t>(0x78)};
    auto pitch{get<int16_t>(0x7a)};
    if(controls & 4096) {
      yaw = narrow16(yaw - 4);
    }
    if(controls & 8192) {
      yaw = narrow16(yaw + 4);
    }
    if(controls & 16384) {
      pitch = narrow16(pitch - 4);
    }
    if(controls & 32768) {
      pitch = narrow16(pitch + 4);
    }
    put<int16_t>(0x78, std::clamp(int{yaw}, -500, 500));
    put<int16_t>(0x7a, pitch < -500 ? -500 : std::min(pitch, get<int16_t>(0xba)));
    weapon_direction();
  }
  if(!(e.get(0x462b70) & 15)) {
    weapon_sight_intersection();
    if(get<int16_t>(0xb8)) {
      put<int16_t>(0xb8, ground_visible(e.vector<int32_t>(0x481d75), e.vector<int32_t>(s + 0xc2)));
    }
  } else if(get<int16_t>(0xb8)) {
    weapon_sight_intersection();
  }
  put<int16_t>(0x80, get<int16_t>(0x78));
  put<int16_t>(0x82, get<int16_t>(0x7a));
  return get<int16_t>(0xb8) != 0;
}
bool player_sensors::weapon_sight_track() {
  auto const [direction, distance]{ai_unit(ai_difference(e.vector<int32_t>(s + 0xc2), e.vector<int32_t>(0x481d75)))};
  put(0x68, distance);
  e.set_vector(s + 0x62, direction);
  auto const body{body_direction(e.basis(0x481d63), direction)};
  e.set_vector(s + 0xbc, body);
  auto const angles{direction_angles(body, atan)};
  put<int16_t>(0x78, angles[0]);
  put<int16_t>(0x7a, angles[1]);
  if(!(e.get(0x462b70) & 15)) {
    put<int16_t>(0xb8, ground_visible(e.vector<int32_t>(0x481d75), e.vector<int32_t>(s + 0xc2)));
  }
  return get<int16_t>(0xb8) != 0;
}
void player_sensors::ground_missile_solution() {
  auto const definition{e.get<uint32_t>(0x481e6f)};
  put<int16_t>(0x70, e.get<int16_t>(definition + 45));
  put<int16_t>(0x6e, e.get<int16_t>(definition + 47));
  if(!get<uint16_t>(0xd0)) {
    if(!weapon_sight_slew() || get(0x68) > get<int16_t>(0x70) * 256) {
      return;
    }
    auto const events{e.get<uint16_t>(0x462a30)};
    e.put<uint16_t>(0x462a30, events & ~16);
    if(!(events & 16)) {
      return;
    }
    auto const target{find_ground_target(e.vector<int32_t>(s + 0xc2), narrow32(int64_t{get(0x68)} * 1427 >> 14), get<uint16_t>(0x9a), 0x3000)};
    e.reference(s + 0x5a, target);
    if(target) {
      put<uint16_t>(0xd0, get<uint16_t>(0xd2));
    }
    return;
  }
  auto const target{get<uint32_t>(0x5a)};
  e.set_vector(s + 0xc2, e.vector<int32_t>(target + 0x25));
  if(!weapon_sight_track() || !object_launch_solution(target)) {
    reset_weapon();
    return;
  }
  auto const events{e.get<uint16_t>(0x462a30)};
  e.put<uint16_t>(0x462a30, events & ~16);
  if(events & 16) {
    reset_weapon();
  }
}
void player_sensors::emitter_launch_solution() {
  auto const definition{e.get<uint32_t>(0x481e6f)};
  int16_t const maximum{e.get<int16_t>(definition + 45)};
  put<int16_t>(0x70, (e.get<uint16_t>(definition + 68) & 0x208) ? maximum : maximum + (narrow32(int64_t{maximum} * e.get(0x481d79)) >> 19));
  put<int16_t>(0x6e, e.get<int16_t>(definition + 47));
  if(get<uint16_t>(0) & 16) {
    e.reference(s + 0x5a, 0);
    put(0x68, 159996);
    return;
  }
  auto const count{e.get(0x481cc0)};
  if(count < 0 || count > 10) {
    throw format_error{"emitter count outside receiver list"};
  }
  if(get<uint16_t>(0xd0)) {
    auto const target{get<uint32_t>(0x5a)};
    object_launch_solution(target);
    int i{0};
    while(i < count && e.get<uint32_t>(0x481c70 + static_cast<uint32_t>(i) * 8) != target) {
      ++i;
    }
    if(i == count || !(e.get<uint32_t>(target + 0x87) & 0x8000)) {
      reset_weapon();
      return;
    }
    auto const events{e.get<uint16_t>(0x462a30)};
    e.put<uint16_t>(0x462a30, events & ~16);
    if(events & 16) {
      reset_weapon();
    }
    return;
  }
  if(!(e.get<uint16_t>(0x462a30) & 16)) {
    return;
  }
  int32_t best{e.get<int16_t>(definition + 49)};
  uint32_t chosen{0};
  for(int i{0}; i < count; ++i) {
    auto const target{e.get<uint32_t>(0x481c70 + static_cast<uint32_t>(i) * 8)};
    if((e.get<uint32_t>(target + 0x87) & 0x8800) != 0x8800) {
      continue;
    }
    auto const direction{ai_direction(ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(0x481d75)))};
    e.set_vector(s + 0x62, direction);
    int16_t const alignment{narrow16(dot14(direction, e.vector(0x481d63)))};
    put<int16_t>(0x74, alignment);
    if(alignment >= e.get<int16_t>(definition + 49) && alignment > best) {
      best = alignment;
      chosen = target;
    }
  }
  if(chosen) {
    e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) & ~16);
    e.reference(s + 0x5a, chosen);
    put<uint16_t>(0xd0, get<uint16_t>(0xd2));
  }
}
void player_sensors::air_gun_solution() {
  put<int16_t>(0x94, 1);
  if(!(get<uint16_t>(0) & 36)) {
    return;
  }
  auto const definition{e.get<uint32_t>(0x481e6f)};
  auto const target{get<uint32_t>(0x56)};
  put<int16_t>(0x80, get<int16_t>(0x78));
  put<int16_t>(0x82, get<int16_t>(0x7a));
  put<int16_t>(0x70, e.get<int16_t>(definition + 49));
  put<int16_t>(0x6e, e.get<int16_t>(definition + 51));
  if(e.get<uint8_t>(target + 0x12) != e.get<uint8_t>(0x481d62)) {
    int16_t const range{narrow16(get(0x68) >> 8)};
    if(range < get<int16_t>(0x6e)) {
      e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 256);
    } else if(range < get<int16_t>(0x70)) {
      e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 16);
    }
  }
  if(get(0x68) >= 44800) {
    put<int16_t>(0x88, 0);
    put<int16_t>(0x8a, 0);
    put(0x90, 20);
    return;
  }
  auto const basis{e.basis(0x481d63)};
  auto position{e.vector<int32_t>(0x481d75)};
  auto const offset{world_direction(basis, e.vector(e.get<uint32_t>(0x481e75) + 2))};
  for(size_t i{0}; i < 3; ++i) {
    position[i] = narrow32(int64_t{position[i]} + offset[i]);
  }
  auto const [aim, ticks]{gun_lead(position, e.vector(0x481de5), e.vector<int32_t>(target + 0x25), e.vector(target + 0x95), (e.get<uint32_t>(target + 0x87) & 0x10000) ? e.vector(target + 0xf3) : vector3s{}, e.get<uint32_t>(target + 0x87), e.get<int16_t>(definition + 47))};
  auto const angles{direction_angles(body_direction(basis, aim), atan)};
  put<int16_t>(0x88, get<int16_t>(0x78) - angles[0]);
  put<int16_t>(0x8a, get<int16_t>(0x7a) - angles[1]);
  put(0x90, ticks >> 4);
}
void player_sensors::ground_gun_solution() {
  auto const definition{e.get<uint32_t>(0x481e6f)};
  auto const code{e.get<uint32_t>(definition + 1)};
  int16_t maximum;
  int16_t minimum;
  if(code == 0x320) {
    if(!get<uint16_t>(0xd2)) {
      for(auto off : {0x82U, 0x80U, 0x8aU, 0x88U, 0x70U, 0x6eU}) {
        put<int16_t>(off, 0);
      }
      put<uint8_t>(0xd5, 11);
      return;
    }
    maximum = e.get<int16_t>(definition + 49);
    minimum = e.get<int16_t>(definition + 51);
  } else {
    put<int16_t>(0x94, 1);
    maximum = e.get<int16_t>(definition + 53);
    minimum = e.get<int16_t>(definition + 55);
  }
  auto velocity{e.vector(0x481f48)};
  int32_t const muzzle{e.get<int16_t>(definition + 47)};
  ground_distance();
  auto const forward{e.vector(0x481d63)};
  for(size_t i{0}; i < 3; ++i) {
    velocity[i] = narrow16(velocity[i] + (forward[i] * muzzle >> 14));
  }
  int32_t const initial{divide(velocity[1] * 16384, 20090)};
  int32_t const square{narrow32(int64_t{divide(shift_left(e.get(0x481d79), 13), 5022)} + narrow32(int64_t{initial} * initial))};
  int16_t ticks{narrow16(int64_t{initial} + integer_sqrt(static_cast<uint32_t>(square)))};
  int16_t const speed{narrow16(integer_sqrt(static_cast<uint32_t>(narrow32(int64_t{velocity[0]} * velocity[0] + int64_t{velocity[1]} * velocity[1] + int64_t{velocity[2]} * velocity[2]))))};
  int16_t const longest{narrow16(divide(maximum * 256, speed))};
  int16_t const shortest{narrow16(divide(minimum * 256, speed))};
  ticks = shortest > ticks ? shortest : std::min(ticks, longest);
  vector3i travel;
  for(size_t i{0}; i < 3; ++i) {
    travel[i] = velocity[i] * ticks;
  }
  travel[1] = narrow32(int64_t{travel[1]} - (narrow32(int64_t{ticks} * ticks * 20090) >> 15));
  auto const angles{direction_angles(body_direction(e.basis(0x481d63), ai_direction(travel)), atan)};
  put<int16_t>(0x88, angles[0]);
  put<int16_t>(0x80, angles[0]);
  put<int16_t>(0x88, angles[1]);
  put<int16_t>(0x82, angles[1]);                                               // Original overwrites +0x88; +0x8a is preserved.
  put<int16_t>(0x70, maximum);
  put<int16_t>(0x6e, minimum);
  int16_t const range{narrow16(get(0x68) >> 8)};
  if(range < minimum) {
    e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 256);
  } else if(range < maximum && e.get(0x481f06) < -91 && get<uint16_t>(0xd0)) {
    put<int16_t>(0x94, 1);
    e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 16);
  }
}

} // namespace flanker::simulation::detail
