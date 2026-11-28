#include <algorithm>
#include "ai_aircraft.h"
#include "flight/actuators.h"
#include "simulation/detail/formation.h"

namespace flanker::simulation::detail {
namespace {
vector3s unit_direction(vector3i const &v) {
  uint64_t maximum{0};
  for(auto x : v) {
    maximum = std::max(maximum, static_cast<uint64_t>(std::abs(int64_t{x})));
  }
  int const shift{maximum ? static_cast<int>(std::bit_width(maximum)) - 14 : 0};
  vector3s out;
  for(size_t i{0}; i < 3; ++i) {
    out[i] = narrow16(shift >= 0 ? v[i] >> shift : shift_left(v[i], static_cast<unsigned>(-shift)));
  }
  return normalise14(out).first;
}
vector3i difference(vector3i const &a, vector3i const &b) {
  return {narrow32(int64_t{a[0]} - b[0]), narrow32(int64_t{a[1]} - b[1]), narrow32(int64_t{a[2]} - b[2])};
}
}

void ai_aircraft::note_player_member(uint32_t const p) {
  if((e.get<uint8_t>(p + 0x17b) & 1) && formation_root(e, p) == 0x481d50) {
    player_wingman(e.get<uint8_t>(p + 0xea) + 1);
  }
}

bool reserve_runway(world_state &e, uint32_t const approach, int32_t const duration) {
  auto const airport{e.get<uint32_t>(approach + 0x18)};
  int32_t const tick{e.get(0x462b70)};
  if(narrow32(int64_t{tick} - e.get(airport + 6)) < 0) {
    return false;
  }
  auto const threshold{e.vector<int32_t>(approach + 0x56)};
  auto cursor{e.get<uint32_t>(0x482450)};
  for(size_t n{0}; cursor; ++n) {
    if(n > 65536) {
      throw format_error{"cyclic aircraft list during runway reservation"};
    }
    auto const other{e.next_actor(cursor, 0x1000)};
    if(!other) {
      break;
    }
    if(e.get(other + 0x29) < 960 && approximate_distance(difference(e.vector<int32_t>(other + 0x25), threshold)) < 32000) {
      return false;
    }
  }
  e.put(airport + 6, int64_t{tick} + duration);
  return true;
}

void ai_aircraft::actuate(bool const set, uint16_t const mask) {
  actuate(set ? flight::actuator_change::set : flight::actuator_change::clear, mask);
}

void ai_aircraft::actuate(flight::actuator_change const operation, uint16_t const mask) {
  flight::actuator_values limits;
  flight::actuators state{get<uint16_t>(0x107), get<uint16_t>(0x109), get(0x10b), {}};
  for(uint32_t i{0}; i < limits.size(); ++i) {
    limits[i] = e.get<int16_t>(0x465948 + i * 2);
    state.values[i] = get<int16_t>(0x10f + i * 2);
  }
  state.change(operation, mask, e.get(0x462b70), limits);
  put<uint16_t>(0x107, state.desired);
  put<uint16_t>(0x109, state.changing);
  put(0x10b, state.tick);
  for(uint32_t i{0}; i < limits.size(); ++i) {
    put<int16_t>(0x10f + i * 2, state.values[i]);
  }
}

int32_t ai_aircraft::takeoff() {
  auto const definition{get<uint32_t>(0xfb)};
  int32_t const limit{get<int16_t>(0x177) ? 2845 : e.get<int16_t>(definition + 0x1b)};
  int32_t const phase{get(0x1d8)};
  if(phase == 1) {
    put(0x1c8, 240);
    put(0x1f0, e.get(definition + 0x2b));
    actuate(true, 0x12);
    if(e.get(definition + 4) & 32) {
      put(0x216, get(0x216) | 8);
      actuate(true, 32);
      put(0x1c8, get(0x1c8) + 40);
    }
    put(0x1d8, 2);
  } else if(phase == 2) {
    if(get(0x91) >= e.get(definition + 0x23)) {
      put(0x1f0, e.get(definition + 0x37));
      put(0x1d8, 3);
    } else if(e.get(definition + 0x23) - get(0x91) < 30) {
      put(0x1f4, e.get(definition + 0x33));
    }
  } else if(phase == 3 || phase == 4) {
    altitude(16000, limit);
    if(get(0x29) > (phase == 3 ? 800 : 3840)) {
      actuate(false, phase == 3 ? 1 : 0x12);
      put(0x1d8, phase + 1);
    }
  } else if(phase == 5 && altitude(16000, limit)) {
    actuate(false, 32);
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~8U);
    actuate(false, 32);
    if(e.early_aircraft_motion()) {
      // Both demo spawners already linked every formation member on the runway (DOS 0x32eac).
      if(!get<uint32_t>(0x171)) {
        return -1;
      }
      enter_waypoint(9);
      return 0;
    }
    auto const other{get<int16_t>(0x175) ? e.find(get<int16_t>(0x175)) : 0};
    if(!other || e.get(other + 0x29) == e.get(e.get<uint32_t>(other + 0xfb) + 0x3b)) {
      return -1;
    }
    auto const head{formation_root(e, other)};
    e.put<int16_t>(head + 0x177, get<int16_t>(0x177) ? get<int16_t>(0x177) : get<int16_t>(0x10));
    if(get<int16_t>(0x177)) {
      put<int16_t>(0x177, 0);
    }
    e.put<uint8_t>(head + 0x17b, e.get<uint8_t>(head + 0x17b) | 1);
    e.reference(a + 0x171, other);
    note_player_member(a);
    if(get<int16_t>(0x10) != e.get<int16_t>(head + 0x177)) {
      note_player_member(e.find(e.get<int16_t>(head + 0x177)));
    }
    enter_waypoint(9);
  }
  return 0;
}

