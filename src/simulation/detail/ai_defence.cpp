#include <algorithm>
#include <cstdlib>
#include "ai_aircraft.h"
#include "shared_contacts.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/formation.h"
#include "simulation/sensor_math.h"

namespace flanker::simulation::detail {

void ai_aircraft::release_attack_target(int32_t const delay) {
  if((get(0x242) == 5 || get(0x242) == 6) && get(0x1e4) > 1) {
    e.reference(a + 0x24a, find_ground_target(e.vector<int32_t>(a + 0x206), 160, 0, 0));
  }
  auto const target{get<uint32_t>(0x24a)};
  if(target && (e.get<uint32_t>(target + 0x87) & 0x800)) {
    target_timeout(target, delay);
  }
  e.reference(a + 0x24a, 0);
}

void ai_aircraft::incoming_missile(uint32_t const missile) {
  auto const leader{get<uint32_t>(0x171)};
  if(leader && approximate_distance(ai_difference(e.vector<int32_t>(a + 0x25), e.vector<int32_t>(leader + 0x25))) < 16000) {
    send(leader, 7, e.get<int16_t>(missile + 0x10));
    return;
  }
  bool const modern{e.get<uint32_t>(0x4643f8) >= 0x32314d47};
  int32_t const behaviour{get(0x242)};
  if(!modern) {
    if(behaviour == 12 || ((get(0x216) & 4) && behaviour != 4)) {
      return;
    }
  } else if((get(0x216) & 4) && behaviour != 4 && (behaviour != 7 || (!get(0x22e) && get(0x1e4) > 2))) {
    e.reference(a + 0x252, missile);
  }
  auto const target{get<uint32_t>(0x24a)};
  if(target) {
    auto const flags{e.get<uint32_t>(target + 0x87)};
    if(flags & 0x1000) {
      if(get(0x22e) || approximate_distance(ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(a + 0x25))) <= 160000) {
        return;
      }
    } else {
      if((flags & 0x2000) && !get(0x22e) && (!modern || behaviour != 7 || get(0x22a))) {
        if(modern) {
          e.reference(a + 0x252, missile);
        }
        return;
      }
      release_attack_target(0);
    }
  }
  send(a, 19, e.get<int16_t>(missile + 0x10));
}

bool ai_aircraft::missile_guided(uint32_t const missile) const {
  auto const target{e.get<uint32_t>(missile + 0xb0)};
  return target && (e.get<uint32_t>(target + 0x87) & 0x10000);
}

