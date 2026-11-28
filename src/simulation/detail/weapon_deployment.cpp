#include "weapon_deployment.h"

namespace flanker::simulation::detail {

uint32_t weapon_deployment::slot_address(uint32_t const payload, int32_t const slot) const {
  if(slot < 0 || slot >= 12) {
    throw format_error{"weapon release slot outside payloads"};
  }
  return payload + 12 + static_cast<uint32_t>(slot) * 6;
}
void weapon_deployment::changed(uint32_t const payload, int32_t const slot) {
  e.put<uint16_t>(payload, e.get<uint16_t>(payload) | (1 << slot));
}
void weapon_deployment::remove_mass(uint32_t const actor, uint32_t const definition) {
  if(actor != 0x481d50) {
    return;
  }
  e.put(0x482074, int64_t{e.get(0x482074)} - shift_left(e.get(definition + 30), 10));
  e.put(0x482078, e.get(0x482074) >> 12);
  e.put(0x463ce0, int64_t{e.get(0x463ce0)} - e.get<uint8_t>(definition + 34));
}
void weapon_deployment::launch(uint32_t const payload, uint32_t const parent, uint32_t const target, int32_t const slot, uint32_t const selected_store) {
  auto const p{slot_address(payload, slot)};
  auto const definition{e.get<uint32_t>(p + 2)};
  if(!definition || !e.get<uint16_t>(p) || (e.get<uint32_t>(definition + 1) & 0xffffff00U) != 0x400) {
    return;
  }
  auto const offset{e.vector(e.get<uint32_t>(payload + 8) + 2 + static_cast<uint32_t>(slot) * 6)};
  auto const missile{projectile({projectile_kind::missile, parent, target, definition, offset, e.vector(parent + 0x13)})};
  trail(missile, 15, 0, 0, 3);
  // October 0x4419b0 charges the store selected on the panel, even if
  // switching stores during a lock left the old pylon mask active.
  remove_mass(parent, selected_store ? selected_store : definition);
  e.put<uint16_t>(p, e.get<uint16_t>(p) - 1);
  if(!e.get<uint16_t>(p)) {
    e.put<uint32_t>(p + 2, 0);
    changed(payload, slot);
  }
}
void weapon_deployment::release(uint32_t const payload, uint32_t const parent, int32_t const slot, uint32_t const target) {
  auto const p{slot_address(payload, slot)};
  auto const definition{e.get<uint32_t>(p + 2)};
  if(!definition || !e.get<uint16_t>(p)) {
    return;
  }
  e.put<uint16_t>(p, e.get<uint16_t>(p) - 1);
  auto const kind{e.get(definition + 1) >> 8};
  if(kind != 1 && kind != 2 && kind != 3) {
    return;
  }
  auto const offset{e.vector(e.get<uint32_t>(payload + 8) + 2 + static_cast<uint32_t>(slot) * 6)};
  projectile({kind == 2 ? projectile_kind::bomb : projectile_kind::ballistic, parent, kind == 2 ? target : 0, definition, offset, {}});
  remove_mass(parent, definition);
  if(kind == 2) {
    if(!e.get<uint16_t>(p) && e.get(definition + 45) == e.get(definition + 35)) {
      e.put<uint32_t>(p + 2, 0);
      changed(payload, slot);
    }
    return;
  }
  if(e.get<int16_t>(definition + 45) == e.get(definition + 35) || e.get(definition + 35) == 206) {
    e.put<uint32_t>(p + 2, 0);
  }
  if(!slot) {
    changed(payload, 0);
    e.put<uint8_t>(parent + 0xf9, e.get<uint8_t>(parent + 0xf9) | 32);
  }
  if(!e.get<uint32_t>(p + 2)) {
    changed(payload, slot);
  }
}
std::pair<uint16_t, int16_t> weapon_deployment::jettison(uint32_t const payload, uint32_t const parent) {
  auto const layout{e.get<uint32_t>(payload + 8)};
  auto const slots{e.get<int16_t>(layout)};
  if(slots < 0 || slots > 12) {
    throw format_error{"invalid jettison payload layout"};
  }
  uint16_t mask{0};
  int16_t count{0};
  int limit{3};
  for(int slot{1}; slot < slots; ++slot) {
    auto const p{slot_address(payload, slot)};
    auto const definition{e.get<uint32_t>(p + 2)};
    if(!definition) {
      ++limit;
      continue;
    }
    if(slot >= limit) {
      break;
    }
    if(e.get<uint32_t>(definition + 1) == 0x1000) {
      e.put<uint8_t>(parent + 0x8c, (e.get<uint8_t>(parent + 0x8c) & 0xbd) | 0xc0);
    }
    count = narrow16(count + e.get<int16_t>(p));
    e.put<int16_t>(p, 0);
    mask = static_cast<uint16_t>(mask | (1 << slot));
    auto const offset{e.vector(layout + 2 + static_cast<uint32_t>(slot) * 6)};
    auto const basis{e.basis(parent + 0x13)};
    auto position{e.vector<int32_t>(parent + 0x25)};
    auto velocity{e.vector(parent + 0x95)};
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += offset[j] * basis[j][i];
      }
      position[i] = narrow32(int64_t{position[i]} + narrow16(narrow32(sum) >> 14));
      velocity[i] = narrow16(velocity[i] - (basis[1][i] >> 10));
    }
    effect({effect_motion::moving, e.get<int16_t>(definition + 35), position, velocity, 320, 573, 0, 0, true});
    if(e.showcase != demo_edition::windows) {
      remove_mass(parent, definition);
    }
    e.put<uint32_t>(p + 2, 0);
    changed(payload, slot);
    if(!(slot & 1)) {
      break;
    }
  }
  return {mask, count};
}

void weapon_deployment::countermeasures(uint32_t const parent) {
  auto const model{e.get<uint32_t>(parent + 0x7f) & 511};
  auto const basis{e.basis(parent + 0x13)};
  int32_t const rear{divide(e.get<int16_t>(0x47e9ac + model * 18) * 32, -3)};
  auto position{e.vector<int32_t>(parent + 0x25)};
  auto velocity{e.vector(parent + 0x95)};
  for(size_t i{0}; i < 3; ++i) {
    position[i] = narrow32(int64_t{position[i]} + (int64_t{basis[0][i]} * rear >> 14));
    velocity[i] = narrow16(velocity[i] + (basis[1][i] >> 8));
  }
  effect({effect_motion::moving, 127, position, velocity, 320, 0x2333, 0, 0});
  for(int const sign : {1, -1}) {
    vector3i p;
    vector3s v;
    for(size_t i{0}; i < 3; ++i) {
      p[i] = narrow32(int64_t{position[i]} + sign * (basis[2][i] >> 7));
      v[i] = narrow16(velocity[i] + sign * (basis[2][i] >> 10));
    }
    auto const flare{effect({effect_motion::moving, 20, p, v, 160, sign > 0 ? 0x51e : 0x3d7, 0, 0})};
    trail(flare, 7, 4, 16, 3);
  }
}

} // namespace flanker::simulation::detail
