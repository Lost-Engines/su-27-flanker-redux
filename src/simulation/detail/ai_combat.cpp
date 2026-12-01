#include <algorithm>
#include "ai_aircraft.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/formation.h"

namespace flanker::simulation::detail {
namespace {
void check_chain(size_t const count) {
  if(count > 65536) {
    throw format_error{"cyclic AI actor list"};
  }
}
int32_t slot_count(world_state const &e, uint32_t const a) {
  int32_t const count{e.get<int16_t>(e.get<uint32_t>(a + 0x125))};
  if(count < 0 || count > 12) {
    throw format_error{"invalid AI payload layout"};
  }
  return count;
}
uint32_t radar_profile(int16_t const radar) {
  return radar == 0x2001 ? 0x47bb00 : radar == 0x1001 ? 0x47bb10 : 0x47bb20;
}
}

void ai_aircraft::send(uint32_t const recipient, int16_t const code, int16_t const value) {
  send_from(a, recipient, code, value);
}

void ai_aircraft::send_from(uint32_t const sender, uint32_t const recipient, int16_t const code, int16_t const value) {
  actor_event const event{e.get<int16_t>(sender + 0x10), e.get<int16_t>(recipient + 0x10), code, value};
  if(emit_event) {
    emit_event(event);
  } else {
    e.enqueue(event);
  }
}

uint16_t ai_aircraft::select_payload(uint32_t const mask, uint32_t actor) {
  if(!actor) {
    actor = a;
  }
  uint32_t best{0};
  uint32_t slot{0};
  for(uint32_t j{0}; j < static_cast<uint32_t>(slot_count(e, actor)); ++j) {
    auto const p{e.get<uint32_t>(actor + 0x12b + j * 6)};
    if(p && e.get<int16_t>(actor + 0x129 + j * 6) && (e.get<uint32_t>(p + 1) & 0x7f0) == mask && (!best || e.get<int16_t>(best + 45) < e.get<int16_t>(p + 45))) {
      best = p;
      slot = j;
    }
  }
  if(!best) {
    return 0;
  }
  e.put<uint32_t>(actor + 0x11f, best);
  e.put<int16_t>(actor + 0x123, slot);
  return static_cast<uint16_t>(1U << slot);
}

uint32_t ai_aircraft::assigned_member(int16_t const target) const {
  auto b{formation_tail(e, a)};
  for(size_t count{0}; b; ++count) {
    check_chain(count);
    if(e.get<int16_t>(b + 0x179) == target) {
      return b;
    }
    b = e.get<uint32_t>(b + 0x171);
  }
  return 0;
}

uint32_t ai_aircraft::acquire_air_target(uint32_t const requested, int32_t const event) {
  auto const definition{get<uint32_t>(0xfb)};
  auto const flags{e.get<uint32_t>(definition + 4)};
  auto const version{e.get<uint32_t>(0x4643f8)};
  int16_t const radar{e.get<int16_t>(definition + 0x11)};
  uint32_t chosen{0};
  int32_t limit{0};
  if(!requested) {
    int32_t const rear_range{version > 0x31314d46 && radar ? e.get<int16_t>(radar_profile(radar) + 8) : 480000};
    bool const awacs{e.get(e.get<uint32_t>(0x468fd0 + (get<uint8_t>(0x12) & 7U) * 4) + 1) != 0};
    limit = (get(0x23e) & 0x18) ? (awacs ? 3200000 : 2240000) : 800000;
    // The original's (sortie_mask & 4) | 0x40 condition is always true.
    if(event == 6) {
      limit = awacs ? 800000 : 320000;
    }
    if(e.early_aircraft_motion()) {
      int32_t const task{get(0x23e)};
      int32_t const search_tasks{e.dos_demo() ? 0x64 : 0x44};
      limit = (task & 0x18) ? 2240000 : (task & search_tasks) ? 800000 : (task & 2) ? 480000 : 384000;
      if(event == 6) limit = e.dos_demo() ? 160000 : 320000;
    }
    auto cursor{e.get<uint32_t>(0x482450)};
    for(size_t count{0}; cursor; ++count) {
      check_chain(count);
      auto const b{e.next_actor(cursor, 0x1000)};
      if(!b) {
        break;
      }
      auto const other_flags{e.get<uint32_t>(b + 0x87)};
      if(e.get<uint8_t>(b + 0x12) == get<uint8_t>(0x12) || (other_flags & 0x1000a) != 0x1000a || e.get(b + 0x29) <= 479 || assigned_member(e.get<int16_t>(b + 0x10))) {
        continue;
      }
      auto const delta{ai_difference(e.vector<int32_t>(b + 0x25), e.vector<int32_t>(a + 0x25))};
      int32_t const length{approximate_distance(delta)};
      if(!e.early_aircraft_motion() && !(flags & 64) && !awacs && dot14(vector(0x13), ai_direction(delta)) < 10531 && rear_range < length) {
        continue;
      }
      if(length < limit) {
        limit = length;
        chosen = b;
      }
    }
  } else {
    chosen = requested;
    auto const [direction, length]{ai_unit(ai_difference(e.vector<int32_t>(requested + 0x25), e.vector<int32_t>(a + 0x25)))};
    limit = length;
    if(event == 14 && e.early_aircraft_motion()) {
      limit = 96000;
    } else if(e.dos_demo()) {
      if(limit > (event == 8 ? 96000 : 320000)) return 0;
    } else if(event != 14) {
      // October writes the contact direction before testing its bearing-weighted range (0x4396c2).
      if(e.showcase == demo_edition::windows) set_vector(0x1bc, direction);
      int32_t maximum{event == 8 ? 128000 : event == 17 ? 448000 : 384000};
      if(e.get<uint32_t>(requested + 0x87) & 0x20000) {
        maximum += 160000;
      }
      limit = narrow32(int64_t{limit} + (dot14(direction, vector(0x13)) + 16384) * 16);
      if(maximum < limit) {
        return 0;
      }
    }
  }
  if(flags & 64) {
    if(limit < 32000) {
      put(0x226, 0);
      return chosen;
    }
    put(0x226, std::min(e.early_aircraft_motion() ? (limit - 16000) >> 10 : get(0x22a), 160));
    return 0;
  }
  if(chosen) {
    // The two short-range profile records changed places between editions.
    bool const first_profile{bool(flags & 512) != e.early_aircraft_motion()};
    put<uint32_t>(0x232, !radar ? 0x47bb50 : limit <= 320000 ? first_profile ? 0x47bb30 : 0x47bb40 : version == 0x30314d46 ? 0x47bb20 : radar_profile(radar));
  }
  return chosen;
}

int32_t ai_aircraft::air_combat(flight::terrain_queries const &terrain) {
  int32_t phase{get(0x1e4)};
  if(phase == 1) {
    auto const route{get<uint32_t>(0x103) + static_cast<uint32_t>(get<int16_t>(0xff)) * 18};
    if(follow_route(e.vector<int32_t>(route), e.get<int16_t>(route + 14)) == -1) {
      return -1;
    }
    put(0x21e, int64_t{get(0x21e)} - 1);
    if(get(0x21e) < 1) {
      auto const target{acquire_air_target()};
      if(target) {
        // October checks the formation flag and available stores before assigning the contact (0x435daf).
        auto const engage{[&]{
          if(e.dos_demo() || select_payload(0x410)) {
            put(0x1e4, int64_t{get(0x1e4)} + 1);
            e.reference(a + 0x24a, target);
            put<uint32_t>(0x216, get<uint32_t>(0x216) & ~64U);
          }
        }};
        if(!get<int16_t>(0x177)) {
          engage();
        } else {
          auto b{formation_tail(e, a)};
          for(size_t count{0}; b; ++count) {
            check_chain(count);
            if(!e.get<int16_t>(b + 0x179) && (e.dos_demo() || (e.get<uint8_t>(b + 0x17b) & 2) || (e.get<uint32_t>(0x4643f8) != 0x30314d46 && b == a))) {
              if(b == a) {
                engage();
              } else if(e.dos_demo() || select_payload(0x410, b)) {
                send(b, 14, e.get<int16_t>(target + 0x10));
                break;
              }
            }
            b = e.get<uint32_t>(b + 0x171);
          }
        }
      }
      put(0x21e, 160);
    }
    return 0;
  }
  if(phase == 2) {
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~256U);
    put<uint8_t>(0x184, get<uint8_t>(0x184) & ~3U);
    select_payload(0x410);
    put(0x198, 0);
    put(0x1e4, 3);
    put<int16_t>(0x179, e.get<int16_t>(get<uint32_t>(0x24a) + 0x10));
    phase = 3;
  }
  if(phase == 3) {
    auto const target{get<uint32_t>(0x24a)};
    if(!(e.get<uint32_t>(target + 0x87) & 8) || (e.early_aircraft_motion() && ((get(0x1ac) >= 563 && !get<uint32_t>(0x11f)) || e.get(target + 0x29) <= 224))) {
      put(0x1e4, 4);
    } else {
      select_tactic(target, terrain);
      if(e.early_aircraft_motion() || ((get(0x1ac) < 563 || get<uint32_t>(0x11f)) && e.get(target + 0x29) > 224)) {
        if(get(0x1ac) < 100) {
          put(0x216, get(0x216) | 16);
          if(get(0x1b4) > 16135 && get(0x1b8) > (e.early_aircraft_motion() ? 8192 : 0)) {
            if(fire_guns) {
              fire_guns();
            } else {
              fire_cannon();
            }
          }
        } else if(!get<uint32_t>(0x11f)) {
          put(0x216, get(0x216) | 16);
        } else {
          put<uint32_t>(0x216, get<uint32_t>(0x216) & ~16U);
          if(request_missile) {
            request_missile();
          } else {
            fire_missile();
          }
        }
        // October also sends this order to a free wingman every eight seconds (0x43604d).
        if(!e.dos_demo() && (e.get(0x462b70) & 127) == 0 && get(0x1ac) < 1250 && !get<uint32_t>(0x171) && get<int16_t>(0x177)) {
          int32_t limit{384000};
          uint32_t best{0};
          auto b{formation_tail(e, a)};
          for(size_t count{0}; b && b != a; ++count) {
            check_chain(count);
            if(e.get<uint8_t>(b + 0x17b) & 2) {
              int32_t const length{approximate_distance(ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(b + 0x25)))};
              bool const armed{select_payload(0x410, b) != 0};
              if((armed || length <= 128000) && length < limit) {
                limit = length;
                best = b;
              }
            }
            b = e.get<uint32_t>(b + 0x171);
          }
          if(best) {
            send(best, 14, e.get<int16_t>(target + 0x10));
          }
        }
        int32_t const timer{get(0x22e)};
        if(timer > 0) {
          put(0x22e, timer == 1 ? -1 : timer - 1);
        } else if(timer < 0) {
          put(0x22e, 0);
          put(0x1e4, int64_t{get(0x1e4)} - 1);
        }
      } else {
        put(0x1e4, 4);
      }
    }
  } else if(phase == 4) {
    put(0x22a, 0);
    e.reference(a + 0x24a, 0);
    put<int16_t>(0x179, 0);
    put(0x1e4, 5);
    if(e.get<uint32_t>(0x4643f8) < 0x32314d46) {
      put<int16_t>(0xff, get<int16_t>(0xff) - 1);
      put<uint32_t>(0x216, (get<uint32_t>(0x216) | 4U) & ~2U);
    }
    put(0x1e0, 13);
    put(0x198, 16);
    send(formation_root(e, a), 15, get<int16_t>(0x10));
  }
  bool const done{execute_tactic(get<uint32_t>(0x24a), terrain) != 0};
  return done && get(0x1e4) == 5 ? -1 : 0;
}