void ai_aircraft::landing_alignment() {
  auto const p{get<uint32_t>(0x1a8)};
  auto const definition{get<uint32_t>(0xfb)};
  auto delta{difference(e.vector<int32_t>(a + 0x25), e.vector<int32_t>(p + 0x56))};
  delta[1] = 0;
  if(e.get(definition + 4) & 256) {
    auto const axis{e.vector(p + 0x62)};
    delta[0] = narrow32(int64_t{delta[0]} - narrow16((axis[0] >> 2) + (axis[2] >> 5)));
    delta[2] = narrow32(int64_t{delta[2]} - narrow16((axis[2] >> 2) - (axis[0] >> 5)));
  }
  auto const v{unit_direction(delta)};
  int32_t length{narrow32(int64_t{approximate_distance(delta)} + 640)};
  if(narrow16(dot14(v, vector(0x13))) > 0) {
    length = narrow32(-int64_t{length});
  }
  put(0x212, length);
  auto const side{e.vector(p + 0x68)};
  int32_t const lateral{std::clamp(narrow32(int64_t{length} * dot14(side, v) >> 14) >> 1, -16000, 16000)};
  int16_t const speed{narrow16(narrow16(get(0x91)) * 16)};
  int32_t const damping{narrow32(static_cast<uint32_t>(narrow32(int64_t{speed} * dot14(vector(0x13), side))) & 0xffffcfffU) >> 12};
  int32_t const demand{std::clamp(-(lateral + std::clamp(damping, -19200, 19200)), -14188, 14188)};
  auto up{normalise14({get<int16_t>(0x1f), 0, get<int16_t>(0x23)}).first};
  for(auto &x : up) {
    x = narrow16(x * demand >> 14);
  }
  up[1] = 16384;
  set_vector(0x1c2, normalise14(up).first);
  bank_to_up();
  auto forward{vector(0x13)};
  auto const body_up{vector(0x19)};
  for(size_t j : {0U, 2U}) {
    forward[j] = narrow16(forward[j] + (body_up[j] * 153 >> 14));
  }
  set_vector(0x13, forward);
  auto fine{e.vector<int32_t>(a + 0x4f)};
  auto fine_up{e.vector<int32_t>(a + 0x5b)};
  fine_up[1] = 0;
  for(size_t i{0}; i < 3; ++i) {
    fine[i] = narrow32(int64_t{fine[i]} + (int64_t{fine_up[i]} * 1224 >> 17));
  }
  e.set_vector(a + 0x4f, fine);
  if(e.get<uint32_t>(0x4643f8) > 0x32314d46) {
    e.set_basis(a + 0x13, orthonormalise14(e.basis(a + 0x13)));
  }
  int32_t const height_error{narrow32(int64_t{narrow32(int64_t{length} * 3) >> 6} - get(0x29))};
  put<int16_t>(0x97, get<int16_t>(0x97) + std::clamp(height_error >> 3, -24, 20));
  if(get(0x1ec) < 1) {
    put(0x1c8, int64_t{e.get(definition + 0x27)} + (length >> 12));
  }
}