int32_t ai_aircraft::evade(flight::terrain_queries const &terrain) {
  auto const missile{get<uint32_t>(0x24e)};
  auto const definition{get<uint32_t>(0xfb)};
  if((e.get(definition + 4) & 15) < 4) {
    if(!missile || !(e.get<uint32_t>(missile + 0x87) & 0x8000)) {
      return -1;
    }
    auto point{e.vector<int32_t>(a + 0x25)};
    auto const from{e.vector<int32_t>(missile + 0x25)};
    for(size_t j : {0U, 2U}) {
      point[j] = narrow32(int64_t{point[j]} * 17 - int64_t{from[j]} * 16);
    }
    put(0x198, 160);
    if(!get(0x21a)) {
      put(0x21a, (random(narrow16(int64_t{get(0x18c)} + 16)) & 65535) + 32);
    }
    return toward_waypoint(point) ? -1 : 0;
  }
  int32_t const phase{get(0x1e4)};
  if(phase == 1 && missile && (e.get<uint32_t>(missile + 0x87) & 0x8000)) {
    relative_geometry(missile);
    if(get(0x198) < 1) {
      auto const leader{get<uint32_t>(0x171)};
      auto const next{formation_follower(e, a)};
      auto const nearby{[&](uint32_t b){
        if(!b) {
          return 0;
        }
        int32_t const length{approximate_distance(ai_difference(e.vector<int32_t>(b + 0x25), e.vector<int32_t>(a + 0x25)))};
        return length < 16000 ? length : 0;
      }};
      int32_t const ahead{nearby(leader)};
      int32_t const behind{nearby(next)};
      if(!ahead && !behind) {
        int32_t const choice{random(narrow16(int64_t{get(0x188)} + 3)) & 65535};
        put(0x1e0, choice == 0 ? 14 : choice == 1 ? 17 : choice == 2 ? 16 : 15);
      } else {
        put<uint8_t>(0x17b, get<uint8_t>(0x17b) & 0xbd);
        if(behind) {
          send(next, 19, e.get<int16_t>(missile + 0x10));
        }
        std::array<int32_t, 4> const choices{get(0x1b4) < 1 ? std::array<int32_t, 4>{16, 18, 19, 17} : std::array<int32_t, 4>{17, 19, 18, 16}};
        int32_t const depth{formation_depth(e, a)};
        if(depth >= 1 && depth <= 4) {
          put(0x1e0, choices[static_cast<size_t>(depth - 1)]);
        }
      }
      put(0x198, 320);
      put(0x1c8, e.get(definition + 0x4b));
    }
    put(0x1e4, 2);
  } else if(phase == 2) {
    if(!missile || !(e.get<uint32_t>(missile + 0x87) & 0x8000) || (!missile_guided(missile) && (e.get(0x462b70) & 63) == 0)) {
      put(0x1e4, 3);
    } else {
      relative_geometry(missile);
      if(!get(0x21a)) {
        put(0x21a, (random(narrow16(int64_t{get(0x18c)} + 32)) & 65535) + 32);
      }
      if(get(0x198) < 1) {
        put(0x1e0, get(0x1e0) == 21 ? 15 : 21);
        put(0x198, 320);
      } else if(get(0x198) == 310) {
        auto const head{formation_root(e, a)};
        auto const next{formation_follower(e, a)};
        auto const last{formation_tail(e, a)};
        if(next) {
          if(head == a) {
            e.reference(next + 0x171, 0);
            e.put<int16_t>(next + 0x177, get<int16_t>(0x10));
            int32_t const index{get<int16_t>(0xff)};
            e.put<int16_t>(next + 0xff, index < 1 ? 1 : std::min(index, get<int16_t>(0x101) - 1));
            if(e.get(next + 0x242) == 4) {
              enter_other_waypoint(next, e.get<int16_t>(get<uint32_t>(0x103) + static_cast<uint32_t>(e.get<int16_t>(next + 0xff)) * 18 + 14));
            }
            e.put<uint8_t>(next + 0x17b, e.get<uint8_t>(next + 0x17b) & ~2U);
            e.reference(a + 0x171, last);
          } else if(a != last) {
            e.put<int16_t>(head + 0x177, get<int16_t>(0x10));
            e.reference(next + 0x171, get<uint32_t>(0x171));
            e.reference(a + 0x171, last);
          }
        }
      }
    }
  } else if(phase == 3) {
    uint32_t best{0};
    int32_t nearest{320000};
    auto cursor{e.get<uint32_t>(0x482450)};
    for(size_t n{0}; cursor; ++n) {
      if(n > 65536) {
        throw format_error{"cyclic AI evasion actor list"};
      }
      auto const b{e.next_actor(cursor, 0x1100a)};
      if(!b) {
        break;
      }
      if(get<uint8_t>(0x12) != e.get<uint8_t>(b + 0x12) && e.get(b + 0x29) > 479) {
        auto const length{ai_unit(ai_difference(e.vector<int32_t>(b + 0x25), e.vector<int32_t>(a + 0x25))).second};
        if(length < nearest) {
          nearest = length;
          best = b;
        }
      }
    }
    if(!best) {
      put(0x1e4, 4);
    } else {
      e.reference(a + 0x24a, best);
      reset_task();
      put(0x1e4, 2);
      put(0x242, 3);
      put<uint32_t>(0x216, (get<uint32_t>(0x216) | 2U) & ~4U);
      put<uint8_t>(0x17b, get<uint8_t>(0x17b) & ~2U);
      acquire_air_target(best, 14);
    }
  } else if(phase == 4) {
    e.reference(a + 0x24e, 0);
    put(0x1e4, 5);
    put(0x216, get(0x216) | 2);
    put(0x21a, 0);
    put(0x1e0, 13);
    put(0x198, 16);
    send(formation_root(e, a), 15, get<int16_t>(0x10));
  }
  bool const done{execute_tactic(get<uint32_t>(0x24e), terrain) != 0};
  return done && get(0x1e4) == 5 ? -1 : 0;
}

