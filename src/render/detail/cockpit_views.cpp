#include "cockpit_views.h"
#include "render/actor_animation.h"
#include <algorithm>
#include <bit>

namespace flanker::detail {
namespace {
vector3i difference(vector3i const &a, vector3i const &b) {
  vector3i result;
  for(size_t i{0}; i < 3; ++i) {
    result[i] = narrow32(int64_t{a[i]} - b[i]);
  }
  return result;
}
vector3s shorten(vector3i const &v, bool const up = true) {
  uint32_t maximum{0};
  for(auto x : v) {
    maximum = std::max(maximum, static_cast<uint32_t>(std::abs(int64_t{x})));
  }
  int shift{maximum ? static_cast<int>(std::bit_width(maximum)) - 14 : 0};
  if(!up) {
    shift = std::max(0, shift);
  }
  vector3s result;
  for(size_t i{0}; i < 3; ++i) {
    result[i] = narrow16(shift >= 0 ? v[i] >> shift : shift_left(v[i], static_cast<unsigned>(-shift)));
  }
  return result;
}
}

basis3s cockpit_view_basis(basis3s const &aircraft, int const yaw, int const pitch, sine_table const &sines) {
  basis3s view{aircraft[2], {}, aircraft[0]};
  for(size_t i{0}; i < 3; ++i) {
    view[1][i] = narrow16(-aircraft[1][i]);
  }
  rotate(view, 1, yaw, sines);
  rotate(view, 0, pitch, sines);
  return view;
}

cockpit_views::cockpit_views(address_space &state, sine_table const &sines, bool const october)
  : e{state},
    sines{sines},
    october{october} {
  // 0x462658 is the original quarter-circle arctangent table.
  for(uint32_t i{0}; i < atans.size(); ++i) {
    atans[i] = e.get<uint16_t>(0x462658 + i * 2);
  }
  reference = [this](uint32_t slot, uint32_t value){
    auto const old{e.get<uint32_t>(slot)};
    if(value) {
      e.put(value + 4, int64_t{e.get(value + 4)} + 1);
    }
    if(old) {
      e.put(old + 4, int64_t{e.get(old + 4)} - 1);
    }
    e.put<uint32_t>(slot, value);
  };
}

// October SU27.EXE 0x407555 selects the nearest visible aircraft in the
// pilot's current view. Derive the gaze from the mission pose so seeking and
// rendering between ticks see the same aircraft.
uint32_t cockpit_views::nearest_aircraft(uint32_t const actor) const {
  auto const gaze{cockpit_view_basis(e.basis(actor + 0x13), e.get<int16_t>(0x4631a8), e.get<int16_t>(0x4631ac), sines)[2]};
  auto const position{e.vector<int32_t>(actor + 0x25)};
  uint32_t nearest{};
  int limit{288000};
  size_t visited{};
  for(auto p{e.get<uint32_t>(0x482450)}; p; p = e.get<uint32_t>(p + 8)) {
    if(++visited > 65536) throw format_error{"cyclic cockpit target list"};
    if(actor_class(e, p) != 0x3006 || !(e.get<uint8_t>(p + 0x87) & 8)) continue;
    auto const delta{difference(e.vector<int32_t>(p + 0x25), position)};
    auto const range{approximate_distance(delta)};
    if(range < limit && dot14(gaze, normalise14(shorten(delta, false)).first) > 14188) {
      limit = range;
      nearest = p;
    }
  }
  return nearest;
}

void cockpit_views::select(int const key) {
  auto const h{[&](uint32_t p){return int{e.get<int16_t>(p)};}};
  auto const u{[&](uint32_t p){return e.get<uint32_t>(p);}};
  int flags{e.get<uint8_t>(0x4631b4)};
  int x{h(0x4631a0)};
  int y{h(0x4631a4)};
  int height{1000};
  if(key == 1) {
    reference(0x481420, 0);
    flags &= 248;
  } else if(key == 0x37) {
    auto const actor{u(0x51ae7c)};
    // A delayed-launch replay can contain target-view keys before there is a
    // followed aircraft. There is no cockpit position to select a target from.
    if(!actor) {
      return;
    }
    auto const position{e.vector<int32_t>(actor + (october ? 0x25 : 0x43))};
    int const mode{e.get(0x481d2c)};
    int const nav{e.get(0x481d28)};
    if(october && (flags & 7)) {
      reference(0x481420, 0);
      flags &= ~7;
    } else if(mode == 0 && (nav == 2 || nav == 3)) {
      auto const airport{nearest_airport(position)};
      if(airport && approximate_distance(difference(e.vector<int32_t>(airport + 10), position)) < 480000) {
        e.put<uint32_t>(0x48231c, airport + 10);
        flags |= 2;
      }
    } else if(october) {
      auto target{u(0x481420)};
      if(!target) {
        target = nearest_aircraft(actor);
        reference(0x481420, target);
      }
      if(target) flags |= 1;
    } else if(mode == 3 && (e.get<int8_t>(0x481c55) == 0 || e.get<int8_t>(0x481c55) == 7 || e.get<int8_t>(0x481c55) == 8)) {
      auto basis{e.basis(0x481d81)};
      rotate(basis, 1, -h(0x481c00), sines);
      rotate(basis, 2, h(0x481c02), sines);
      auto const pos{e.vector<int32_t>(0x481d93)};
      e.put(0x482318, e.get(0x482318) | 1);
      if(basis[0][1] < -856) {
        int const span{-divide(int64_t{pos[1]} * 16384, basis[0][1])};
        vector3i const target{narrow32(int64_t{pos[0]} + (int64_t{span} * basis[0][0] >> 14)), 0, narrow32(int64_t{pos[2]} + (int64_t{span} * basis[0][2] >> 14))};
        e.set_vector(0x482320, target);
        if(approximate_distance(difference(pos, target)) < 288000) {
          e.put<uint32_t>(0x48231c, 0x482320);
          flags |= 4;
        }
      }
    } else {
      auto const current{u(0x481420)};
      auto const first{u(0x482450)};
      auto p{current ? u(current + 8) : first};
      bool found{false};
      for(int scan{0}; scan < 2 && !found; ++scan) {
        size_t visited{0};
        while(p) {
          if(++visited > 65536) {
            throw format_error{"cyclic cockpit target list"};
          }
          if((e.get<uint8_t>(p + 0x89) & 1) && (e.get<uint8_t>(p + 0x87) & 8)) {
            auto const delta{difference(e.vector<int32_t>(p + 0x43), position)};
            int const range{approximate_distance(delta)};
            int const limit{h(0x480330 + u(p + 0x7f) * 2) > 1120 ? 384000 : 288000};
            if(range <= 384000 && range <= limit && dot14(e.vector(0x51af7d), normalise14(shorten(delta, false)).first) > 14188) {
              reference(0x481420, p);
              flags |= 1;
              found = true;
              break;
            }
          }
          p = u(p + 8);
        }
        p = first;
      }
    }
  } else if(key == 0x47 || key == 0x49 || key == 0x4b || key == 0x4d || key == 0x4f || key == 0x51) {
    x = narrow16(x + (key == 0x47 || key == 0x4b || key == 0x4f ? -320 : 320));
    y = narrow16(y + (key == 0x47 || key == 0x49 ? 160 : key == 0x4f || key == 0x51 ? -160 : 0));
  } else if(key == 0x48 || key == 0x50) {
    int const delta{key == 0x48 ? 160 : -160};
    if(flags & 7) {
      flags &= 248;
      x = 0;
      y = october ? 160 : delta;
    } else {
      y = narrow16(y + delta);
    }
  } else if(key == 0x4c || key == 0x52 || key == 0x53) {
    flags &= 248;
    x = 0;
    y = key == 0x4c ? 0 : key == 0x52 && october ? -80 : -240;
  } else if(key == 0x74 && !october) {
    flags &= 248;
    reference(0x481420, 0);
  } else if(key != 0) {
    return;
  }
  flags = (flags & 207) | 16;
  int const x_limit{october ? 960 : 1280};
  x = std::clamp(x, -x_limit, x_limit);
  y = std::clamp(y, -240, 780);
  if(!(flags & 7)) {
    int const index{x / 320};
    height = h(0x4631b8 + static_cast<uint32_t>(std::abs(index)) * 2);
    x = index * 320;
    if(y < 0) {
      y = y < -159 ? -240 : x == 0 && y == -80 ? -89 : 0;
    } else {
      y = y / 160 * 160;
    }
  } else {
    x = narrow16(x & 65532);
    y = narrow16(y & 65534);
    uint32_t p{0x4631c8};
    while(h(p + 4) < std::abs(x)) {
      if(p > 0x4631e0) {
        throw format_error{"invalid cockpit view curve"};
      }
      p += 4;
    }
    y = std::max(y, h(p + 2) + divide((std::abs(x) - h(p)) * (h(p + 6) - h(p + 2)), h(p + 4) - h(p)));
  }
  if(!october && std::abs(x) > 959 && y < -219) {
    y = -220;
  }
  e.put<int16_t>(0x4631a0, x);
  e.put<int16_t>(0x4631a4, y);
  e.put<int16_t>(0x463190, -x);
  e.put<int16_t>(0x463192, y);
  height = height + y > 480 || (e.get<uint16_t>(0x463820) & 32768) ? 480 : height + y;
  e.put<int16_t>(0x51aee2, height - 1);
  int const yaw{x * (october ? 4096 : 5461) / x_limit};
  int const pitch{(y - (240 - h(0x48149e))) * 3727 / 780};
  e.put<int16_t>(0x4631a8, yaw);
  e.put<int16_t>(0x4631ac, pitch);
  if(!(flags & 7)) {
    e.put<int16_t>(0x481c04, yaw);
    e.put<int16_t>(0x481c06, pitch);
    if(y < 117) {
      if(std::abs(x) < 321) {
        e.put<int16_t>(0x481c04, 0);
        e.put<int16_t>(0x481c06, 0);
      }
    } else if(y < 233) {
      e.put<int16_t>(0x481c06, pitch + 204);
    }
  }
  flags &= 247;
  int horizontal{std::abs(x) * 100 / 139};
  int vertical{std::abs(y)};
  if(vertical < horizontal) {
    vertical >>= 1;
  } else {
    horizontal >>= 1;
  }
  if(horizontal + vertical > 304 && y > -240) {
    flags |= 8;
  }
  e.put<uint8_t>(0x4631b4, flags);
}

void cockpit_views::follow() {
  int const flags{e.get<uint8_t>(0x4631b4)};
  auto const target{e.get<uint32_t>(0x481420)};
  uint32_t const position_offset{october ? 0x25U : 0x43U};
  auto const pos{target && (e.get<uint8_t>(target + 0x88) & 128) ? target + position_offset : flags & 6 ? e.get<uint32_t>(0x48231c) : 0};
  if(pos) {
    auto const delta{difference(e.vector<int32_t>(pos), e.vector<int32_t>(e.get<uint32_t>(0x51ae7c) + position_offset))};
    auto const short_vector{shorten(delta)};
    vector3s local;
    for(size_t j{0}; j < 3; ++j) {
      int64_t sum{0};
      for(size_t k{0}; k < 3; ++k) {
        sum += e.get<int16_t>((october ? 0x481d63U : 0x481d81U) + static_cast<uint32_t>(j * 3 + k) * 2) * short_vector[k];
      }
      local[j] = narrow16(narrow32(sum) >> 14);
    }
    int const yaw{angle_atan2(local[2], local[0], atans)};
    int const pitch{angle_atan2(local[1], integer_sqrt(static_cast<uint32_t>(local[0] * local[0] + local[2] * local[2])), atans)};
    bool apply{false};
    if(yaw > -5462 && yaw < 5462 && pitch > - 911 && approximate_distance(delta) < 288001) {
      e.put(0x482334, flags & 4 ? 2400 : 80);
      if(!(flags & 7)) {
        return;
      }
      apply = true;
    } else if(!(flags & 7) || e.get<uint32_t>(0x4643f8) < 0x32314d46) {
      if(flags & 7) {
        e.put(0x482334, int64_t{e.get(0x482334)} - 1);
      }
      if(!(flags & 7) || e.get(0x482334) > 0) {
        if(!(flags & 4)) {
          return;
        }
        e.put<int16_t>(0x4631a0, 0);
        e.put<int16_t>(0x4631a4, 0);
        select(0);
        return;
      }
    } else if(yaw > -6827 && yaw < 6827) {
      apply = true;
    } else {
      e.put(0x482334, int64_t{e.get(0x482334)} - 1);
      apply = e.get(0x482334) > 0;
    }
    if(apply) {
      e.put<int16_t>(0x481c04, yaw);
      e.put<int16_t>(0x481c06, pitch);
      if(e.get<uint32_t>(0x4643f8) > 0x31314d46) {
        e.put<int16_t>(0x481c04, std::clamp(yaw, -5461, 5461));
        e.put<int16_t>(0x481c06, std::max(-910, pitch));
      }
      int const x_limit{october ? 960 : 1280};
      int const x{narrow16(std::clamp(yaw * x_limit / (october ? 4096 : 5461), -x_limit, x_limit) & 65532)};
      int const y{narrow16(std::clamp(pitch * 780 / 3727, -240, 780) & 65534)};
      if(e.get<int16_t>(0x4631a0) == x && e.get<int16_t>(0x4631a4) == y) {
        return;
      }
      e.put<int16_t>(0x4631a0, x);
      e.put<int16_t>(0x4631a4, y);
      select(0);
      return;
    }
  }
  reference(0x481420, 0);
  if(flags & 7) {
    select(0x4c);
  }
}

} // namespace flanker::detail
