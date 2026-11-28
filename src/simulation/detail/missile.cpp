#include "missile.h"
#include <algorithm>
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/aircraft.h"

namespace flanker::simulation::detail {

uint32_t select_seeker_candidate(world_state const &e, uint32_t const mask, int32_t const threshold, int32_t const range, uint32_t const observer, uint32_t current, vector3s const &direction) {
  auto const position{e.vector<int32_t>(observer + 0x25)};
  // DOS 0x44fbc starts each scan with no match. Retail keeps the previous
  // contact when the search comes up empty. This also feeds the cockpit display.
  if(e.dos_demo()) {
    current = 0;
  }
  int32_t nearest{narrow32(int64_t{range} + 22400)};
  auto actor{e.get<uint32_t>(0x482450)};
  size_t count{0};
  while(actor) {
    if(++count > 100000) {
      throw format_error{"cyclic seeker actor list"};
    }
    auto const flags{e.get<uint32_t>(actor + 0x87)};
    if((flags & 0x1000) && (flags & mask) && actor != observer && !(flags & 0x100)) {
      auto const delta{ai_difference(e.vector<int32_t>(actor + 0x25), position)};
      auto const distance{approximate_distance(delta)};
      if(distance >= narrow32(int64_t{range} - 22400) && distance <= narrow32(int64_t{range} + 22400) && distance <= nearest && dot14(direction, ai_direction(delta)) >= threshold) {
        current = actor;
        nearest = distance;
      }
    }
    actor = e.get<uint32_t>(actor + 8);
  }
  return current;
}

void missile_actor::launch(uint32_t const parent, vector3s const &offset, vector3s const &direction, uint32_t const target, uint32_t const definition, uint32_t const owner) {
  // A replay can release an airborne store after its recorded target has
  // already left the live actor list. It enters the usual lost-lock phase.
  if(!parent || (!target && (e.showcase != demo_edition::windows || !(e.get<uint32_t>(parent + 0x87) & 0x1000)))) {
    throw format_error{"missile launch requires a parent and target"};
  }
  construct_actor(e, a, e.get<uint32_t>(definition + 35), true);
  put<uint32_t>(0, 0x45e4b0);
  put<uint32_t>(0xb0, 0);
  put<uint32_t>(0xb4, 0);
  put<int16_t>(0xc0, 16);
  put<uint8_t>(0xc2, e.get<uint8_t>(definition + 70));
  for(uint32_t i{0}; i < 3; ++i) {
    put<uint8_t>(0xc3 + i, 1);
  }
  put<uint32_t>(0xc6, definition);
  put<uint8_t>(0xa1, 255);
  put(0xa6, 0);
  put(0xaa, 0);
  put<uint16_t>(0xae, target ? 4 : 6);
  put<uint16_t>(0xce, e.get<uint16_t>(parent + 0x10));
  if(e.get(0x4643f8) > 0x32314d46 && (definition == 0x467070 || definition == 0x4670b8)) {
    e.put<uint32_t>(definition + 64, 0x466ab0);
  }
  auto const parent_basis{e.basis(parent + 0x13)};
  auto position{e.vector<int32_t>(parent + 0x25)};
  basis3s basis;
  vector3s velocity;
  auto const flags{e.get<uint16_t>(definition + 68)};
  if(e.get<uint32_t>(parent + 0x87) & 0x1000) {
    basis = parent_basis;
    velocity = e.vector(parent + 0x95);
    for(size_t i{0}; i < 3; ++i) {
      velocity[i] = narrow16(velocity[i] + ((flags & 2) ? narrow16(-basis[1][i]) >> 11 : basis[0][i] >> 6));
    }
    uint32_t square{0};
    for(auto v : velocity) {
      square += static_cast<uint32_t>(v * v);
    }
    put(0x91, narrow16(integer_sqrt(square)));
  } else {
    if(flags & 4) {
      basis = {{{0, 16384, 0}, ai_shorten(ai_difference(e.vector<int32_t>(target + 0x25), position)).first, {}}};
      put(0x91, 60);
    } else {
      basis = {direction, !direction[0] && !direction[2] ? vector3s{16384, 0, 0} : vector3s{0, 16384, 0}, {}};
      put(0x91, 10);
    }
    basis = orthonormalise14(basis);
    for(size_t i{0}; i < 3; ++i) {
      velocity[i] = narrow16(basis[0][i] * get<int16_t>(0x91) >> 14);
    }
  }
  for(size_t i{0}; i < 3; ++i) {
    int64_t sum{0};
    for(size_t j{0}; j < 3; ++j) {
      sum += int64_t{parent_basis[j][i]} * offset[j];
    }
    position[i] = narrow32(int64_t{position[i]} + narrow16(narrow32(sum) >> 14));
  }
  e.set_basis(a + 0x13, basis);
  e.set_vector(a + 0x25, position);
  e.set_vector(a + 0x95, velocity);
  e.reference(a + 0xb0, target);
  e.reference(a + 0xb4, owner ? owner : parent);
  put<uint32_t>(0xca, e.get<uint32_t>(definition + 64));
  if(target) {
    put(0xb8, approximate_distance(ai_difference(e.vector<int32_t>(target + 0x25), position)));
  } else {
    put(0xa6, int64_t{e.get(definition + 58)} - 48);
  }
  put<uint8_t>(0x12, e.get<uint8_t>(parent + 0x12));
  if(e.get<uint32_t>(0x51afdc) == parent) {
    e.reference(0x51afd8, a);
  }
  if(target && !e.get<uint16_t>(target + 0x10)) {
    put<uint16_t>(0xae, get<uint16_t>(0xae) | 16);
  }
  basis3i fine;
  for(size_t i{0}; i < 3; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      fine[i][j] = basis[i][j] * 8;
    }
  }
  e.set_basis(a + 0x4f, fine);
  auto precise{position};
  for(auto &v : precise) {
    v = shift_left(v, 3);
  }
  e.set_vector(a + 0x73, precise);
  e.set_basis(a + 0x31, basis);
  e.set_vector(a + 0x43, position);
}

