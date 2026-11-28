#include <algorithm>
#include <cstdlib>
#include "ai_aircraft.h"
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation::detail {

int32_t ai_aircraft::relative_geometry(uint32_t const target) {
  auto delta{ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(a + 0x25))};
  put(0x1fe, approximate_distance(delta));
  if(get(0x242) == 4) {
    auto const basis{e.basis(target + 0x13)};
    for(size_t i{0}; i < 3; ++i) {
      delta[i] = narrow32(int64_t{delta[i]} + (narrow16(basis[2][i] - (basis[1][i] >> 2) - basis[0][i]) >> 3));
    }
  }
  auto const direction{ai_direction(delta)};
  put(0x1b4, dot14(direction, vector(0x13)));
  put(0x1b8, dot14(direction, flight_basis(target)[0]));
  put(0x1ac, (get(0x1fe) >> 8) + 1);
  auto relative{e.vector(target + 0x95)};
  auto const ours{vector(0x95)};
  for(size_t i{0}; i < 3; ++i) {
    relative[i] = narrow16(relative[i] - ours[i]);
  }
  put(0x1b0, dot14(relative, direction));
  return delta[1] >> 8;
}

void ai_aircraft::target_geometry(uint32_t const target) {
  auto const delta{ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(a + 0x25))};
  auto const [direction, length]{ai_unit(delta)};
  put(0x1fe, length);
  put(0x1b4, dot14(direction, vector(0x13)));
  put(0x1ac, length >> 8);
  auto relative{e.vector(target + 0x95)};
  auto const ours{vector(0x95)};
  for(size_t i{0}; i < 3; ++i) {
    relative[i] = narrow16(relative[i] - ours[i]);
  }
  put(0x1b0, dot14(relative, direction));
}

