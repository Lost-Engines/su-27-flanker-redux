#include <algorithm>
#include <cstdlib>
#include "ai_aircraft.h"
#include "simulation/ballistics.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/formation.h"

namespace flanker::simulation::detail {

uint16_t ai_aircraft::select_definition(uint32_t const definition) {
  put<uint32_t>(0x11f, 0);
  if(!definition) {
    return 0;
  }
  int32_t const count{e.get<int16_t>(get<uint32_t>(0x125))};
  if(count < 0 || count > 12) {
    throw format_error{"invalid AI payload layout"};
  }
  for(bool const matching_class : {false, true}) {
    for(uint32_t j{0}; j < static_cast<uint32_t>(count); ++j) {
      auto const other{get<uint32_t>(0x12b + j * 6)};
      if(other && get<int16_t>(0x129 + j * 6) && (matching_class ? (e.get<uint32_t>(other + 1) & 0x7f0) == (e.get<uint32_t>(definition + 1) & 0x7f0) : other == definition)) {
        put<uint32_t>(0x11f, other);
        put<int16_t>(0x123, j);
        return static_cast<uint16_t>(1U << j);
      }
    }
  }
  return 0;
}

void ai_aircraft::reset_task() {
  for(uint32_t off : {0x1e8U, 0x1e4U, 0x1d8U, 0x1dcU}) {
    put(off, 1);
  }
  for(uint32_t off : {0x194U, 0x21eU, 0x22eU, 0x22aU, 0x226U, 0x198U, 0x1e0U, 0x1ecU}) {
    put(off, 0);
  }
  put(0x1a0, 16);
  put(0x1f0, e.get(get<uint32_t>(0xfb) + 0x37));
  actuate(false, 0x77);
  put<uint32_t>(0x216, get<uint32_t>(0x216) & 0xfffffd01U);
}

void ai_aircraft::claim_target(uint32_t const target, uint32_t const owner) {
  if(!e.get<int16_t>(target + 0xa2)) {
    e.put<int16_t>(target + 0xa2, -1);
    schedule_claim(owner ? owner : a, target, 64);
  }
}

void ai_aircraft::target_timeout(uint32_t const target, int32_t const delay) {
  if(e.get<int16_t>(target + 0xa2) == -1) {
    int16_t const deadline{narrow16(narrow16(delay) + e.get<int16_t>(0x462b70))};
    e.put<int16_t>(target + 0xa2, deadline == -1 || !deadline ? 1 : deadline);
  }
}

std::pair<vector3s, vector3i> ai_aircraft::aim_weapon(uint32_t const weapon, uint32_t const target) const {
  auto const local{e.vector(get<uint32_t>(0x125) + 2)};
  auto const basis{e.basis(a + 0x13)};
  auto position{e.vector<int32_t>(a + 0x25)};
  for(size_t j{0}; j < 3; ++j) {
    int64_t sum{0};
    for(size_t k{0}; k < 3; ++k) {
      sum += int64_t{basis[k][j]} * local[k];
    }
    position[j] = narrow32(int64_t{position[j]} + narrow16(narrow32(sum) >> 14));
  }
  auto const [direction, ticks]{gun_lead(position, vector(0x95), e.vector<int32_t>(target + 0x25), e.vector(target + 0x95), (e.get<uint32_t>(target + 0x87) & 0x10000) ? e.vector(target + 0xf3) : vector3s{}, e.get<uint32_t>(target + 0x87), e.get<int16_t>(weapon + 47))};
  return {direction, position};
}

void ai_aircraft::fire_cannon() {
  auto const definition{get<uint32_t>(0xfb)};
  if(get(0x22e) < 2 && !(e.get(definition + 4) & 64)) {
    put(0x22e, int64_t{get(0x22e)} + 1);
  }
  auto const target{get<uint32_t>(0x24a)};
  auto const radar{e.get<uint16_t>(definition + 0x11)};
  if((e.get(0x462b70) & 31) == 0 && radar) {
    send(target, 1, radar & 15);
  }
  if((e.get(0x462b70) & 3) == 0 && get<int16_t>(0x129)) {
    auto const weapon{get<uint32_t>(0x12b)};
    auto const [direction, position]{aim_weapon(weapon, target)};
    message(9);
    spawn_gun(weapon, direction, position, 80);
  }
}

void ai_aircraft::fire_ground_missile() {
  auto const weapon{get<uint32_t>(0x11f)};
  int16_t extent{e.get<int16_t>(weapon + 45)};
  if(!(e.get<uint16_t>(weapon + 68) & 0x208)) {
    extent = narrow16(extent + narrow16(narrow32(int64_t{get(0x29)} * extent) >> 19));
  }
  bool const ready{get(0x1ac) < extent && e.get<int16_t>(weapon + 51) < get(0x1b4) && get(0x1ac) > 250};
  // The DOS routine (0x38289) leaves the formation order flags to the caller.
  if(!e.early_aircraft_motion()) {
    put<uint32_t>(0x216, ready ? get<uint32_t>(0x216) | 4U : get<uint32_t>(0x216) & ~4U);
  }
  if(ready) {
    put(0x22a, int64_t{get(0x22a)} + 1);
    auto const release_delay{int64_t{get(0x18c)} * (e.early_aircraft_motion() ? 2 : 1) + e.get<uint8_t>(weapon + 29)};
    if(!get(0x22e) && release_delay < get(0x22a) && narrow16(std::abs(int{get<int16_t>(0xf3)})) < 102 && get<int16_t>(0x1b) > 10531) {
      put(0x22a, 0);
      auto const target{get<uint32_t>(0x24a)};
      launch_weapon(target, get<int16_t>(0x123));
      message(10);
      put(0x236, int64_t{get(0x236)} - 1);
      put(0x22e, std::max(112, get(0x1ac) >> 2));
      // DOS keeps this countdown between releases. SCE adjusts it for task 7.
      if(!e.early_aircraft_motion() && get(0x242) == 7) {
        if(e.get<uint32_t>(target + 0x87) & 0x800) {
          target_timeout(target, get(0x22e));
        }
        if(!(e.get<uint32_t>(weapon + 1) & 128)) {
          int32_t const delay{narrow32(int64_t{get(0x18c)} + 32)};
          put(0x22e, e.get<uint32_t>(0x4643f8) < 0x31314d47 ? std::min(delay, get(0x22e)) : std::max(delay, get(0x22e)));
        }
      }
    }
  } else {
    put(0x22a, 0);
  }
  if(!e.early_aircraft_motion() && e.get<uint32_t>(weapon + 1) == 0x489) {
    put(0x216, get(0x216) | 4);
    if(!get(0x21a)) {
      put(0x21a, int64_t{get(0x18c)} + 32);
    }
  }
}

void ai_aircraft::fire_rockets() {
  auto const weapon{get<uint32_t>(0x11f)};
  int16_t const slot{get<int16_t>(0x123)};
  if(get(0x1ac) < e.get<int16_t>(weapon + 49) && get(0x1b4) > 16321 && e.get<int16_t>(weapon + 51) < get(0x1ac) && narrow16(std::abs(int{get<int16_t>(0xf3)})) < 102) {
    put(0x22a, int64_t{get(0x22a)} + 1);
    if(e.get<uint8_t>(weapon + 29) < get(0x22a)) {
      auto const [direction, position]{aim_weapon(weapon, get<uint32_t>(0x24a))};
      auto const old{vector(0x13)};
      set_vector(0x13, direction);
      if(!get(0x22e)) {
        put(0x22a, e.get<uint8_t>(weapon + 29) >> 1);
        release_store(get<int16_t>(0x123), 0);
        message(11);
      } else {
        int16_t const next{narrow16(slot + 1)};
        if(next < e.get<int16_t>(get<uint32_t>(0x125)) && get<uint32_t>(0x12b + static_cast<uint32_t>(next) * 6) == weapon) {
          release_store(get<int16_t>(0x123) + 1, 0);
        }
        put(0x22a, 0);
      }
      set_vector(0x13, old);
      put(0x22e, e.get<uint8_t>(weapon + 29));
      return;
    }
  } else {
    put(0x22a, 0);
  }
}

int32_t ai_aircraft::ground_attack(flight::terrain_queries const &terrain) {
  int32_t phase{get(0x1e4)};
  auto const route{get<uint32_t>(0x103) + static_cast<uint32_t>(get<int16_t>(0xff)) * 18};
  auto const waypoint{e.vector<int32_t>(route)};
  if(phase == 1) {
    if(follow_route(waypoint, e.get<int16_t>(route + 14)) == -1) {
      put(0x1e4, 2);
    }
    return 0;
  }
  if(phase == 2) {
    put(0x21e, int64_t{get(0x21e)} - 1);
    if(get(0x21e) < 1) {
      if((get<uint16_t>(0x17b) & 1) && !(get<uint16_t>(0x17b) & 2) && !get<uint32_t>(0x171) && request_follower(e, a, 10, 0, emit_event)) {
        put(0x21e, 112);
      } else {
        e.reference(a + 0x24a, 0);
        put(0x22a, 0);
        put(0x1e0, 13);
        put(0x198, 16);
        if(get(0x236) < 1) {
          put(0x1e4, 5);
        } else {
          auto target{find_ground_target(waypoint, 96000, get<uint16_t>(0x23a) | 0x808, 0)};
          if(!target) {
            target = find_ground_target(waypoint, 96000, get<uint16_t>(0x23a) | 8, 0);
          }
          if(!target) {
            put(0x1e4, 5);
          } else {
            e.set_vector(a + 0x206, e.vector<int32_t>(target + 0x25));
            put<uint32_t>(0x216, get<uint32_t>(0x216) & ~64U);
            e.reference(a + 0x24a, target);
            claim_target(target);
            put(0x1e4, 3);
          }
        }
      }
    }
  } else if(phase == 3) {
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~256U);
    put<uint8_t>(0x184, get<uint8_t>(0x184) & ~3U);
    select_definition(get<uint32_t>(0x11f));
    if(!get<uint32_t>(0x11f)) {
      put(0x1e4, 5);
    } else {
      put(0x198, 0);
      put(0x1e4, 4);
      phase = 4;
    }
  }
  if(phase == 4) {
    auto const target{get<uint32_t>(0x24a)};
    if(!target || !(e.get<uint32_t>(target + 0x87) & 8)) {
      if(!(get(0x216) & 2)) {
        put(0x1e4, 2);
        put(0x236, int64_t{get(0x236)} - 1);
      } else {
        put(0x1e4, 5);
      }
    } else {
      select_tactic(target, terrain);
      if(e.get<uint32_t>(get<uint32_t>(0x11f) + 1) & 0x400) {
        fire_ground_missile();
      } else {
        fire_rockets();
      }
      int32_t const timer{get(0x22e)};
      if(timer > 0) {
        put(0x22e, timer == 1 ? -1 : timer - 1);
      } else if(timer < 0) {
        put(0x22e, 0);
        put(0x1e4, int64_t{get(0x1e4)} - 1);
      }
    }
  } else if(phase == 5) {
    put(0x1e4, 6);
    e.reference(a + 0x24a, 0);
    auto const flags{get<uint32_t>(0x216)};
    if(flags & 2) {
      if(e.get<uint32_t>(0x4643f8) < 0x32314d46) {
        put<int16_t>(0xff, get<int16_t>(0xff) - 1);
      }
      put<int16_t>(0x179, 0);
    }
    put<uint32_t>(0x216, e.get<uint32_t>(0x4643f8) < 0x32314d46 ? (flags & ~66U) | 4U : flags & ~64U);
    put(0x1e0, 13);
    put(0x198, 16);
    send(formation_root(e, a), 15, get<int16_t>(0x10));
  }
  bool const done{execute_tactic(get<uint32_t>(0x24a), terrain) != 0};
  return done && get(0x1e4) == 6 ? -1 : 0;
}

