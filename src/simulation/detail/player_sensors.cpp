#include "player_sensors.h"
#include <algorithm>
#include <cstdlib>
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/missile.h"
#include "simulation/sensor_math.h"

namespace flanker::simulation::detail {

player_sensors::player_sensors(world_state &world, uint32_t const state)
  : e{world},
    s{state} {
  for(uint32_t i{0}; i < 257; ++i) {
    sin[i] = e.get<uint16_t>(0x462454 + i * 2);
    atan[i] = e.get<uint16_t>(0x462658 + i * 2);
  }
}
int player_sensors::contacts() const {
  int const n{e.get<int16_t>(0x463922)};
  if(n < 0 || n > 10) {
    throw format_error{"sensor contact capacity outside record"};
  }
  return n;
}
int player_sensors::slots() const {
  int const n{e.get<int16_t>(e.get<uint32_t>(0x481e75))};
  if(n < 0 || n > 12) {
    throw format_error{"weapon count outside payload record"};
  }
  return n;
}
void player_sensors::emit(uint32_t const actor, int16_t const code, int16_t const value) {
  notify({e.get<int16_t>(0x481d60), e.get<int16_t>(actor + 0x10), code, value});
}
int32_t player_sensors::radar(uint32_t const actor, int32_t const range, bool const ignore_ecm) const {
  return radar_range(e, actor, e.vector(s + 0x62), range, ignore_ecm);
}
int32_t player_sensors::infrared(uint32_t const actor) const {
  return infrared_range(e.vector(actor + 0x13), e.vector(s + 0x62));
}
void player_sensors::geometry(uint32_t const target) {
  auto const delta{ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(0x481d75))};
  e.set_vector(s + 0x62, ai_direction(delta));
  put(0x68, approximate_distance(delta));
}
void player_sensors::angles(bool const level) {
  auto const direction{e.vector(s + 0x62)};
  vector3s v;
  if(level) {
    auto const yaw{e.get(0x481ddd)};
    int32_t const c{sine(yaw + 4096, sin)};
    int32_t const sn{sine(yaw, sin)};
    v = {narrow16((direction[0] * c >> 14) - (direction[2] * sn >> 14)), direction[1], narrow16((direction[2] * c >> 14) + (direction[0] * sn >> 14))};
  } else {
    auto const basis{e.basis(0x481d63)};
    for(size_t i{0}; i < 3; ++i) {
      v[i] = narrow16(dot14(basis[i], direction));
    }
    put<int16_t>(0x74, v[0]);
  }
  put<int16_t>(0x78, angle_atan2(v[2], v[0], atan));
  put<int16_t>(0x7a, angle_atan2(v[1], integer_sqrt(static_cast<uint32_t>(v[0] * v[0] + v[2] * v[2])), atan));
}
void player_sensors::clear_references() {
  for(int i{0}; i < contacts(); ++i) {
    e.reference(s + 6 + static_cast<uint32_t>(i) * 8, 0);
  }
}
void player_sensors::clear_contacts() {
  put<int16_t>(4, 0);
  put<int16_t>(2, 0);
  put<int16_t>(0x94, 0);
  put(0x5e, e.get(0x462b70));
  clear_references();
}
void player_sensors::clear_radar() {
  put<uint16_t>(0, get<uint16_t>(0) & ~4);
  clear_contacts();
  if(!(get<uint16_t>(0) & 32)) {
    reset_track();
  }
}
void player_sensors::clear_infrared() {
  put<uint16_t>(0, get<uint16_t>(0) & ~32);
  clear_contacts();
  if(!(get<uint16_t>(0) & 4)) {
    reset_track();
  }
}
void player_sensors::reset_track() {
  e.reference(s + 0x56, 0);
  auto const mode{e.get(0x481d2c)};
  if(mode == 1 || mode == 2) {
    put<uint8_t>(0xd4, mode);
  } else if(mode == 5) {
    e.reference(s + 0x5a, 0);
    put<uint8_t>(0xd4, 2);
    reset_weapon();
  }
}
void player_sensors::search() {
  auto flags{get<uint16_t>(0)};
  if(!(flags & 0x50) || (flags & 8)) {
    return;
  }
  auto const events{e.get<uint16_t>(0x462a30)};
  e.put<uint16_t>(0x462a30, events & ~32);
  if(events & 32) {
    put<int16_t>(4, get<int16_t>(4) + 1);
  }
  if(get<int16_t>(4) >= get<int16_t>(2)) {
    put<int16_t>(4, 0);
  }
  auto const tick{e.get(0x462b70)};
  if((events & 16) && !(tick & 15) && get<int16_t>(2) > 0) {
    int const selected{get<int16_t>(4)};
    if(selected < 0 || selected >= contacts()) {
      throw format_error{"selected contact outside scanner"};
    }
    auto const target{get<uint32_t>(6 + static_cast<uint32_t>(selected) * 8)};
    if(!target) {
      throw format_error{"selected contact is empty"};
    }
    if(e.get<uint32_t>(target + 0x87) & 0x8000) {
      put<uint16_t>(0, flags | ((flags & 16) ? 4 : 32));
      e.reference(s + 0x56, target);
      put(0x5e, tick);
      put<uint8_t>(0xd4, 3);
      put<int16_t>(2, 0);
      put<int16_t>(4, 0);
      reset_weapon();
      clear_references();
      e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) & ~16);
      e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 0x1000);
      if(e.get(0x4643f8) > 0x32314d46) {
        geometry(target);
      }
      return;
    }
  }
  auto const controls{e.get<uint16_t>(0x462a32)};
  if(controls & 0xf000) {
    int16_t yaw{get<int16_t>(0xac)};
    int16_t pitch{get<int16_t>(0xae)};
    if(controls & 4096) {
      yaw = narrow16(yaw - 227);
    }
    if(controls & 8192) {
      yaw = narrow16(yaw + 227);
    }
    if(controls & 16384) {
      pitch = narrow16(pitch - 113);
    }
    if(controls & 32768) {
      pitch = narrow16(pitch + 113);
    }
    put<int16_t>(0xac, std::clamp(int{yaw}, -1365, 1365));
    put<int16_t>(0xae, std::clamp(int{pitch}, -2503, 2503));
    e.put<uint16_t>(0x462a32, controls & 4095);
  }
  if(!(flags & 16) && get<int16_t>(0xae) < -455) {
    put<int16_t>(0xae, -455);
  }
  if(narrow16(int64_t{tick} - get(0x5e)) <= 0) {
    return;
  }
  clear_references();
  uint32_t cursor{e.get<uint32_t>(0x482450)};
  int count{0};
  size_t guard{0};
  while(auto const actor = e.next_actor(cursor, 0x1000)) {
    if(++guard > 100000) {
      throw format_error{"cyclic sensor list"};
    }
    if(count >= contacts()) {
      break;
    }
    if(actor == s) {
      continue;
    }
    geometry(actor);
    int const half{e.get<int16_t>(0x463902) >> 1};
    int16_t dx;
    int16_t display;
    auto const f{e.get<uint32_t>(actor + 0x87)};
    if(flags & 16) {
      int const vertical_limit{e.get<int16_t>(0x463904)};
      int const elevation{std::clamp(narrow32(int64_t{get<int16_t>(0xae)} - e.get(0x481f06)), -vertical_limit, vertical_limit)};
      angles(true);
      dx = narrow16(get<int16_t>(0x78) - get<int16_t>(0xac));
      if(!(f & 2) || std::abs(int{dx}) > half || std::abs(int64_t{get<int16_t>(0x7a)} - narrow16(elevation) - e.get(0x481f06)) > e.get<int16_t>(0x463906)) {
        continue;
      }
      if(e.showcase == demo_edition::windows && std::abs(int64_t{e.get(0x481d79)} - e.get(actor + 0x29)) > 192000) continue;
      if(get(0x68) > radar(actor, e.get(0x4638fa), false) || get(0x68) < 9600 || e.get(actor + 0x91) < 40 || e.get(actor + 0x91) > 1300 || e.get(actor + 0x29) <= 480 || !visible(actor)) {
        continue;
      }
      display = narrow16(get(0x68) >> 8);
      put<int16_t>(10 + static_cast<uint32_t>(count) * 8, display);
      emit(actor, 3);
    } else {
      angles(false);
      dx = narrow16(get<int16_t>(0x78) - get<int16_t>(0xac));
      int16_t const dy{narrow16(get<int16_t>(0x7a) - get<int16_t>(0xae))};
      if(!(f & 1) || get(0x68) > infrared(actor) || get(0x68) < 6400 || std::abs(int{dx}) > half || std::abs(int{dy}) > e.get<int16_t>(0x463906) || !visible(actor)) {
        continue;
      }
      display = narrow16(divide(dy * 18750, e.get<int16_t>(0x463906)));
      put<int16_t>(10 + static_cast<uint32_t>(count) * 8, display);
    }
    e.reference(s + 6 + static_cast<uint32_t>(count) * 8, actor);
    put<int16_t>(12 + static_cast<uint32_t>(count) * 8, divide(dx * 16384, half));
    ++count;
  }
  put<int16_t>(2, count);
  put(0x5e, int64_t{tick} + e.get(0x463908));
  scan_complete();
}
void player_sensors::close_combat_search() {
  if(!(get<uint16_t>(0) & 0x50) || (get<uint16_t>(0) & 8) || !(e.get<uint16_t>(0x462a30) & 16)) {
    return;
  }
  int32_t const tick{e.get(0x462b70)};
  if((tick & 15) || narrow16(int64_t{tick} - get(0x5e)) <= 0) {
    return;
  }
  auto cursor{e.get<uint32_t>(0x482450)};
  size_t guard{0};
  while(auto const actor = e.next_actor(cursor, 0x1000)) {
    if(++guard > 100000) {
      throw format_error{"cyclic close-combat sensor list"};
    }
    if(actor == s) {
      continue;
    }
    geometry(actor);
    if(get(0x68) > e.get(0x46390c) || get(0x68) < 6400) {
      continue;
    }
    angles(false);
    if(e.get(0x481d2c) == 2) {
      if(std::abs(int{get<int16_t>(0x78)}) > e.get<int16_t>(0x463910) || get<int16_t>(0x7a) > e.get<int16_t>(0x463912) || get<int16_t>(0x7a) < e.get<int16_t>(0x463914)) {
        continue;
      }
    } else {
      if(e.get<uint32_t>(0x4820e0) & 1024) {
        return;
      }
      int const limit{e.get<int16_t>(0x46391c)};
      int const cone{e.get<int16_t>(0x46391a)};
      if(std::abs(int{get<int16_t>(0x84)}) > limit || std::abs(int{get<int16_t>(0x86)}) > limit || std::abs(get<int16_t>(0x78) - get<int16_t>(0x84)) > cone || std::abs(get<int16_t>(0x7a) - get<int16_t>(0x86)) > cone) {
        continue;
      }
    }
    if(!visible(actor)) {
      continue;
    }
    auto const flags{e.get<uint32_t>(actor + 0x87)};
    if(get<uint16_t>(0) & 16) {
      if((flags & 2) && e.get(actor + 0x91) > 40 && e.get(actor + 0x91) < 1300 && e.get(actor + 0x29) > 480) {
        put<uint16_t>(0, get<uint16_t>(0) | 4);
      }
    } else if(flags & 1) {
      put<uint16_t>(0, get<uint16_t>(0) | 32);
    }
    if(get<uint16_t>(0) & 36) {
      e.reference(s + 0x56, actor);
      put<uint8_t>(0xd4, 3);
      reset_weapon();
      e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) & ~16);
      e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 0x1000);
    }
  }
  put(0x5e, int64_t{tick} + e.get(0x463916));
}