int32_t ai_aircraft::steer_tactic(uint32_t const target, flight::terrain_queries const &terrain) {
  int32_t const phase{get(0x1e0)};
  if(get(0x194) < 1) {
    auto delta{ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(a + 0x25))};
    put(0x194, 16);
    if(get(0x242) == 4 && phase != 1) {
      auto const basis{e.basis(target + 0x13)};
      for(size_t i{0}; i < 3; ++i) {
        delta[i] = narrow32(int64_t{delta[i]} + (narrow16(basis[2][i] - (basis[1][i] >> 2) - basis[0][i]) >> 3));
      }
    }
    int32_t const distance{std::max<int32_t>(0, narrow16(get(0x1ac) - 500))};
    int32_t extra{distance * 32};
    if(!e.early_aircraft_motion()) {
      int32_t const scale{(e.get<uint32_t>(target + 0x87) & 0x1000) ? 32 : 8};
      extra = std::min(64000, distance * scale);
    }
    delta[1] = std::min(128000, narrow32(int64_t{delta[1]} + extra));
    if(phase == 4) {
      auto const offsets{e.vector(target + (e.get(target + 0x91) < 101 ? 0x13 : 0x95))};
      for(size_t i{0}; i < 3; ++i) {
        delta[i] = narrow32(int64_t{delta[i]} - offsets[i] * (e.get(target + 0x91) < 101 ? 1 : 128));
      }
    } else if(phase == 8) {
      delta[1] = narrow32(int64_t{delta[1]} - 96000);
    } else if(phase == 9) {
      delta[1] = 320000;
    } else if(phase == 10) {
      delta[0] = narrow32(-int64_t{delta[0]});
    } else if(phase >= 14 && phase <= 19) {
      delta[1] = 0;
      auto const v{ai_direction(delta)};
      vector3s away;
      for(size_t i{0}; i < 3; ++i) {
        away[i] = narrow16(-v[i]);
      }
      vector3s side{away[2], 0, v[0]};
      if(phase == 17 || phase == 19 || ((phase == 14 || phase == 15) && dot14(side, vector(0x13)) < 0)) {
        for(auto &x : side) {
          x = narrow16(-x);
        }
      }
      for(size_t i{0}; i < 3; ++i) {
        delta[i] = phase == 15 ? side[i] : away[i] + 2 * side[i];
      }
      delta[1] = phase == 16 || phase == 17 ? 0 : 8192;
    } else if(phase == 11 || phase == 21) {
      if(phase == 21) {
        delta[0] = narrow32(-int64_t{delta[0]});
        delta[1] = narrow32(-int64_t{delta[1]});
      }
      delta[2] = narrow32(-int64_t{delta[2]});
    }
    auto wanted{ai_direction(delta)};
    set_vector(0x1bc, wanted);
    if(phase < 4) {
      put(0x194, 80);
      if(phase == 1) {
        wanted = normalise14({narrow16(-wanted[0]), 0, narrow16(-wanted[2])}).first;
        set_vector(0x1bc, wanted);
        set_vector(0x1c2, wanted);
      } else if(phase == 2) {
        for(auto &x : wanted) {
          x = narrow16(-x);
        }
        set_vector(0x1c2, wanted);
      } else if(phase == 3) {
        set_vector(0x1c2, cross14(wanted, vector(0x13)));
      }
    } else {
      set_vector(0x1c2, wanted);
    }
  }
  auto const wanted{vector(0x1bc)};
  if(phase >= 14 && phase <= 21) {
    if(narrow16(dot14(wanted, vector(0x13))) > 16320) {
      put(0x198, 0);
    }
    put<int16_t>(0x1fc, get(0x1cc));
  } else if(phase == 1 || (phase >= 5 && phase <= 7)) {
    int16_t const alignment{narrow16(dot14(wanted, vector(0x13)))};
    if(alignment > 16321) {
      auto up{e.vector(target + 0x95)};
      auto const ours{vector(0x95)};
      for(size_t i{0}; i < 3; ++i) {
        up[i] = narrow16(up[i] - ours[i]);
      }
      if(e.get<uint32_t>(target + 0x87) & 0x10000) {
        auto velocity{e.vector(target + 0x95)};
        for(auto &x : velocity) {
          x = narrow16(x * 8);
        }
        auto const adjustment{cross14(velocity, {0, e.get<int16_t>(target + 0xf5), e.get<int16_t>(target + 0xf7)})};
        for(size_t i{0}; i < 3; ++i) {
          up[i] = narrow16(up[i] + adjustment[i]);
        }
      }
      set_vector(0x1c2, up);
      auto const change{cross14(wanted, up)};
      uint32_t square{0};
      for(auto x : change) {
        square += static_cast<uint32_t>(x * x);
      }
      int16_t const length{narrow16(integer_sqrt(square))};
      int16_t const rate{narrow16(divide(length * 64, get(0x1ac)))};
      if(rate < 72) {
        set_vector(0x1c2, {0, 16384, 0});
      } else {
        put<int16_t>(0x1fc, rate >> 1);
      }
    }
    int32_t const pitch{angle_atan2(narrow16(dot14(wanted, vector(0x19))), alignment, angles)};
    int32_t const yaw{angle_atan2(-narrow16(dot14(wanted, vector(0x1f))), alignment, angles)};
    put<int16_t>(0x1fc, get<int16_t>(0x1fc) + pitch * 4);
    put<int16_t>(0x1fa, get<int16_t>(0x1fa) + yaw * 4);
  } else {
    put<int16_t>(0x1fc, get(0x1cc));
  }
  if((get(0x194) & 7) == 0) {
    if(phase == 1 || phase == 7) {
      put<int16_t>(0x1c4, -get<int16_t>(0x15));
    } else if(phase >= 3) {
      auto const definition{get<uint32_t>(0xfb)};
      int16_t const limit{std::min(narrow16((narrow16(e.get(definition + 0x3f)) - narrow16(get(0x29) >> 8)) * 8), narrow16((narrow16(e.get(definition + 0x37)) - 4) * 2048))};
      if(limit < get<int16_t>(0x15)) {
        vector3s up{narrow16(-get<int16_t>(0x17)), 0, get<int16_t>(0x13)};
        if(narrow16(dot14(up, vector(0x1bc))) < 0) {
          for(auto &x : up) {
            x = narrow16(-x);
          }
        }
        set_vector(0x1c2, up);
        put<int16_t>(0x15, get<int16_t>(0x15) - 256);
        put(0x53, int64_t{get(0x53)} - 2048);
        correct_basis();
      }
      if(narrow32((static_cast<uint64_t>(e.get(definition + 0x3f)) * 192) & 0xffffff00) <= get(0x29)) {
        if(get<int16_t>(0x1c4) > -get<int16_t>(0x15)) {
          put<int16_t>(0x1c4, -get<int16_t>(0x15));
        }
      } else {
        int32_t const height{narrow32(int64_t{terrain.height_bound(e.vector<int32_t>(a + 0x25), true)} - get(0x29) + 9600)};
        if(height > 0) {
          put<int16_t>(0x1c4, height);
        }
      }
    }
  }
  set_vector(0x1c2, normalise14(vector(0x1c2)).first);
  bank_to_up();
  return 0;
}