int32_t ai_aircraft::land(flight::terrain_queries const &terrain) {
  int32_t phase{get(0x1d8)};
  auto const definition{get<uint32_t>(0xfb)};
  if(phase < 8) {
    put(0x216, get(0x216) | 64);
  }
  put(0x1f4, (800 - get<int16_t>(0xef)) >> 2);
  if(phase == 1) {
    if(!get<uint32_t>(0x1a8)) {
      put<uint32_t>(0x1a8, approach_for());
    }
    put(0x1c8, 300);
    put(0x1d8, 2);
    phase = 2;
  }
  auto const p{get<uint32_t>(0x1a8)};
  if(phase == 2 || phase == 5 || phase == 7) {
    if(toward_waypoint(e.vector<int32_t>(p + (phase == 7 ? 0x2c : 0x1c)))) {
      put(0x1d8, phase + 1);
      if(phase == 2) {
        put(0x202, std::max(32000, terrain.height_bound(e.vector<int32_t>(a + 0x25)) + 4800));
      }
    }
  } else if(phase == 3) {
    if(altitude(get(0x202))) {
      put(0x1d8, (e.get(definition + 4) & 15) > 3 ? 5 : 4);
    }
  } else if(phase == 4) {
    if(get(0x1ec) < 1 && approximate_distance(difference(e.vector<int32_t>(a + 0x25), e.vector<int32_t>(p + 0x1c))) > 480000) {
      put(0x1d8, 5);
    }
  } else if(phase == 6 && get(0x1ec) < 1) {
    auto delta{difference(e.vector<int32_t>(p + 0x1c), e.vector<int32_t>(a + 0x25))};
    delta[1] = 0;
    auto const wanted{unit_direction(delta)};
    set_vector(0x1bc, wanted);
    if(narrow32(int64_t{approximate_distance(delta)} - int64_t{get(0x91)} * 32) < 0 || narrow16(dot14(vector(0x13), wanted)) < 15527) {
      put(0x1c8, 220);
      put(0x1d8, 7);
    } else {
      set_forward(wanted);
    }
    set_level_up();
    correct_basis();
  } else if(phase >= 8 && phase <= 12) {
    if(phase == 12) {
      put(0x1f4, e.get(definition + 0x33));
    }
    landing_alignment();
    int32_t const threshold{phase == 8 ? 480000 : phase == 9 ? 224000 : 64000};
    if(phase <= 10 && get(0x212) < threshold) {
      actuate(true, phase == 8 ? 0x12 : phase == 9 ? 1 : 4);
      put(0x1d8, phase + 1);
    } else if(phase == 11 && get(0x212) < 38400) {
      if(!reserve_runway(e, p, 800)) {
        actuate(false, 1);
        put(0x1c8, 300);
        put(0x1d8, 17);
        put(0x202, terrain.height_bound(e.vector<int32_t>(a + 0x25)) + 9600);
      } else {
        put(0x1d8, 12);
      }
      put(0x216, get(0x216) | 4);
    } else if(phase == 12) {
      int32_t const ground{e.get(definition + 0x3b)};
      if(get(0x29) > ground) {
        return 0;
      }
      put<int16_t>(0x97, 0);
      put(0x29, ground);
      put(0x77, shift_left(ground, 3));
      put(0x1d8, 13);
      phase = 13;
    }
  }
  if(phase == 13) {
    put(0x1f4, 0);
    put(0x1c8, 0);
    put(0x1f0, e.get(definition + 0x2f));
    actuate(true, 8);
    set_level_up();
    put<int16_t>(0x15, 0);
    set_forward(vector(0x13));
    correct_basis();
    set_vector(0xf3, {0, 0, 0});
    group_event(13, 0);
    put(0x1d8, 14);
    phase = 14;
  }
  if(phase == 14) {
    put(0x1f4, 0);
    if(get(0x91) < 40) {
      if(e.get(definition + 4) & 128) {
        actuate(false, 8);
        drop_brake_parachute();
      }
      put(0x1d8, 15);
    }
  } else if(phase == 15) {
    put(0x1f4, 0);
    if(get(0x91) == 0) {
      actuate(false, 0x16);
      put(0x198, 80);
      put(0x1d8, 16);
    }
  } else if(phase == 16) {
    put(0x1f4, 0);
    if(get(0x198) < 0) {
      group_complete();
      return 1;
    }
  } else if(phase == 17) {
    if(altitude(get(0x202))) {
      group_event(9, 0);
      enter_waypoint(2);
    }
  }
  return 0;
}

} // namespace flanker::simulation::detail