void player_sensors::track() {
  if(!(get<uint16_t>(0) & 0x50)) {
    return;
  }
  auto target{get<uint32_t>(0x56)};
  auto const clear{[&]{
    clear_infrared();
    clear_radar();
  }};
  if(!target || !(e.get<uint32_t>(target + 0x87) & 0x8000)) {
    clear();
    return;
  }
  auto const events{e.get<uint16_t>(0x462a30)};
  e.put<uint16_t>(0x462a30, events & ~16);
  if(events & 16) {
    clear();
    return;
  }
  geometry(target);
  angles(false);
  int32_t const tick{e.get(0x462b70)};
  int const vertical_limit{e.get<int16_t>(0x463904)};
  if(std::abs(int{get<int16_t>(0x78)}) > e.get<int16_t>(0x463902) || get<int16_t>(0x7a) > vertical_limit || (!(tick & 31) && !visible(target))) {
    clear();
    return;
  }
  vector3s relative;
  auto const velocity{e.vector(target + 0x95)};
  auto const player_velocity{e.vector(0x481de5)};
  auto const direction{e.vector(s + 0x62)};
  for(size_t i{0}; i < 3; ++i) {
    relative[i] = narrow16(velocity[i] - player_velocity[i]);
  }
  put<int16_t>(0x6c, dot14(direction, relative));
  auto const transverse{cross14(direction, relative)};
  uint32_t square{0};
  for(auto x : transverse) {
    square += static_cast<uint32_t>(x * x);
  }
  put<int16_t>(0x76, divide(narrow16(integer_sqrt(square)) * 16384, get(0x68)));
  int32_t const yaw{e.get(0x481ddd)};
  int32_t const c{sine(yaw + 4096, sin)};
  int32_t const sn{sine(yaw, sin)};
  put<int16_t>(0x72, angle_atan2((velocity[0] * sn >> 14) + (velocity[2] * c >> 14), (velocity[2] * sn >> 14) - (velocity[0] * c >> 14), atan));
  if(get<uint16_t>(0) & 16) {
    int const aspect{std::abs(int{get<int16_t>(0x72)})};
    if(e.get(0x4643f8) > 0x31314d46 && aspect > 3500 && aspect < 5000) {
      put<uint16_t>(0, get<uint16_t>(0) & ~4);
    }
    auto const speed{e.get(target + 0x91)};
    bool const valid_speed{e.showcase == demo_edition::windows ? speed >= 2 : speed >= 40 && speed <= 1300};
    if(get(0x68) > radar(target, e.get(0x4638fe), true) || get<int16_t>(0x7a) < -vertical_limit || get(0x68) < 4800 || !valid_speed || e.get(target + 0x29) < 480) {
      put<uint16_t>(0, get<uint16_t>(0) & ~4);
    } else if(narrow16(int64_t{tick} - get(0x5e)) > 0) {
      put(0x5e, int64_t{tick} + 32);
      auto const candidate{select_seeker_candidate(e, 2, 0x3fe9, get(0x68), 0x481d50, target, direction)};
      if(!candidate) {
        put<uint16_t>(0, get<uint16_t>(0) & ~4);
      } else {
        bool const original_track{e.showcase != demo_edition::none};
        bool accept{original_track || !(get<uint16_t>(0) & 32)};
        if(!accept) {
          random_sequence rng{e.get<uint32_t>(0x465768)};
          accept = !rng.next(3);
          e.put<uint32_t>(0x465768, rng.state());
        }
        if(original_track) {
          // Both showcases notify the old contact before replacing it (October 0x43e878).
          emit(target, 1, e.get<uint16_t>(0x4638f8) & 15);
        }
        if(accept) {
          e.reference(s + 0x56, candidate);
          put<uint16_t>(0, get<uint16_t>(0) | 4);
        }
        target = get<uint32_t>(0x56);
        if(!original_track) {
          emit(target, 1, e.get<uint16_t>(0x4638f8) & 15);
        }
      }
    }
  }
  if(!(get<uint16_t>(0) & 64) || !(e.get<uint32_t>(target + 0x87) & 1) || infrared(target) <= get(0x68) || get<int16_t>(0x7a) <= -682) {
    put<uint16_t>(0, get<uint16_t>(0) & ~32);
  } else {
    put<uint16_t>(0, get<uint16_t>(0) | 32);
    if(!(tick & 31)) {
      emit(target, 8);
    }
  }
  if(e.get<uint8_t>(target + 0x12) == e.get<uint8_t>(0x481d62)) {
    e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 0x800);
  }
  if(!(get<uint16_t>(0) & 36)) {
    clear();
    return;
  }
  put<int16_t>(0x7c, divide(get<int16_t>(0x78) * 16384, e.get<int16_t>(0x463902)));
  put<int16_t>(0x7e, divide(get<int16_t>(0x7a) * 16384, vertical_limit));
  auto const model{e.get<uint32_t>(target + 0x7f)};
  if((!(get<uint16_t>(0) & 4) && get(0x68) > 96000) || model == 127 || model == 20) {
    e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 0x1000);
    put<int16_t>(0x6c, 0);
    put<int16_t>(0x72, 0);
  }
}
void player_sensors::air_launch_solution() {
  if(!(get<uint16_t>(0) & 36)) {
    put<uint8_t>(0xd5, 11);
    put<int16_t>(0xd0, 0);
    return;
  }
  if(!get<uint16_t>(0xd2)) {
    put<uint8_t>(0xd5, 11);
    return;
  }
  auto const definition{e.get<uint32_t>(0x481e6f)};
  auto const code{e.get<uint32_t>(definition + 1)};
  auto const target{get<uint32_t>(0x56)};
  put<int16_t>(0x80, (e.get<int16_t>(0x481e3b) * sine(e.get(0x481f02) + 4096, sin) >> 14) + (get<int16_t>(0x7c) >> 1));
  put<int16_t>(0x82, get<int16_t>(0x7e) >> 1);
  int16_t const displayed{narrow16(get(0x68) >> 8)};
  if(get<int16_t>(0x74) <= e.get<int16_t>(definition + 0x31)) {
    put<int16_t>(0xd0, 0);
  } else if(code == 0x411 || code == 0x412) {
    // The demo uses target aspect alone for infrared launch clearance.
    bool const in_range{e.dos_demo()
      ? displayed < ((8192 + std::abs(int{get<int16_t>(0x72)})) * 3125 >> 14)
      : get(0x68) < divide(int64_t{infrared(target)} * 2, 3)};
    if(in_range) {
      put<uint16_t>(0xd0, get<uint16_t>(0xd2));
    }
  } else if(!(get<uint16_t>(0) & 4)) {
    if(code != 0x414) {
      put<int16_t>(0xd0, 0);
    } else if(displayed < 1875) {
      put<uint16_t>(0xd0, get<uint16_t>(0xd2));
    }
  } else {
    put<uint16_t>(0xd0, get<uint16_t>(0xd2));
  }
  put(0x90, std::min(960, divide(get(0x68), std::max(200, e.get<int16_t>(definition + 0x35) - get<int16_t>(0x6c)))));
  e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 128);
  int16_t const quarter{narrow16(e.get<int16_t>(definition + 0x2d) >> 2)};
  int16_t const angular{narrow16((8192 - std::abs(get<int16_t>(0x72) * 2)) * 2)};
  put<int16_t>(0x70, (angular * quarter >> 14) + quarter * 3 - get<int16_t>(0x6c));
  put<int16_t>(0x6e, e.get<int16_t>(definition + 0x2f) - (get<int16_t>(0x6c) >> 3));
  if(e.get<uint8_t>(target + 0x12) == e.get<uint8_t>(0x481d62)) {
    return;
  }
  if(e.get<uint32_t>(0x481d30) & 0x1000) {
    if(get<uint16_t>(0xd0)) {
      put<int16_t>(0x94, 1);
    }
  } else if(displayed < get<int16_t>(0x6e)) {
    e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 256);
  } else if(get<uint16_t>(0xd0) && displayed < get<int16_t>(0x70) && get<int16_t>(0x76) < 409) {
    put<int16_t>(0x94, 1);
    e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 16);
  }
}

} // namespace flanker::simulation::detail