int32_t ai_aircraft::pull_up_needed(int32_t const ground) {
  int16_t radius{narrow16(divide(shift_left(get(0x91), 10), get(0x1cc)))};
  radius = narrow16(radius + (radius >> 2));
  int16_t const forward_y{get<int16_t>(0x15)};
  int16_t const projected{narrow16(narrow16(16384 - (forward_y * forward_y >> 14)) * radius >> 14)};
  int16_t const drop{narrow16((radius - int32_t{integer_sqrt(static_cast<uint32_t>(projected * radius))}) >> 1)};
  int16_t const bank{narrow16(std::abs(angle_atan2(-get<int16_t>(0x21), get<int16_t>(0x1b), angles)))};
  int16_t const roll_ticks{narrow16(divide(bank * 3, e.get(get<uint32_t>(0xfb) + 0x17) >> 1))};
  int16_t const roll_drop{narrow16(narrow32(-int64_t{roll_ticks} * get<int16_t>(0x97)) >> 5)};
  if(narrow16(narrow32(int64_t{get(0x29)} - ground) >> 5) < roll_drop + drop + 100) {
    set_vector(0x1bc, normalise14({get<int16_t>(0x13), 0, get<int16_t>(0x17)}).first);
    return 12;
  }
  return 0;
}

int32_t ai_aircraft::pull_up(flight::terrain_queries const &terrain) {
  switch(get(0x1e8)) {
  case 1:
    if(level_attitude()) {
      put(0x1e8, 2);
    }
    break;
  case 2:
    set_vector(0x1c2, normalise14({get<int16_t>(0x13), 16384, get<int16_t>(0x17)}).first);
    bank_to_up();
    put<int16_t>(0x1fc, get(0x1cc));
    if(get<int16_t>(0x15) > e.get(get<uint32_t>(0xfb) + 0x1b)) {
      if(get(0x242) == 3 || get(0x242) == 4) {
        put(0x1e8, 1);
        return 1;
      }
      put(0x1e8, 3);
    }
    break;
  case 3:
    if(get(0x29) > terrain.height_bound(e.vector<int32_t>(a + 0x25), true) + 80000) {
      put(0x1e8, 4);
    }
    break;
  case 4:
    if(level_attitude()) {
      put(0x1e8, 1);
      return 1;
    }
    break;
  default:
    break;
  }
  return 0;
}

int32_t ai_aircraft::execute_tactic(uint32_t const target, flight::terrain_queries const &terrain) {
  put(0x216, get(0x216) | 32);
  int32_t const phase{get(0x1e0)};
  if(phase == 12 || phase == 13) {
    put(0x198, int64_t{get(0x198)} + 1);
    if(phase == 12 ? pull_up(terrain) : level_attitude()) {
      put(0x198, 0);
    }
  } else if(phase) {
    steer_tactic(target, terrain);
    if(!(get(0x216) & 128) && (e.get(0x462b70) & 1) && get<int16_t>(0x15) < 0) {
      int32_t const ground{(get(0x216) & 512) ? 0 : terrain.height_bound(e.vector<int32_t>(a + 0x25), true)};
      if(int64_t{get(0x29)} - ground < 112000 && pull_up_needed(ground)) {
        put<uint32_t>(0x216, get<uint32_t>(0x216) & ~8U);
        actuate(false, 32);
        put(0x1e0, 12);
        put(0x198, 16);
        put(0x1c8, e.get(get<uint32_t>(0xfb) + 0x4b));
      }
    }
  }
  return get(0x198) == 0;
}