void ai_aircraft::report_contact(uint32_t const country, uint32_t const target, uint16_t const flags) {
  report_shared_contact(e, angles, country, target, flags, record_contact);
}

int32_t ai_aircraft::awacs() {
  if((e.get(0x462b70) & 127) == 0) {
    auto const country{e.get<uint32_t>(0x468fd0 + (get<uint8_t>(0x12) & 7U) * 4)};
    vector3s last_direction{};
    int32_t last_range{0};
    auto cursor{e.get<uint32_t>(0x482450)};
    for(size_t n{0}; cursor; ++n) {
      if(n > 65536) {
        throw format_error{"cyclic AWACS actor list"};
      }
      auto const b{e.next_actor(cursor, 0x1008)};
      if(!b) {
        break;
      }
      auto const [direction, length]{ai_unit(ai_difference(e.vector<int32_t>(b + 0x25), e.vector<int32_t>(a + 0x25)))};
      set_vector(0x1bc, direction);
      int16_t const extent{e.get<int16_t>(0x480330 + e.get<uint32_t>(b + 0x7f) * 2)};
      int32_t const maximum{radar_range(e.vector(b + 0x13), direction, extent, 12800000, e.get<uint8_t>(b + 0x8c))};
      if(length > maximum || length <= 319999 || e.get(b + 0x91) <= 29 || e.get(b + 0x91) >= 2001) {
        continue;
      }
      if(get(0x29) > e.get(b + 0x29) && narrow16(std::abs(int{narrow16(dot14(direction, e.vector(b + 0x13)))})) <= 2844) {
        continue;
      }
      if(!line_of_sight(b, a) || (std::abs(int64_t{length} - last_range) < 12800 && dot14(last_direction, direction) > 16380)) {
        continue;
      }
      uint16_t flags{8};
      if(length < 4800000 && (e.get<uint32_t>(b + 0x87) & 0x10000)) {
        flags |= static_cast<uint16_t>(e.get<uint8_t>(b + 0x12) == get<uint8_t>(0x12) ? 2 : 1);
      }
      report_contact(country, b, flags);
      last_direction = direction;
      last_range = length;
    }
  }
  auto const route{get<uint32_t>(0x103) + static_cast<uint32_t>(get<int16_t>(0xff)) * 18};
  return follow_route(e.vector<int32_t>(route), e.get<int16_t>(route + 14));
}

void ai_aircraft::defensive_target() {
  auto const target{get<uint32_t>(0x24a)};
  bool search{false};
  if(!target) {
    put(0x226, int64_t{get(0x226)} - 1);
    search = get(0x226) < 0;
  } else if(e.get<uint32_t>(target + 0x87) & 0x1000) {
    if(!(e.get<uint32_t>(target + 0x87) & 8)) {
      e.reference(a + 0x24a, 0);
      return;
    }
    target_geometry(target);
    if(get(0x1ac) < 100) {
      if(get(0x1b4) < -14188 && get(0x242) != 10) {
        if(fire_guns) {
          fire_guns();
        } else {
          fire_cannon();
        }
      }
    } else if(get(0x1ac) < 176) {
      int32_t const old{get(0x226)};
      put(0x226, int64_t{old} + 1);
      search = old >= 161;
    } else {
      search = true;
    }
  }
  if(search) {
    e.reference(a + 0x24a, acquire_air_target());
  }
}

void ai_aircraft::after_manoeuvre() {
  if(e.get(get<uint32_t>(0xfb) + 4) & 64) {
    defensive_target();
  }
  if(get(0x21a)) {
    put(0x21a, int64_t{get(0x21a)} - 1);
    if(!get(0x21a)) {
      countermeasure();
    }
  }
  auto const missile{get<uint32_t>(0x252)};
  if(missile) {
    if(!(e.get<uint32_t>(missile + 0x87) & 0x8000) || !missile_guided(missile)) {
      e.reference(a + 0x252, 0);
    } else {
      incoming_missile(missile);
      if(get<uint32_t>(0x24e) == get<uint32_t>(0x252)) {
        e.reference(a + 0x252, 0);
      } else if(!get(0x21a)) {
        put(0x21a, (random(narrow16(int64_t{get(0x18c)} + 32)) & 65535) + 32);
      }
    }
  }
}

} // namespace flanker::simulation::detail