void missile_actor::request_explosion(uint32_t const position_actor, uint32_t const victim) {
  if(actor_explosion) {
    actor_explosion(position_actor, get<uint32_t>(0xc6) + 39, victim);
    return;
  }
  auto position{e.vector<int32_t>(position_actor + 0x25)};
  explosion(position, get<uint32_t>(0xc6) + 39, victim);
  e.set_vector(position_actor + 0x25, position);
}

void missile_actor::set_mode(uint16_t mode) {
  // September writes a new mode (0x4613d, 0x4681b, 0x468bb, 0x46926).
  // Retail sets bits in the existing mode and can retain its expiry flag.
  put<uint16_t>(0xae, e.dos_demo() ? mode : (get<uint16_t>(0xae) | mode));
}

void missile_actor::mark_changed() {
  put<uint8_t>(0xa1, get<uint8_t>(0xa1) | 16);
  e.put<uint8_t>(0x482860, e.get<uint8_t>(0x482860) | 64);
}

void missile_actor::event(int16_t const code) {
  auto const definition{get<uint32_t>(0xc6)};
  auto const weapon{e.get<uint32_t>(definition + 1)};
  if(code != 2 || (weapon != 0x413 && weapon != 0x428)) {
    return;
  }
  set_mode(6);
  if(!e.dos_demo()) {
    mark_changed();
    auto const motor{get<uint32_t>(0xca)};
    if(get(0xa6) < 32 && e.get<int16_t>(motor + 4) <= 0) {
      put<uint32_t>(0xca, motor + 6);
    }
  }
  put(0xa6, int64_t{e.get(definition + 58)} - 48);
  e.reference(a + 0xb0, 0);
}

int32_t missile_actor::expire() {
  if(get<uint16_t>(0xae) & 8) {
    return 1;
  }
  residual_effect();
  put(0x7f, 73);
  put(0xa6, 0);
  set_mode(8);
  auto motor{get<uint32_t>(0xca)};
  size_t count{0};
  while(e.get<int16_t>(motor + 4) > 0) {
    if(++count > 256) {
      throw format_error{"unterminated missile motor tail"};
    }
    motor += 6;
  }
  put<uint32_t>(0xca, motor);
  return 0;
}

void missile_actor::propel(vector3s direction) {
  auto const definition{get<uint32_t>(0xc6)};
  auto motor{get<uint32_t>(0xca)};
  auto const age{get(0xa6)};
  // The original can cross a motor table's final knot. Read the selected image's
  // adjacent records through bounded storage, preserving that behaviour safely.
  if(!(get<uint16_t>(0xae) & 2)) {
    size_t count{0};
    while(e.get(motor) > age) {
      if(++count > 256 || motor < 6) {
        throw format_error{"invalid missile motor reverse walk"};
      }
      motor -= 6;
    }
    while(e.get(motor + 6) < age) {
      if(++count > 256) {
        throw format_error{"invalid missile motor forward walk"};
      }
      motor += 6;
    }
    put<uint32_t>(0xca, motor);
  }
  auto speed{get(0x91)};
  auto const maximum{e.get<int16_t>(definition + 55)};
  auto const flags{e.get<uint16_t>(definition + 68)};
  auto const basis{e.basis(a + 0x13)};
  if(maximum < speed) {
    speed = narrow32(int64_t{speed} + std::max(-2, narrow32(int64_t{maximum} - speed) >> 4));
  } else {
    speed = narrow32(int64_t{speed} + e.get<int16_t>(motor + 4));
    if((flags & 0x200) && basis[0][1] < 0) {
      auto change{-basis[0][1] >> 9};
      auto const limit{narrow32(int64_t{get(0x29) >> 9} + 1300)};
      if(limit < speed) {
        change = narrow32(int64_t{limit} - speed) >> 4;
      }
      speed = narrow32(int64_t{speed} + std::clamp(change, -2, 1));
    }
  }
  put(0x91, speed);
  if((flags & 0x80) && get(0xb8) > 12800) {
    for(size_t i{0}; i < 3; ++i) {
      direction[i] = narrow16(direction[i] + ((age & 4) ? 1 : -1) * (basis[2][i] >> 5));
    }
  }
  vector3s velocity;
  for(size_t i{0}; i < 3; ++i) {
    velocity[i] = narrow16(direction[i] * narrow16(speed) >> 14);
  }
  e.set_vector(a + 0x95, velocity);
  e.set_basis(a + 0x13, orthonormalise14(basis));
}