void ai_aircraft::select_tactic(uint32_t const target, flight::terrain_queries const &terrain) {
  auto const definition{get<uint32_t>(0xfb)};
  auto const ground{[&]{return terrain.height_bound(e.vector<int32_t>(a + 0x25), true);}};
  if(e.get<uint32_t>(target + 0x87) & 0x800) {
    target_geometry(target);
    if(get(0x198) > 0) {
      return;
    }
    int32_t const height{get(0x29)};
    put(0x198, 32);
    put(0x194, 0);
    put(0x1e0, 0);
    put(0x1c8, int64_t{e.get(definition + 0x4b)} + narrow16(height >> 12));
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~512U);
    auto const weapon{get<uint32_t>(0x11f)};
    if(e.early_aircraft_motion()) {
      // At 0x36d08 the demo checks the height of the current terrain cell.
      if(height < ground() + 9600) {
        put(0x1e0, 12);
        return;
      }
    } else if(weapon && (e.get<uint32_t>(weapon + 1) & 0x300) && height < ground() + 8000) {
      if(get(0x1b4) < 11586 || height < 4801 || !line_of_sight(target, a)) {
        put(0x1e0, 12);
        return;
      }
      put(0x1e0, 6);
      put(0x216, get(0x216) | 512);
      return;
    }
    if(get(0x1b4) < 11585) {
      put(0x1e0, get(0x1ac) > 1000 ? 7 : get<int16_t>(0x1b) == 16384 ? 0 : 13);
      return;
    }
    put(0x1e0, 6);
    if(!e.early_aircraft_motion() && ground() && line_of_sight(target, a)) {
      put(0x216, get(0x216) | 512);
    }
    return;
  }
  int32_t const height_difference{relative_geometry(target)};
  auto const target_forward{flight_basis(target)[0]};
  int32_t const alignment{dot14(flight_basis(a)[0], target_forward)};
  int32_t const scale{get(0x1cc) < 154 ? 16384 : narrow16(divide(0x264000, get(0x1cc)))};
  if(get(0x198) < 1) {
    put(0x1e0, 0);
    put(0x194, 0);
    if(get<int16_t>(0xf1) < 3686 && get<int16_t>(0xeb) >= 318) {
      if(get<int16_t>(0xeb) >= 410) {
        actuate(true, 18);
      }
    } else {
      actuate(false, 18);
    }
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~8U);
    actuate(false, 32);
    actuate(false, 4);
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~128U);
    int32_t const length{get(0x1ac)};
    int32_t const ours{get(0x1b4)};
    int32_t const theirs{get(0x1b8)};
    if(length >= 1876) {
      put(0x1e0, 6);
      put(0x1c8, get(0x1d4));
    } else if(ours < 14189 || (length < 751 && theirs < 14189)) {
      int16_t const lower{narrow16(narrow16(get(0x29) >> 12) - 20 + e.get<int16_t>(definition + 0x4b))};
      int16_t const upper{narrow16(lower + 20)};
      if(get(0x91) < lower) {
        if(e.get(definition + 4) & 32) {
          put(0x216, get(0x216) | 8);
          actuate(true, 32);
        }
      } else if(get(0x91) < upper) {
        put<uint32_t>(0x216, get<uint32_t>(0x216) & ~8U);
        actuate(false, 32);
      }
      put(0x1c8, int64_t{upper} + shift_left(12, get<uint8_t>(0x188) & 31));
    } else if(length < 751) {
      if(length < 250) {
        put(0x216, get(0x216) | 128);
      }
      int32_t const extra{std::min(400, int{narrow16(divide(narrow32(int64_t{length} * 2 - 90), 3))})};
      put(0x1c8, int64_t{extra} + get(0x91) + get(0x1b0));
    } else {
      put(0x1c8, int64_t{e.get(definition + 0x4b)} + 400);
    }
    put(0x1c8, std::min(get(0x1c8), get(0x1d4)));
    if(int64_t{get(0x1c8)} > int64_t{get(0x91)} + 60) {
      if(e.get(definition + 4) & 32) {
        put(0x216, get(0x216) | 8);
        actuate(true, 32);
      }
    } else if(int64_t{get(0x1c8)} < int64_t{get(0x91)} - 60) {
      actuate(true, 4);
    }
    put(0x198, 32);
    if(get(0x242) != 4) {
      put(0x198, get(0x18c));
      if(theirs < -8192 && e.get(target + 0x91) > 40) {
        if(ours > 8192) {
          if(get(0x22e) < 1 && length < narrow16((narrow16(156 - get(0x1b0)) >> 2) * scale >> 14) && narrow16(alignment) > - 15826) {
            put(0x1e0, narrow16(std::abs(int{target_forward[2]})) < narrow16(std::abs(int{target_forward[0]})) ? 11 : 10);
          }
        } else if(std::abs(int64_t{ours}) < 8192 && narrow16(std::abs(int{narrow16(height_difference)})) < 62 && length < 250 && get(0x29) > ground() + 64000) {
          put(0x1e0, 8);
        }
      }
    }
    if(get(0x1e0) == 0) {
      if(ours < -8192 && theirs < -8192) {
        if(length < 751) {
          put(0x1e0, 3);
          if(ours < -15825) {
            put(0x194, 80);
            put(0x198, 80);
          }
        } else {
          put(0x1e0, 6);
        }
      } else if(ours < 11586 || theirs < 1) {
        if(ours < 1 || (ours >> 1) <= theirs) {
          put(0x1e0, theirs < (ours >> 1) || length <= narrow16(scale * 125 >> 14) || theirs < 8193 ? 4 : 5);
        } else {
          put(0x1e0, 5);
        }
      } else {
        put(0x1e0, 6);
      }
    }
    int32_t const phase{get(0x1e0)};
    if(phase == 8 || phase == 10 || phase == 11) {
      put(0x198, int64_t{get(0x18c)} + 112);
    } else if(phase == 9) {
      put(0x198, 64);
    }
  }
  if(get(0x242) != 4 && get(0x1e0) != 2 && get(0x1e0) != 12 && get(0x1b4) > 0) {
    int32_t const threshold{std::max(25, int{narrow16((16384 - (narrow16(alignment) >> 2)) * (scale * 62 >> 14) >> 14)})};
    if(get(0x1ac) < narrow16(threshold - narrow16(get(0x1b0) >> 4))) {
      put(0x1e0, 2);
      put(0x194, 0);
      put(0x22e, 0);
      put(0x22a, 0);
      put(0x226, 0);
      put(0x198, int64_t{get(0x18c)} + 32);
    }
  }
}

} // namespace flanker::simulation::detail
