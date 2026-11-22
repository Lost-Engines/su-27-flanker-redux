#include <algorithm>
#include <cstdlib>
#include "player_sensors.h"
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation::detail {

bool sight_ground_intersection(vector3i &result, vector3i const &origin, vector3s const &direction) {
  if(direction[1] > -857) {
    return false;
  }
  auto const distance{narrow32(-int64_t{divide(int64_t{origin[1]} * 16384, direction[1])})};
  result = {narrow32(int64_t{origin[0]} + (int64_t{distance} * direction[0] >> 14)), 0,
    narrow32(int64_t{origin[2]} + (int64_t{distance} * direction[2] >> 14))};
  return true;
}
void player_sensors::ground_distance() {
  int32_t distance{159996};
  auto const y{e.get<int16_t>(0x481d65)};
  if(y < -857) {
    distance = std::min(distance, narrow32(-int64_t{divide(int64_t{e.get(0x481d79)} * 16384, y)}));
  }
  put(0x68, distance);
}
void player_sensors::ground_geometry() {
  if(get<uint8_t>(0xd4) == 5) {
    int32_t const pitch{get<int16_t>(0xae)};
    int32_t const yaw{narrow16(get<int16_t>(0xac) - e.get<int16_t>(0x481ddd))};
    int32_t const c{sine(pitch + 4096, sin)};
    vector3s const direction{narrow16(sine(yaw + 4096, sin) * c >> 14), narrow16(sine(pitch, sin)), narrow16(sine(yaw, sin) * c >> 14)};
    auto point{e.vector<int32_t>(s + 0xa0)};
    put<int16_t>(0x9e, sight_ground_intersection(point, e.vector<int32_t>(0x481d75), direction));
    e.set_vector(s + 0xa0, point);
  }
  auto const v{ai_shorten(ai_difference(e.vector<int32_t>(s + 0xa0), e.vector<int32_t>(0x481d75))).first};
  auto const basis{e.basis(0x481d63)};
  vector3s body;
  for(size_t i{0}; i < 3; ++i) {
    body[i] = narrow16(dot14(v, basis[i]));
  }
  put<int16_t>(0xb4, angle_atan2(body[2], body[0], atan));
  put<int16_t>(0xb6, angle_atan2(body[1], integer_sqrt(static_cast<uint32_t>(body[0] * body[0] + body[2] * body[2])), atan));
}
void player_sensors::ground_initialise() {
  put<int16_t>(0x9c, 2);
  put<int16_t>(0xac, 0);
  put<int16_t>(0xae, -455);
  clear_radar();
  put<uint8_t>(0xd4, 5);
  ground_slew();
}
void player_sensors::ground_slew() {
  ground_distance();
  if(!(get<uint16_t>(0) & 16)) {
    put<int16_t>(0x9c, 2);
    return;
  }
  int const mode{get<int16_t>(0x9c)};
  if(!mode) {
    ground_geometry();
    put<uint8_t>(0xd4, 6);
    return;
  }
  auto const controls{e.get<uint16_t>(0x462a32)};
  if(!(controls & 0xf000)) {
    return;
  }
  auto yaw{get<int16_t>(0xac)};
  auto pitch{get<int16_t>(0xae)};
  if(controls & 16384) {
    pitch = narrow16(pitch - 4);
  }
  if(controls & 32768) {
    pitch = narrow16(pitch + 4);
  }
  if(controls & 4096) {
    yaw = narrow16(yaw - 4);
  }
  if(controls & 8192) {
    yaw = narrow16(yaw + 4);
  }
  int const limit{e.get<int16_t>(0x46391e)};
  put<int16_t>(0xac, mode == 2 ? 0 : std::clamp(int{yaw}, -limit, limit));
  put<int16_t>(0xae, std::clamp(int{pitch}, -int{e.get<int16_t>(0x463920)}, -141));
  ground_geometry();
}
void player_sensors::ground_track() {
  ground_distance();
  ground_geometry();
  if(!(e.get(0x462b70) & 15)) {
    bool const in_view{narrow16(std::abs(int{get<int16_t>(0xb4)})) <= e.get<int16_t>(0x46391e) && narrow16(std::abs(int{get<int16_t>(0xb6)})) <= e.get<int16_t>(0x463920)};
    if(in_view && ground_visible(e.vector<int32_t>(0x481d75), e.vector<int32_t>(s + 0xa0))) {
      put<int16_t>(0x9e, 1);
    } else {
      clear_radar();
      put<int16_t>(0x9e, 0);
    }
  }
  if(!(get<uint16_t>(0) & 16)) {
    ground_initialise();
    return;
  }
  if(get<int16_t>(0x9c)) {
    put<uint8_t>(0xd4, 5);
    clear_radar();
    return;
  }
  auto const events{e.get<uint16_t>(0x462a30)};
  if(get<uint16_t>(0) & 4) {
    auto const target{get<uint32_t>(0x56)};
    put(0xa0, e.get(target + 0x25));
    put(0xa8, e.get(target + 0x2d));
    e.put<uint16_t>(0x462a30, events & ~16);
    if(events & 16) {
      clear_radar();
    }
    return;
  }
  e.put<uint16_t>(0x462a30, events & ~16);
  if(events & 16) {
    auto const target{find_ground_target(e.vector<int32_t>(s + 0xa0), 32000, 512, 0)};
    e.reference(s + 0x56, target);
    if(target) {
      put<uint16_t>(0, get<uint16_t>(0) | 4);
      reset_weapon();
    }
    return;
  }
  auto const controls{e.get<uint16_t>(0x462a32)};
  if(!(controls & 0xf000)) {
    return;
  }
  auto const forward{normalise14({e.get<int16_t>(0x481d63), 0, e.get<int16_t>(0x481d67)}).first};
  int32_t const x{forward[0] >> 6};
  int32_t const z{forward[2] >> 6};
  if(controls & 4096) {
    put(0xa0, int64_t{get(0xa0)} + z);
    put(0xa8, int64_t{get(0xa8)} - x);
  }
  if(controls & 8192) {
    put(0xa0, int64_t{get(0xa0)} - z);
    put(0xa8, int64_t{get(0xa8)} + x);
  }
  if(controls & 16384) {
    put(0xa0, int64_t{get(0xa0)} - x);
    put(0xa8, int64_t{get(0xa8)} - z);
  }
  if(controls & 32768) {
    put(0xa0, int64_t{get(0xa0)} + x);
    put(0xa8, int64_t{get(0xa8)} + z);
  }
}

} // namespace flanker::simulation::detail