int32_t ai_aircraft::bombing_run(flight::terrain_queries const &terrain) {
  auto const weapon{get<uint32_t>(0x11f)};
  // September starts with target selection. October first levels the aircraft (0x436371).
  bool const october{e.showcase == demo_edition::windows};
  int32_t const phase{e.dos_demo() && get(0x1e4) == 1 ? 2 : get(0x1e4)};
  auto const route{get<uint32_t>(0x103) + static_cast<uint32_t>(get<int16_t>(0xff)) * 18};
  auto const waypoint{e.vector<int32_t>(route)};
  auto const horizontal_delta{[&](vector3i const &point){
    return vector3i{narrow32(int64_t{get(0x206)} - point[0]), 0, narrow32(int64_t{get(0x20e)} - point[2])};
  }};
  auto const find_target{[&]{
    auto const flags{e.get<uint32_t>(weapon + 1)};
    uint16_t include{static_cast<uint16_t>(get<uint16_t>(0x23a) | 8)};
    if(e.early_aircraft_motion()) {
      return find_ground_target(waypoint, 320000, include | 0x800, (flags & 0x200) ? 0x100 : 0);
    }
    uint16_t exclude{};
    if(flags & 0x200) {
      if(e.get<int16_t>(weapon + 39) == 7) {
        exclude |= 4;
      } else {
        include |= 4;
      }
      if(flags != 0x222) exclude |= 0x100;
    }
    auto target{find_ground_target(waypoint, 320000, include | 0x800, exclude)};
    if(!target) target = find_ground_target(waypoint, 320000, include, exclude);
    return target;
  }};
  auto const predict{[&]{return predict_bomb(e.vector<int32_t>(a + 0x25), vector(0x95), e.get<uint32_t>(weapon + 1));}};
  if(phase == 1) {
    if(level_attitude()) {
      put(0x1e4, 2);
    }
  } else if(phase == 2 && e.dos_demo()) {
    if(get(0x198) > 0) {
      return 0;
    }
    if(!weapon) {
      reset_task();
      put(0x242, 0);
    } else if(e.get<uint32_t>(weapon + 1) == 0x224) {
      e.set_vector(a + 0x206, waypoint);
      put(0x1e4, 3);
    } else {
      auto const target{find_target()};
      if(!target) {
        reset_task();
        put(0x242, 0);
      } else if((get<uint16_t>(0x17b) & 3) == 1 && !get<uint32_t>(0x171) && request_follower(e, a, 10, 0, emit_event)) {
        put(0x198, 128);
        return 0;
      } else {
        e.set_vector(a + 0x206, e.vector<int32_t>(target + 0x25));
        claim_target(target);
        put(0x1e4, 3);
      }
    }
    e.reference(a + 0x24a, 0);
  } else if(phase == 2) {
    put(0x216, get(0x216) | 64);
    put(0x21e, int64_t{get(0x21e)} - 1);
    if(get(0x21e) < 1) {
      if((get<uint16_t>(0x17b) & 1) && !(get<uint16_t>(0x17b) & 2) && !get<uint32_t>(0x171) && request_follower(e, a, 10, 0, emit_event)) {
        put(0x21e, october ? 128 : 112);
      } else {
        auto const unavailable{[&]{
          if(october || !get<uint32_t>(0x171)) {
            reset_task();
            put(0x242, 0);
            if(october) send(formation_root(e, a), 15, get<int16_t>(0x10));
          } else {
            put(0x198, 256);
            put(0x1e4, 9);
          }
        }};
        if(!weapon) {
          unavailable();
        } else if(e.get<uint32_t>(weapon + 1) == 0x224) {
          e.set_vector(a + 0x206, waypoint);
          put(0x1e4, 3);
        } else {
          auto const target{find_target()};
          if(!target) {
            unavailable();
          } else {
            e.set_vector(a + 0x206, e.vector<int32_t>(target + 0x25));
            claim_target(target);
            put(0x1e4, 3);
          }
        }
        e.reference(a + 0x24a, 0);
      }
    }
  } else if(phase == 3) {
    put(0x216, get(0x216) | 64);
    auto const point{e.vector<int32_t>(a + 0x206)};
    if(narrow16(toward_waypoint(point))) {
      put(0x1e4, 4);
      int32_t height{terrain.maximum_along_segment(e.vector<int32_t>(a + 0x25), point)};
      if(!e.early_aircraft_motion() && (get(0x216) & 256)) {
        height = 1280;
      } else {
        if(e.early_aircraft_motion() || (e.get<uint32_t>(weapon + 1) & 0x200)) {
          height = std::max(height, terrain.height_bound(point, false));
        }
        height = narrow32(int64_t{height} + 1600);
      }
      if(height <= waypoint[1]) {
        height = std::min(e.early_aircraft_motion() ? 224000 : 320000, waypoint[1]);
      }
      put(0x202, height);
      put(0x20a, height);
      put<uint32_t>(0x216, get<uint32_t>(0x216) & ~64U);
    }
  } else if(phase == 4) {
    if(altitude(get(0x202))) {
      put(0x198, 0);
      put(0x1e4, 5);
      auto const flags{e.get<uint32_t>(weapon + 1)};
      if(e.get<uint32_t>(0x4643f8) > 0x31314d46 && (flags & 0x200) && flags != 0x222) {
        for(uint32_t off : {0x206U, 0x20eU}) {
          int32_t const draw{64 - (random(128) & 65535)};
          int32_t const error{narrow32(int64_t{narrow32(int64_t{narrow32(int64_t{draw} * draw) >> 6} * narrow32(int64_t{get(0x188)} + 1))} * (get(0x202) >> 10))};
          put(off, int64_t{get(off)} + std::clamp(error, -9600, 9600));
        }
      }
    }
  } else if(phase == 5) {
    int16_t const result{narrow16(pass_waypoint(e.vector<int32_t>(a + 0x206)))};
    if(result) {
      auto const target{find_ground_target(e.vector<int32_t>(a + 0x206), 160, 0, 0)};
      e.reference(a + 0x24a, target);
      put(0x20a, 0);
      put(0x198, 0);
      put(0x1e4, 6);
      if(!(e.get<uint32_t>(weapon + 1) & 0x200)) {
        // The X35's value of 750 takes the ground-attack branch in the DOS demo.
        if(e.get<int16_t>(weapon + 47) < (e.early_aircraft_motion() ? 875 : 750)) {
          if((e.get(get<uint32_t>(0xfb) + 4) & 15) < 4) {
            if(result == -1) {
              return -1;
            }
            put(0x1e0, 0);
            put(0x22a, 32);
            put(0x1e4, 7);
          } else {
            reset_task();
            put(0x242, 7);
            put(0x1e4, 4);
          }
        } else {
          if(result != -2) {
            return -1;
          }
          if((approximate_distance(ai_difference(e.vector<int32_t>(a + 0x25), e.vector<int32_t>(a + 0x206))) >> 8) < e.get<int16_t>(weapon + 47)) {
            return -1;
          }
          put(0x1e0, 0);
          put(0x22a, 32);
          put(0x1e4, 7);
        }
      } else {
        auto const impact{predict().impacts[0]};
        vector3i delta{narrow32(int64_t{get(0x25)} - impact[0]), 0, narrow32(int64_t{get(0x2d)} - impact[2])};
        int32_t const speed{get(0x1c8)};
        int32_t const bank{e.get(get<uint32_t>(0xfb) + 0x13)};
        put(0x1fe, int64_t{narrow32(int64_t{narrow32(int64_t{bank} * speed) >> 14} * speed) >> 1} + approximate_distance(delta) + 40000);
        if(result == -2) {
          put(0x1e0, 0);
          delta = horizontal_delta(impact);
          if(narrow16(dot14(vector(0x13), ai_shorten(delta).first)) > 0) {
            put(0x1e4, 7);
            put(0x22a, divide(approximate_distance(delta), get(0x91)));
          }
        }
      }
    }
  } else if(phase == 6) {
    if(get(0x198) < 0) {
      int32_t const error{narrow32(int64_t{get(0x1fe)} - approximate_distance(horizontal_delta(e.vector<int32_t>(a + 0x25))))};
      put(0x1c8, int64_t{e.get(get<uint32_t>(0xfb) + 0x4b)} + (error >> 11));
      if(error < 1) {
        put(0x1e4, 3);
      } else {
        put(0x198, std::min(112, divide(error, get(0x91))));
      }
    }
  } else if(phase == 7) {
    put(0x22a, int64_t{get(0x22a)} - 1);
    if(get(0x22a) < 3) {
      put(0x22e, 0);
      put(0x22a, 0);
      put(0x1e4, 8);
    } else if(get(0x198) < 1) {
      auto const delta{horizontal_delta(e.vector<int32_t>(a + 0x25))};
      auto const wanted{ai_direction(delta)};
      set_vector(0x1bc, wanted);
      set_forward(wanted);
      set_level_up();
      correct_basis();
      int32_t const length{(e.get<uint32_t>(weapon + 1) & 0x200) ? approximate_distance(ai_difference(e.vector<int32_t>(a + 0x206), predict().impacts[0])) : narrow32(int64_t{approximate_distance(delta)} - e.get<int16_t>(weapon + 45) * 256)};
      int32_t const ticks{divide(length, get(0x91))};
      put(0x198, std::max(0, ticks));
      put(0x22a, int64_t{ticks} - (get(0x236) >> 1));
      if(get(0x198) < 240 && !(get<uint8_t>(0x107) & 64)) {
        put(0x216, get(0x216) | 4);
        actuate(true, 64);
      }
      put(0x198, std::min(16, get(0x198)));
    }
  } else if(phase == 8) {
    bool const bomb{(e.get<uint32_t>(weapon + 1) & 0x200) != 0};
    auto const target{get<uint32_t>(0x24a)};
    if(!bomb) {
      target_geometry(target);
      fire_ground_missile();
    } else {
      message(12);
      int16_t const slot{get<int16_t>(0x123)};
      if(e.get<uint32_t>(get<uint32_t>(0x12b + static_cast<uint32_t>(slot) * 6) + 1) == 0x222) {
        put(0x236, 1);
        release_store(slot, target);
      } else {
        int16_t const other{narrow16(slot + 1)};
        if(get<uint32_t>(0x12b + static_cast<uint32_t>(other) * 6) == weapon && get<uint16_t>(0x129 + static_cast<uint32_t>(slot) * 6) <= get<uint16_t>(0x129 + static_cast<uint32_t>(other) * 6)) {
          release_store(other, 0);
        } else {
          release_store(slot, 0);
          if(!get<int16_t>(0x129 + static_cast<uint32_t>(get<int16_t>(0x123)) * 6)) {
            select_definition(get<uint32_t>(0x11f));
            if(!get<uint32_t>(0x11f)) {
              put(0x236, 1);
            }
          }
        }
      }
      put(0x236, int64_t{get(0x236)} - 1);
      if(!get(0x236)) {
        put(0x22a, 0);
        put(0x22e, int64_t{predict().ticks} + 160);
      } else {
        put(0x22a, int64_t{get(0x22a)} + 1);
      }
    }
    if(!get(0x22a)) {
      put(0x198, e.early_aircraft_motion() ? 160 : int64_t{get(0x18c)} + (bomb ? 16 : 128));
      auto const current{get<uint32_t>(0x24a)};
      if(bomb && current) {
        target_timeout(current, get(0x22e));
      }
      put(0x22e, 0);
      put(0x1e4, 9);
      actuate(false, 64);
      e.reference(a + 0x24a, 0);
    }
  } else if(phase == 9 && get(0x198) < 0) {
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~(e.early_aircraft_motion() ? 4U : 6U));
    send(formation_root(e, a), 15, get<int16_t>(0x10));
    return -1;
  }
  return 0;
}

} // namespace flanker::simulation::detail
