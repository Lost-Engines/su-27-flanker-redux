#include "surface_batteries.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/temporary_state.h"

namespace flanker::simulation::detail {

uint16_t surface_component_type(world_state const &e, uint32_t const actor) {
  if(!actor) {
    return 0;
  }
  switch(e.get<uint32_t>(actor)) {
  case 0x45e8c0:
    return 0x3009;
  case 0x45e910:
    return 0x3011;
  case 0x45e960:
    return 0x3012;
  case 0x45e9b0:
    return 0x3013;
  case 0x45ea50:
    return 0x3014;
  case 0x45ea00:
    return 0x3015;
  case 0x45eaa0:
    return 0x300b;
  default:
    return 0;
  }
}
uint32_t surface_search_state(world_state const &e, uint32_t const a) {
  if(!a) {
    throw format_error{"null surface search actor"};
  }
  return a + (surface_component_type(e, a) == 0x3014 ? 0x197 : 0xcb);
}
uint32_t surface_mount_state(world_state const &e, uint32_t const a) {
  if(!a) {
    throw format_error{"null surface mount actor"};
  }
  return a + (surface_component_type(e, a) == 0x3012 ? 0x197 : 0xcb);
}
void construct_surface_component(world_state &e, scenery_store &scenery, surface_sensors &sensors, surface_weapons &weapons,
  sine_table const &sine, uint32_t const a, uint32_t const d, std::span<uint8_t const> const descriptor, bool const controller) {
  if(descriptor.size() != 21) {
    throw format_error{"invalid surface component descriptor"};
  }
  construct_surface_base(e, scenery, a, d, descriptor[18], descriptor);
  auto const kind{e.get<uint16_t>(d + 18) & 15};
  if(controller) {
    e.put<uint32_t>(a, 0x45eaa0);
    for(uint32_t offset{0xdb}; offset < 0x127; offset += 4) {
      e.put<uint32_t>(a + offset, 0);
    }
    place_surface(e, a, descriptor, sine);
    for(auto const offset : {0xcbU, 0xcfU, 0xd3U, 0xd7U, 0x83U, 0x7fU}) {
      e.put(a + offset, 0);
    }
    e.put<uint32_t>(a + 0x87, 0x2000);
    return;
  }
  std::array<uint32_t, 6> const vtables{0x45e8c0, 0x45e960, 0x45e9b0, 0x45e910, 0x45ea50, 0x45ea00};
  if(kind < 2 || kind > 7) {
    throw format_error{"unknown surface component kind"};
  }
  e.put<uint32_t>(a, vtables[static_cast<size_t>(kind - 2)]);
  if(kind == 2) {
    e.put<uint32_t>(a + 0xcf, 0);
  } else if(kind == 3 || kind == 5 || kind == 6) {
    for(uint32_t j{0}; j < 6; ++j) {
      auto const slot{a + 0xdf + j * 30};
      e.put<uint32_t>(slot + 8, 0);
      e.put<uint32_t>(slot + 12, 0);
      sensors.channel(slot, 0);
    }
  }
  place_surface(e, a, descriptor, sine);
  if(kind == 2) {
    weapons.initialise(a + 0xcb, e.get<uint32_t>(d + 26), a);
  } else if(kind == 3 || kind == 5 || kind == 6) {
    sensors.initialise_tracker(a + 0xcb, e.get<uint32_t>(e.get<uint32_t>(d + 32)), a);
    if(kind == 3) {
      e.put<uint32_t>(a + 0x19b, 0);
      weapons.initialise(a + 0x197, e.get<uint32_t>(d + 26), a);
    } else if(kind == 6) {
      sensors.initialise_search(a + 0x197, e.get<uint32_t>(d + 20), a);
    }
  } else {
    sensors.initialise_search(a + 0xcb, e.get<uint32_t>(d + 20), a);
  }
  e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x2000);
}
surface_battery::surface_battery(world_state &world, uint32_t const actor, scenery_store &scenery, surface_sensors &sensors, surface_weapons &weapons)
  : e{world},
    a{actor},
    scenery{scenery},
    sensors{sensors},
    weapons{weapons} {
  nearest = [this](vector3i const &position, int32_t radius, uint16_t include, uint16_t exclude){
    auto const p{e.allocate_temporary(4)};
    actor_reference held{e, p};
    this->scenery.select_target(p, position, radius, include, exclude);
    return held;
  };
  find_actor = [this](int16_t id){return e.find(id);};
}
int surface_battery::launchers() const {
  auto const n{e.get(a + 0xcf)};
  if(n < 0 || n > 12) {
    throw format_error{"battery launcher count outside record"};
  }
  return n;
}
int surface_battery::trackers() const {
  auto const n{e.get(a + 0xd3)};
  if(n < 0 || n > 6) {
    throw format_error{"battery tracker count outside record"};
  }
  return n;
}
uint32_t surface_battery::launcher_reference(int const index) const {
  if(index < 0 || index >= launchers()) {
    throw format_error{"battery launcher index outside record"};
  }
  return a + 0xf7 + static_cast<uint32_t>(index) * 4;
}
uint32_t surface_battery::tracker_reference(int const index) const {
  if(index < 0 || index >= trackers()) {
    throw format_error{"battery tracker index outside record"};
  }
  return a + 0xdf + static_cast<uint32_t>(index) * 4;
}
void surface_battery::clear_mount(int const index) {
  auto const actor{e.get<uint32_t>(launcher_reference(index))};
  if(actor) {
    weapons.assign(surface_mount_state(e, actor), 0);
  }
}
void surface_battery::discover() {
  e.put(a + 0xcb, 1);
  auto const group{e.get<uint32_t>(e.get<uint32_t>(a + 0xbf) + 32)};
  auto const eligible{[&](uint32_t actor){
    return e.get<uint8_t>(actor + 0x12) == e.get<uint8_t>(a + 0x12) && e.get<uint32_t>(e.get<uint32_t>(actor + 0xbf) + 32) == group;
  }};
  auto const append{[&](uint32_t offset, uint32_t count, int limit, uint32_t actor){
    auto const index{e.get(a + count)};
    if(index < 0) {
      throw format_error{"negative battery component count"};
    }
    if(index < limit) {
      e.put(a + count, index + 1);
      e.reference(a + offset + static_cast<uint32_t>(index) * 4, actor);
    }
  }};
  auto const position{e.vector<int32_t>(a + 0x25)};
  auto first{nearest(position, 3200, 8, 0)};
  if(first) {
    auto const kind{surface_component_type(e, first)};
    if((kind == 0x3013 || kind == 0x3014) && eligible(first)) {
      e.reference(a + 0xdb, first);
      if(kind == 0x3014) {
        append(0xdf, 0xd3, 5, first);
      }
    }
  }
  auto const visit{[&](uint32_t actor){
    first.reset(actor);
    auto const kind{surface_component_type(e, actor)};
    if((kind != 0x3009 && kind != 0x3011 && kind != 0x3012) || !eligible(actor)) {
      return;
    }
    if(kind == 0x3009 || kind == 0x3012) {
      append(0xf7, 0xcf, 11, actor);
    }
    if(kind == 0x3011 || kind == 0x3012) {
      append(0xdf, 0xd3, 5, actor);
    }
  }};
  if(nearby) {
    for(auto const actor : nearby(position, 160000, 8)) {
      visit(actor);
    }
  } else {
    temporary_state scratch{e, 40};
    auto const it{scratch.address()};
    scenery.begin(it, position, 160000, 8);
    while(auto const actor = scenery.next(it)) {
      visit(actor);
    }
  }

}
void surface_battery::begin_channels() {
  e.put(a + 0x127, 0);
  e.put(a + 0x12b, -1);
}
uint32_t surface_battery::next_channel() {
  e.put(a + 0x12b, int64_t{e.get(a + 0x12b)} + 1);
  while(e.get(a + 0x127) < trackers()) {
    auto const ref{tracker_reference(e.get(a + 0x127))};
    auto const actor{e.get<uint32_t>(ref)};
    if(actor) {
      auto const n{e.get(actor + 0xdb)};
      if(n < 0 || n > 6) {
        throw format_error{"battery tracker channel count outside record"};
      }
      bool const alive{(e.get<uint32_t>(actor + 0x87) & 0x8000) != 0};
      while(e.get(a + 0x12b) < n) {
        auto const index{e.get(a + 0x12b)};
        if(index < 0) {
          throw format_error{"negative battery channel index"};
        }
        auto const slot{actor + 0xdf + static_cast<uint32_t>(index) * 30};
        if(!alive) {
          auto const mount{e.get(slot + 16)};
          if(mount >= 0 && (e.get<int16_t>(slot + 20) == e.get<int16_t>(a + 0x10) || e.get(0x4643f8) < 0x35314d46)) {
            clear_mount(mount);
          }
          sensors.channel(slot, 0);
        } else if(e.get<uint32_t>(slot + 8)) {
          return slot;
        }
        e.put(a + 0x12b, index + 1);
      }
      if(!alive) {
        e.reference(ref, 0);
      }
    }
    e.put(a + 0x12b, 0);
    e.put(a + 0x127, int64_t{e.get(a + 0x127)} + 1);
  }
  return 0;
}
uint32_t surface_battery::current_tracker() const {
  return e.get(a + 0x127) < trackers() ? e.get<uint32_t>(tracker_reference(e.get(a + 0x127))) : 0;
}
void surface_battery::search_and_assign() {
  std::vector<uint32_t> accepted;
  auto const radar{e.get<uint32_t>(a + 0xdb)};
  if(radar) {
    temporary_state scratch{e, 244};
    auto const output{scratch.address()};
    auto const count{output + 240};
    e.put(count, 0);
    sensors.search(surface_search_state(e, radar), output, count);
    auto const n{e.get(count)};
    if(n < 0 || n > 20) {
      throw format_error{"battery search exceeds contact capacity"};
    }
    for(int j{0}; j < n; ++j) {
      accepted.push_back(e.get<uint32_t>(output + static_cast<uint32_t>(j) * 12));
    }
  } else if(!(e.get(0x462b70) & 127)) {
    auto const country{e.get<uint32_t>(0x468fd0 + (e.get<uint8_t>(a + 0x12) & 7U) * 4)};
    auto const d{e.get<uint32_t>(e.get<uint32_t>(a + 0xbf) + 20)};
    auto left{e.get(country + 1)};
    if(left < 0 || left > 40) {
      throw format_error{"invalid battery shared contact count"};
    }
    auto entry{country + 5};
    auto const maximum{e.get(d + 22) >> 1};
    auto const minimum{e.get(d + 26)};
    while(left) {
      if(entry >= country + 885) {
        throw format_error{"battery shared contacts exceed record"};
      }
      auto const identifier{e.get<int16_t>(entry)};
      if(identifier) {
        --left;
        auto const target{find_actor(identifier)};
        if(target && e.get<uint8_t>(target + 0x12) != e.get<uint8_t>(a + 0x12) && (e.get<uint32_t>(target + 0x87) & 0x10000)) {
          auto const length{approximate_distance(ai_difference(e.vector<int32_t>(entry + 6), e.vector<int32_t>(a + 0x25)))};
          if(length > minimum && length < maximum) {
            accepted.push_back(target);
          }
          if(accepted.size() >= 20) {
            break;
          }
        }
      }
      entry += 22;
    }
  }
  if(accepted.empty()) {
    return;
  }
  begin_channels();
  while(auto const slot = next_channel()) {
    if(e.get(slot + 26) < 0) {
      auto const index{e.get(slot + 16)};
      if(index >= 0 && (e.get<int16_t>(slot + 20) == e.get<int16_t>(a + 0x10) || e.get(0x4643f8) < 0x35314d46)) {
        clear_mount(index);
      }
      sensors.channel(slot, 0);
    } else {
      for(auto &target : accepted) {
        if(target == e.get<uint32_t>(slot + 8)) {
          target = 0;
        }
      }
    }
  }
  for(auto const target : accepted) {
    if(target && !(sensors.random(static_cast<uint16_t>(e.get<uint32_t>(a + 0xc3) + 1)) & 65535)) {
      for(int j{0}; j < trackers(); ++j) {
        auto const actor{e.get<uint32_t>(tracker_reference(j))};
        if(actor && sensors.free_channel(actor + 0xcb) && sensors.acquire(actor + 0xcb, target)) {
          break;
        }
      }
    }
  }
}
int32_t surface_battery::tick() {
  if(!e.get(a + 0xcb)) {
    discover();
  }
  if(e.get(a + 0xd7) >= 0) {
    e.put(a + 0xd7, int64_t{e.get(a + 0xd7)} - 1);
  }
  if(launchers()) {
    search_and_assign();
  }
  for(int j{0}; j < trackers(); ++j) {
    auto const actor{e.get<uint32_t>(tracker_reference(j))};
    if(actor) {
      sensors.tracking_tick(actor + 0xcb);
    }
  }
  begin_channels();
  temporary_state scratch{e, 4};
  auto const output{scratch.address()};
  e.put<uint32_t>(output, 0);
  while(auto const slot = next_channel()) {
    auto const index{e.get(slot + 16)};
    if(!e.get(slot + 4)) {
      if(index >= 0 && (e.get<int16_t>(slot + 20) == e.get<int16_t>(a + 0x10) || e.get(0x4643f8) < 0x35314d46)) {
        clear_mount(index);
      }
      sensors.channel(slot, 0);
      continue;
    }
    auto const owner{e.get<int16_t>(slot + 20)};
    if(e.get(0x4643f8) > 0x32314d46 && owner && owner != e.get<int16_t>(a + 0x10)) {
      continue;
    }
    auto const phase{e.get(slot + 22)};
    if(phase == 0) {
      e.put(slot + 26, 0);
      int32_t nearest_distance{3200000};
      int selected{-1};
      auto const tracking{current_tracker()};
      for(int j{0}; j < launchers(); ++j) {
        auto const ref{launcher_reference(j)};
        auto const launcher{e.get<uint32_t>(ref)};
        if(!launcher) {
          continue;
        }
        if(!(e.get<uint32_t>(launcher + 0x87) & 0x8000)) {
          e.reference(ref, 0);
          continue;
        }
        if(weapons.available(surface_mount_state(e, launcher))) {
          auto const length{approximate_distance(ai_difference(e.vector<int32_t>(tracking + 0x25), e.vector<int32_t>(launcher + 0x25)))};
          if(length < nearest_distance) {
            nearest_distance = length;
            selected = j;
          }
        }
      }
      if(selected < 0) {
        sensors.channel(slot, 0);
      } else {
        e.put(slot + 16, selected);
        e.put<int16_t>(slot + 20, e.get<int16_t>(a + 0x10));
        weapons.assign(surface_mount_state(e, e.get<uint32_t>(launcher_reference(selected))), e.get<uint32_t>(slot + 8));
        e.put(slot + 22, 1);
      }
    } else if(phase == 1 || phase == 2) {
      auto const ref{launcher_reference(index)};
      auto const launcher{e.get<uint32_t>(ref)};
      // Another channel can already have retired this shared launcher slot.
      if(!launcher || (phase == 1 && !(e.get<uint32_t>(launcher + 0x87) & 0x8000))) {
        e.reference(ref, 0);
        e.put(slot + 22, 0);
        e.put(slot + 16, -1);
        e.put<int16_t>(slot + 20, 0);
        e.put(slot + 26, 0);
        continue;
      }
      auto const mount{surface_mount_state(e, launcher)};
      if(phase == 1) {
        auto const delay{weapons.update(mount, output, a + 0xd7, current_tracker())};
        if(delay) {
          e.put(slot + 22, 2);
          e.put(slot + 26, delay);
          e.reference(slot + 12, e.get<uint32_t>(output));
        } else {
          e.put(slot + 26, int64_t{e.get(slot + 26)} + 1);
          if(e.get(slot + 26) > 160) {
            e.put(slot + 22, 3);
            e.put(slot + 26, 0);
          }
        }
      } else {
        auto const previous{e.get(mount + 48)};
        e.put(mount + 48, int64_t{previous} + 1);
        if(previous > 48) {
          weapons.assign(mount, 0);
          e.put(slot + 26, int64_t{e.get(slot + 26)} - 48);
          e.put(slot + 22, 3);
          e.put(slot + 16, -1);
        }
      }
    } else if(phase == 3) {
      e.put(slot + 26, int64_t{e.get(slot + 26)} - 1);
    }
  }
  if(!(e.get(0x462b70) & 255)) {
    auto const radar{e.get<uint32_t>(a + 0xdb)};
    if(radar && !(e.get<uint32_t>(radar + 0x87) & 0x8000)) {
      e.reference(a + 0xdb, 0);
    }
    bool any{false};
    for(int j{0}; j < launchers(); ++j) {
      any |= e.get<uint32_t>(launcher_reference(j)) != 0;
    }
    if(!any) {
      e.put(a + 0xcf, 0);
    }
    any = false;
    for(int j{0}; j < trackers(); ++j) {
      any |= e.get<uint32_t>(tracker_reference(j)) != 0;
    }
    if(!any) {
      e.put(a + 0xd3, 0);
      e.reference(a + 0xdb, 0);
      for(int j{0}; j < launchers(); ++j) {
        e.reference(launcher_reference(j), 0);
      }
      return 1;
    }
  }
  return 0;
}

} // namespace flanker::simulation::detail
