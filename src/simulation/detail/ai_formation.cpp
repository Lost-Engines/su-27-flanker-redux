#include <algorithm>
#include <cstdlib>
#include "ai_aircraft.h"
#include "simulation/detail/formation.h"

namespace flanker::simulation::detail {

void ai_aircraft::leave(int16_t const target) {
  if(leave_group) {
    leave_group(target);
  } else {
    leave_formation(e, a, target);
  }
}

void ai_aircraft::detach(int16_t const target) {
  if(detach_group) {
    detach_group(target);
  } else {
    detach_formation(e, a, target);
  }
}

int32_t ai_aircraft::stable_follow(uint32_t const leader, flight::terrain_queries const &terrain, flight::airports const &airports) {
  if(get(0x1e4) != 3) {
    throw format_error{"close formation requires phase 3"};
  }
  if((e.get<uint32_t>(formation_root(e, a) + 0x87) & 0x20000) && e.get<uint32_t>(0x4643f8) > 0x32314d46) {
    put<uint8_t>(0x184, get<uint8_t>(0x184) | 7);
  }
  put<int16_t>(0xf1, e.get<int16_t>(leader + 0xf1));
  auto coarse{e.basis(a + 0x13)};
  auto const coarse_leader{flight_basis(leader)};
  auto fine{e.basis<int32_t>(a + 0x4f)};
  auto const fine_leader{flight_basis<int32_t>(leader)};
  for(size_t j{0}; j < 2; ++j) {
    for(size_t k{0}; k < 3; ++k) {
      coarse[j][k] = narrow16(coarse[j][k] + (narrow16(coarse_leader[j][k] - coarse[j][k]) >> 2));
      fine[j][k] = narrow32(int64_t{fine[j][k]} + (narrow32(int64_t{fine_leader[j][k]} - fine[j][k]) >> 2));
    }
  }
  e.set_basis(a + 0x13, orthonormalise14(coarse));
  e.set_basis(a + 0x4f, orthonormalise17(fine));
  for(uint32_t field : {0xebU, 0xedU}) {
    put<int16_t>(field, get<int16_t>(field) + ((e.get<int16_t>(leader + field) - get<int16_t>(field)) >> 3));
  }
  set_vector(0xf3, e.vector(leader + 0xf3));
  if((e.get(0x462b70) & 15) == 0) {
    auto const difference{static_cast<uint16_t>(get<uint16_t>(0x107) ^ e.get<uint16_t>(leader + 0x107))};
    if(difference) {
      if((difference & 1) && (e.get<uint16_t>(leader + 0x107) & 1)) {
        if(formation_depth(e, a) == 3) {
          detach(0);
          put<int16_t>(0xff, get<int16_t>(0x101) - 2);
          return -1;
        }
        put<uint8_t>(0x17b, get<uint8_t>(0x17b) | 4);
      }
      if((difference & 8) && (get<uint16_t>(0x107) & 8)) {
        drop_brake_parachute();
      }
      actuate(flight::actuator_change::toggle, difference);
      put<uint32_t>(0x216, (get<uint16_t>(0x107) & 32) ? get<uint32_t>(0x216) | 8U : get<uint32_t>(0x216) & ~8U);
    }
  }
  vector3s delta; auto const our_position{e.vector<int32_t>(a + 0x25)}, their_position{e.vector<int32_t>(leader + 0x25)};
  for(size_t j{0}; j < 3; ++j) { delta[j] = narrow16(int64_t{their_position[j]} - our_position[j]); }
  auto const distance{[](vector3s const &v){ return approximate_distance({v[0], v[1], v[2]}); }};
  int32_t const separation{distance(delta)}; auto const body{e.basis(leader + 0x13)};
  if(!(get<uint8_t>(0x17b) & 4)) {
    int const shift{(get<uint16_t>(0x107) & 1) ? 2 : 1};
    for(size_t j{0}; j < 3; ++j) { delta[j] = narrow16(delta[j] + (narrow16((body[2][j] >> shift) - (body[1][j] >> 5) - body[0][j]) >> 2)); }
    int const decay{std::min(4, distance(delta) >> 10) + 5}; for(auto &x : delta) { x = narrow16(x >> decay); }
  } else {
    for(size_t j{0}; j < 3; ++j) { delta[j] = narrow16(delta[j] + (narrow16((body[2][j] >> 2) - (body[1][j] >> 4) - (body[0][j] >> 2) - (body[0][j] >> 1) + body[2][j]) >> 4)); }
    vector3s local; for(size_t j{0}; j < 3; ++j) { local[j] = narrow16(dot14(body[j], delta)); }
    if(local[2] < 961) { int const decay{std::min(4, distance(local) >> 10) + 5}; for(auto &x : local) { x = narrow16(x >> decay); } } else { local = {-16, 0, narrow16(local[0] > 1600 ? local[2] >> 6 : 0)}; }
    for(size_t j{0}; j < 3; ++j) {
      delta[j] = narrow16(delta[j] + (narrow16((body[2][j] >> shift) - (body[1][j] >> 5) - body[0][j]) >> 2));
    }
    int const decay{std::min(4, distance(delta) >> 10) + 5};
    for(auto &x : delta) {
      x = narrow16(x >> decay);
    }
  } else {
    for(size_t j{0}; j < 3; ++j) {
      delta[j] = narrow16(delta[j] + (narrow16((body[2][j] >> 2) - (body[1][j] >> 4) - (body[0][j] >> 2) - (body[0][j] >> 1) + body[2][j]) >> 4));
    }
    vector3s local;
    for(size_t j{0}; j < 3; ++j) {
      local[j] = narrow16(dot14(body[j], delta));
    }
    if(local[2] < 961) {
      int const decay{std::min(4, distance(local) >> 10) + 5};
      for(auto &x : local) {
        x = narrow16(x >> decay);
      }
    } else {
      local = {-16, 0, narrow16(local[0] > 1600 ? local[2] >> 6 : 0)};
    }
    for(size_t j{0}; j < 3; ++j) {
      int64_t sum{0};
      for(size_t k{0}; k < 3; ++k) {
        sum += int64_t{body[k][j]} * local[k];
      }
      delta[j] = narrow16(narrow32(sum) >> 14);
    }
  }
  int32_t const height{e.get(get<uint32_t>(0xfb) + 0x3b)};
  if(get(0x29) < e.get(leader + 0x29) && get(0x29) < terrain.height_bound(our_position, true) + 3200) {
    if(!(get<uint8_t>(0x17b) & 4)) {
      delta[1] = narrow16((int64_t{e.get(leader + 0x29)} - get(0x29)) >> 2);
    }
    delta[1] = std::min<int16_t>(10, delta[1]);
    if(get(0x29) < height - 8) {
      leave(0);
      if(!(get<uint16_t>(0x107) & 1) || get<int16_t>(0x15) < -2844 || !airports.landing_surface(our_position)) { enter_waypoint(15); } else { put(0x29, height); put(0x77, int64_t{height} * 8); enter_waypoint(2); put(0x1d8, 13); actuate(true, 0x17); }
      put<int16_t>(0x97, 0); put<int16_t>(0xff, get<int16_t>(0x101)); put(0x216, get(0x216) | 4); return 0;
    }
  }
  auto ours{vector(0x95)};
  auto const theirs{e.vector(leader + 0x95)};
  vector3s difference;
  vector3s velocity;
  for(size_t j{0}; j < 3; ++j) {
    difference[j] = narrow16(narrow16(theirs[j] - ours[j]) >> 1);
  }
  if(get(0x29) == height) {
    for(size_t j : {0U, 2U}) { if(std::abs(int{difference[j]}) < 2) { difference[j] = 0; ours[j] = theirs[j]; } }
    difference[1] = std::max<int16_t>(0, difference[1]); for(size_t j{0}; j < 3; ++j) { velocity[j] = narrow16(ours[j] + difference[j]); }
  } else { for(size_t j{0}; j < 3; ++j) { velocity[j] = narrow16(ours[j] + (narrow16(difference[j] + delta[j]) >> 2)); } }
  set_vector(0x95, velocity); uint32_t square{0}; for(auto x : velocity) { square += static_cast<uint32_t>(x * x); } put(0x91, narrow16(integer_sqrt(square)));
  if(e.get<int16_t>(leader + 0xef) < get(0x1d0) || e.get<int16_t>(leader + 0xeb) > 1365 || e.get<int16_t>(leader + 0xeb) < -682) { put(0x1e4, 4); put(0x1ec, 0); } else { put<int16_t>(0xef, e.get<int16_t>(leader + 0xef)); if(separation > 24000) { put(0x1e4, 1); } }
  put<uint8_t>(0x17b, get<uint8_t>(0x17b) | 64); return 0;
}

int32_t ai_aircraft::follow_formation(flight::terrain_queries const &terrain, flight::airports const &airports) {
  auto const leader{get<uint32_t>(0x171)};
  auto const enter_current{[&]{ enter_waypoint(e.get<int16_t>(get<uint32_t>(0x103) + static_cast<uint32_t>(get<int16_t>(0xff)) * 18 + 14)); }};
  auto const inherit_waypoint{[&]{
    auto const head{formation_root(e, a)}; put<int16_t>(0xff, e.get<int16_t>(head + 0xff));
    if(e.get<uint32_t>(head) == 0x45e710 && (get<uint8_t>(0x17b) & 32)) { put<int16_t>(0xff, get<int16_t>(0xff) + 1); }
    int32_t const index{get<int16_t>(0xff)}; put<int16_t>(0xff, index < 1 ? 1 : std::min(index, get<int16_t>(0x101) - 1));
  }};
  auto const inherit_waypoint{[&]{
    auto const head{formation_root(e, a)};
    put<int16_t>(0xff, e.get<int16_t>(head + 0xff));
    if(e.get<uint32_t>(head) == 0x45e710 && (get<uint8_t>(0x17b) & 32)) {
      put<int16_t>(0xff, get<int16_t>(0xff) + 1);
    }
    int32_t const index{get<int16_t>(0xff)};
    put<int16_t>(0xff, index < 1 ? 1 : std::min(index, get<int16_t>(0x101) - 1));
  }};
  if(!leader) {
    put<int16_t>(0xff, get<int16_t>(0x101) - 1);
    enter_current();
    return 0;
  }
  if(get(0x1e4) == 3) {
    return stable_follow(leader, terrain, airports);
  }
  if((e.get<uint32_t>(formation_root(e, a) + 0x87) & 0x20000) && e.get<uint32_t>(0x4643f8) > 0x32314d46) {
    put<uint8_t>(0x184, get<uint8_t>(0x184) | 7);
  }
  put<int16_t>(0xf1, e.get<int16_t>(leader + 0xf1));
  int32_t phase{get(0x1e4)};
  if(phase == 1) {
    relative_geometry(leader);
    put(0x1e4, 2);
    phase = 2;
  }
  if(phase == 2) {
    if(get(0x1ac) < 75 && get(0x1b8) > 15825 && get(0x1b4) > 15395) {
      put(0x1e4, 3);
      return 0;
    }
    put<int16_t>(0xed, get<int16_t>(0xed) - (get<int16_t>(0xed) >> 4));
    select_tactic(leader, terrain);
    execute_tactic(leader, terrain);
    return 0;
  }
  if(phase == 4) {
    actuate(false, 65535);
    put(0x198, 96);
    put(0x194, 0);
    put(0x1e0, 1);
    put<uint8_t>(0x17b, get<uint8_t>(0x17b) & ~64U);
    put(0x1e4, 5);
    phase = 5;
  }
  if(phase == 5) {
    if(get(0x198)) {
      select_tactic(leader, terrain);
      execute_tactic(leader, terrain);
      return 0;
    }
    auto const flags{get<uint16_t>(0x17b)};
    if(flags & 16) {
      put<uint8_t>(0x17b, get<uint8_t>(0x17b) & 0xe5); inherit_waypoint(); auto const target{get<uint32_t>(0x24a)};
      if(!target) { leave(0); enter_current(); return 0; } leave(e.get<int16_t>(target + 0x10));
      if(e.get<uint32_t>(target + 0x87) & 0x1000) { put(0x242, 3); put(0x1e4, 2); } else { put(0x242, 7); put(0x1e4, 3); put(0x236, 1); }
    } else if(!(flags & 8)) { put(0x1e4, 2); } else {
      put<uint16_t>(0x17b, flags & 0xfff5); auto const next{formation_follower(e, a)}; inherit_waypoint(); enter_current();
      if(next && (e.get<uint8_t>(next + 0x17b) & 2)) {
        e.reference(next + 0x171, leader);
        e.reference(a + 0x171, formation_tail(e, a));
        e.put<int16_t>(formation_root(e, a) + 0x177, get<int16_t>(0x10));
      }
    }
  }
  return 0;
}

} // namespace flanker::simulation::detail