void ai_aircraft::fire_missile() {
  auto const profile{get<uint32_t>(0x232)};
  auto const definition{get<uint32_t>(0xfb)};
  auto weapon{get<uint32_t>(0x11f)};
  put(0x226, int64_t{get(0x226)} - 1);
  if(get(0x226) >= 0) {
    return;
  }
  auto const target{get<uint32_t>(0x24a)};
  int16_t const radar{e.get<int16_t>(definition + 0x11)};
  int32_t const length{get(0x1ac)};
  int32_t const alignment{get(0x1b4)};
  if(!get(0x22a)) {
    put(0x226, e.get(profile));
    if(length < e.get<int16_t>(profile + 8) && (e.get<uint32_t>(target + 0x87) & 2) && e.get<int16_t>(profile + 4) < alignment && e.get(target + 0x91) > 40 && line_of_sight(target, a)) {
      if(length < e.get<int16_t>(profile + 10)) {
        if(!narrow16(random(narrow16(get<int16_t>(0x188) + 1)))) {
          put(0x22a, 1);
        }
      } else if(radar && !(e.get<uint8_t>(target + 0x8b) & (1U << (get<uint8_t>(0x12) & 31)))) {
        send(target, 3, 0);
      }
      return;
    }
    if(!e.early_aircraft_motion() && radar) {
      put<uint32_t>(0x232, length < 1251 ? (e.get(definition + 4) & 512) ? 0x47bb30 : 0x47bb40 : e.get<uint32_t>(0x4643f8) < 0x31314d47 ? 0x47bb20 : radar_profile(radar));
    }
    return;
  }
  put(0x226, 24);
  put(0x22a, int64_t{get(0x22a)} + 24);
  if(e.get<int16_t>(profile + 10) < length || alignment < e.get<int16_t>(profile + 6) || length < 50 || !(e.get<uint32_t>(target + 0x87) & 2) || e.get(target + 0x91) < 40 || !line_of_sight(target, a)) {
    put(0x22a, 0);
    send(target, 2, 0);
  } else if(radar) {
    if((e.get<uint32_t>(0x481dd7) & 0x8000) && get<uint8_t>(0x12) != e.get<uint8_t>(0x481d62)) {
      auto const [direction, range]{ai_unit(ai_difference(e.vector<int32_t>(0x481d75), e.vector<int32_t>(a + 0x25)))};
      if(dot14(direction, vector(0x1bc)) > 16374 && (range >> 8) < e.get<int16_t>(profile + 10)) {
        send(0x481d50, 4, radar & 15);
      }
    }
    send(target, 1, radar & 15);
  }
  if(!get(0x22e) && get(0x22a) > 32) {
    int32_t const maximum{e.get<int16_t>(weapon + 45) >> 2};
    int32_t const closing{get(0x1b0)};
    int16_t const aspect{narrow16(dot14(vector(0x13), e.vector(target + 0x13)))};
    if(length < maximum * 3 - (aspect * maximum >> 14) - closing && 50 - (closing >> 2) < length) {
      int32_t chosen{-1};
      for(uint32_t j{0}; j < static_cast<uint32_t>(slot_count(e, a)); ++j) {
        auto const candidate{get<uint32_t>(0x12b + j * 6)};
        if(candidate && get<int16_t>(0x129 + j * 6) && (e.get<uint32_t>(candidate + 1) & 0x7f0) == 0x410) {
          int32_t const extent{e.get<int16_t>(candidate + 45)};
          if(e.get<int16_t>(candidate + 51) < alignment && extent <= e.get<int16_t>(weapon + 45) && e.get<int16_t>(weapon + 51) < alignment) {
            int32_t const radius{extent >> 2};
            if(length < radius * 3 - (aspect * radius >> 14) - closing) {
              weapon = candidate;
              chosen = static_cast<int32_t>(j);
            }
          }
        }
      }
      if(chosen > 0) {
        if(e.showcase == demo_edition::windows) {
          // October's signed countdown can request an immediate phase change.
          // Its unsigned comparison at 0x439cd2 preserves negative values.
          auto const delay{narrow32(int64_t{length} + closing + 400) >> 2};
          put(0x22e, static_cast<uint32_t>(delay) > 112U ? delay : 112);
        } else {
          int32_t const speed{std::max(200, e.get<int16_t>(weapon + 53) - closing - 150)};
          put(0x22e, std::clamp(divide(shift_left(length, 8), speed), 112, 960));
        }
        launch_weapon(target, chosen);
        message(10);
      }
    }
  }
}

} // namespace flanker::simulation::detail
