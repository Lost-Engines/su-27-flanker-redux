#include <algorithm>
#include "ai_aircraft.h"

namespace flanker::simulation::detail {

int32_t ai_aircraft::advance_route() {
  auto const route{get<uint32_t>(0x103)}; int32_t const count{get<int16_t>(0x101)};
  auto const command{[&](int32_t index){ return e.get<int16_t>(route + static_cast<uint32_t>(index) * 18 + 14); }};
  if(command(get<int16_t>(0xff)) == 8 && get(0x19c)) {
    for(int32_t j{0}; j < count; ++j) {
      if(command(j) == 7) {
        put<int16_t>(0xff, j - 1);
        break;
      }
    }
  }
  if(e.get<uint32_t>(0x4643f8) < 0x31314d47 || !(get(0x216) & 2)) {
    put<int16_t>(0xff, get<int16_t>(0xff) + 1);
  } else {
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~2U);
  }
  if(e.get<uint32_t>(0x4643f8) < 0x31314d47 || !(get(0x216) & 2)) { put<int16_t>(0xff, get<int16_t>(0xff) + 1); } else { put<uint32_t>(0x216, get<uint32_t>(0x216) & ~2U); }
  bool const done{get<int16_t>(0xff) >= count};
  if(done) {
    put<int16_t>(0xff, get<int16_t>(0xff) - 1);
    group_complete();
  }
  enter_waypoint(command(get<int16_t>(0xff)));
  return done;
}

int32_t ai_aircraft::manoeuvre(flight::terrain_queries const &terrain, flight::airports const &airports) {
  auto const route{get<uint32_t>(0x103) + static_cast<uint32_t>(get<int16_t>(0xff)) * 18};
  int32_t const kind{get(0x242)};
  // Landing and combat can retain an exhausted route. Only route-following
  // behaviours read its current waypoint in the original dispatch table.
  switch(kind) {
  case 0:
  case 8:
    return follow_route(e.vector<int32_t>(route), e.get<int16_t>(route + 14));
  case 1:
    return takeoff();
  case 2:
    return land(terrain);
  case 3:
    return air_combat(terrain);
  case 4:
    return follow_formation(terrain, airports);
  case 5:
  case 6:
    return bombing_run(terrain);
  case 7:
    return ground_attack(terrain);
  case 9:
    return awacs();
  case 10:
    return special_manoeuvre();
  case 11:
    return release_formation(e.vector<int32_t>(route), e.get<int16_t>(route + 14));
  case 12:
    return evade(terrain);
  default:
    return other_behaviour(kind);
  }
}

int32_t ai_aircraft::tick(flight::terrain_queries const &terrain, flight::airports const &airports) {
  auto const branch{prepare(terrain)}; if(branch == preparation::delayed) { return 0; } int32_t result{0};
  if(branch == preparation::formation) { result = follow_formation(terrain, airports); } else {
    if(!get(0x1a0)) { if(altitude(get(0x1a4))) { put(0x1a0, 32); } } else { result = manoeuvre(terrain, airports); }
    int16_t const current{get<int16_t>(0xeb)}, wanted{narrow16(get<int16_t>(0xf7) * 2 - current + narrow16(get(0x1f4)))};
    put<int16_t>(0xeb, current + std::clamp(int{wanted}, -5, 4)); put<int16_t>(0x1fa, std::clamp(int{get<int16_t>(0x1fa)}, -30, 30));
    put<int16_t>(0x1fc, std::max(-30, std::min(get(0x1cc), int{get<int16_t>(0x1fc)})));
  }
  if(result == -1) {
    result = advance_route();
  }
  after_manoeuvre();
  put<int16_t>(0x182, get<int16_t>(0x182) - 1);
  if(get<int16_t>(0x182) < 1 && collision()) {
    impact(e.vector<int32_t>(a + 0x25));
    group_complete();
    return 1;
  }
  auto display_velocity{vector(0x13)};
  for(auto &x : display_velocity) {
    x = narrow16(x * narrow16(get(0x91)) >> 14);
  }
  set_vector(0x9b, display_velocity);
  return result;
}

} // namespace flanker::simulation::detail