int32_t missile_actor::tick() {
  auto const definition{get<uint32_t>(0xc6)};
  put(0xa6, int64_t{get(0xa6)} + 1);
  if(get(0xa6) > e.get(definition + 58) || get(0x83) <= 0) {
    if(get<uint16_t>(0xae) & 8) {
      return 1;
    }
    request_explosion(a, 0);
    return expire();
  }
  put<int16_t>(0xc0, get<int16_t>(0xc0) - 1);
  if(get<int16_t>(0xc0) <= 0 && collision()) {
    if(!(get<uint16_t>(0xae) & 8)) {
      request_explosion(a, 0);
    }
    return 1;
  }
  auto runtime{get<uint16_t>(0xae)};
  if(runtime & 8) {
    return get(0xa6) > 16;
  }
  if(runtime & 1) {
    put(0xa6, int64_t{get(0xa6)} + 1);
    auto sun{e.vector(0x51afc5)};
    for(auto &v : sun) {
      v = narrow16(v >> 4);
    }
    sun = normalise14(sun).first;
    e.set_vector(a + 0x13, sun);
    propel(sun);
    return 0;
  }
  if(runtime & 2) {
    propel(e.vector(a + 0x13));
    return 0;
  }
  auto target{get<uint32_t>(0xb0)};
  if(!target) {
    throw format_error{"guided missile has no target"};
  }
  if((runtime & 4) && get(0xb8) < 384000) {
    runtime = static_cast<uint16_t>(runtime & ~4);
    put<uint16_t>(0xae, runtime);
    auto const identifier{get<int16_t>(0x10)};
    notify({identifier, e.get<int16_t>(target + 0x10), 7, e.get(0x4643f8) > 0x31314d46 ? identifier : int16_t{0}});
  }
  auto basis{e.basis(a + 0x13)};
  auto const position{e.vector<int32_t>(a + 0x25)};
  auto delta{ai_difference(e.vector<int32_t>(target + 0x25), position)};
  auto const aspect{dot14(basis[0], e.vector(target + 0x13))};
  auto const distance{approximate_distance(delta)};
  auto const closing{narrow32(int64_t{get(0xb8)} - distance)};
  auto direction{ai_unit(delta).first};
  auto const alignment{dot14(direction, basis[0])};
  put(0xb8, distance);
  if(!(get<uint32_t>(0x87) & 0x80000) && get(0xa6) > 35) {
    auto const previous{target};
    auto const weapon{e.get<uint32_t>(definition + 1)};
    bool lost{false};
    auto const refresh{[&](uint32_t mask, int32_t threshold){
      auto const old_identifier{e.get<uint16_t>(target + 0x10)};
      target = select_seeker_candidate(e, mask, threshold, distance, a, target, direction);
      e.reference(a + 0xb0, target);
      if(e.get(0x4643f8) > 0x31314d46 && target && e.get<uint16_t>(target + 0x10) != old_identifier) {
        put<uint16_t>(0xae, get<uint16_t>(0xae) | 4);
      }
    }};
    if(weapon == 0x411 || weapon == 0x412) {
      if(e.get<int16_t>(0x51afbb) && dot14(direction, e.vector(0x51afc5)) > 0x3dd1) {
        set_mode(1);
        e.reference(a + 0xb0, 0);
        propel(direction);
        return 0;
      }
      if((!(e.get<uint32_t>(0x462b70) & 15) || !(e.get<uint32_t>(target + 0x87) & 1)) && distance < 384000) {
        refresh(1, 0x3ffd);
      }
    } else if(weapon == 0x413 || weapon == 0x428 || weapon == 0x414) {
      auto const owner{get<uint32_t>(0xb4)};
      if(weapon != 0x414 && (!illuminated(owner) || !(e.get<uint32_t>(owner + 0x87) & 0x8000))) {
        lost = true;
      }
      if(!lost) {
        if(distance > 480000) {
          lost = !illuminated(owner);
        } else if(!(e.get<uint32_t>(0x462b70) & 15) && distance > 16000) {
          refresh(2, 0x3ff6);
        }
      }
    }
    if(!lost && target != previous) {
      mark_changed();
    }
    if(lost || !target || (!(e.get<uint32_t>(target + 0x87) & 0x8000) && (e.get<uint16_t>(definition + 68) & 16)) || alignment < e.get<int16_t>(definition + 51) || (closing < 20 && get(0xa6) > 128)) {
      set_mode(6);
      mark_changed();
      put(0xa6, int64_t{e.get(definition + 58)} - 48);
      return 0;
    }
  }
  auto const flags{e.get<uint16_t>(definition + 68)};
  if((flags & 16) && std::abs(int64_t{closing}) > distance / 4) {
    if(!(e.get<uint32_t>(target + 0x87) & 8)) {
      return 0;
    }
    auto const damage{e.get<int16_t>(definition + 41)};
    e.put<int16_t>(definition + 41, narrow32((std::abs(int64_t{aspect}) + 3276) * damage) >> 14);
    request_explosion(target, target);
    e.put<int16_t>(definition + 41, damage);
    return expire();
  }
  if(get(0xa6) > e.get<uint8_t>(definition + 57)) {
    bool loft{false};
    if(flags & 8) {
      if(distance < 48000) {
        loft = true;
      } else {
        auto const correction{std::max(0, narrow32(int64_t{distance >> 2} - position[1] + (distance >> 3)))};
        if(flags & 256) {
          put(0xaa, int64_t{get(0xaa)} - 1);
          if(get(0xaa) < 1) {
            auto const [timer, height]{terrain_probe()};
            put(0xaa, timer);
            put(0xbc, int64_t{height} + 3200);
          }
        } else {
          put(0xbc, distance > 1600000 ? 1280 : 224);
        }
        auto const follow{narrow32(int64_t{narrow32(int64_t{position[1]} - get(0xbc))} * (distance >> 16))};
        delta[1] = narrow32(int64_t{delta[1]} - std::min(correction, follow));
      }
    } else if(flags & 16) {
      auto lead{divide(distance, std::max(closing, 200)) >> 2};
      // The September update at 0x46403 uses the result directly. The target
      // equipment byte read by the retail update was added later.
      if(!e.dos_demo() && !(flags & 128)) {
        lead >>= e.get<uint8_t>(target + 0x8c) & 31;
      }
      auto const velocity{e.vector(target + 0x95)};
      for(size_t i : {size_t{0}, size_t{2}}) {
        delta[i] = narrow32(int64_t{delta[i]} + int64_t{velocity[i]} * lead);
      }
      delta[1] = narrow32(int64_t{delta[1]} + shift_left(std::max(0, (distance >> 8) - 250), 5));
      if(get<int16_t>(0x97) > 0) {
        delta[1] = narrow32(int64_t{delta[1]} + int64_t{velocity[1]} * lead);
      }
    } else if(flags & 96) {
      loft = true;
    }
    if(loft && get(0xa6) > 64) {
      auto const x{std::abs(int64_t{delta[0]})};
      auto const z{std::abs(int64_t{delta[2]})};
      auto correction{narrow32(std::max(x, z) + (std::min(x, z) >> 1) - 32000) >> 2};
      if(flags & 64) {
        correction >>= 2;
      } else if(flags & 512) {
        correction = narrow32(int64_t{correction} + (correction >> 1));
      }
      if(correction > 0) {
        delta[1] = narrow32(int64_t{delta[1]} + correction);
      }
    }
    direction = ai_direction(delta);
    vector3s difference;
    for(size_t i{0}; i < 3; ++i) {
      difference[i] = narrow16(direction[i] - basis[0][i]);
    }
    auto const turn{e.get<int16_t>(definition + 62)};
    if(turn < 16384 - dot14(basis[0], direction)) {
      difference = normalise14(difference).first;
      for(size_t i{0}; i < 3; ++i) {
        basis[0][i] = narrow16(basis[0][i] + (difference[i] * turn >> 14));
      }
      direction = normalise14(basis[0]).first;
    }
    basis[0] = direction;
  } else {
    direction = normalise14(e.vector(a + 0x95)).first;
    if(16384 - alignment <= 153) {
      basis[0] = direction;
    } else {
      vector3s difference;
      for(size_t i{0}; i < 3; ++i) {
        difference[i] = narrow16(direction[i] - basis[0][i]);
      }
      difference = normalise14(difference).first;
      for(size_t i{0}; i < 3; ++i) {
        basis[0][i] = narrow16(basis[0][i] + (difference[i] * 153 >> 14));
      }
    }
  }
  e.set_basis(a + 0x13, basis);
  propel(direction);
  return 0;
}

} // namespace flanker::simulation::detail
