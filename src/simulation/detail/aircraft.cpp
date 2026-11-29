#include "aircraft.h"
#include "math/attitude.h"
#include "flight/actuators.h"

namespace flanker::simulation::detail {

void construct_actor(world_state &e, uint32_t const a, uint32_t const model, bool const moving) {
  e.put(a + 4, e.get(a + 4) == 0x1c42 ? 0 : 1);
  e.put<int16_t>(a + 0x10, 0);
  e.put<uint32_t>(a + 0x0c, 0);
  e.put<uint8_t>(a + 0x12, 0);
  e.set_basis(a + 0x13, identity_basis());
  e.set_basis(a + 0x31, identity_basis());
  e.set_vector(a + 0x25, vector3i{});
  e.set_vector(a + 0x43, vector3i{});
  e.set_vector(a + 0x73, vector3i{});
  e.set_vector(a + 0x95, vector3s{});
  e.set_basis(a + 0x4f, basis3i{{{131072, 0, 0}, {0, 131072, 0}, {0, 0, 131072}}});
  e.put<uint32_t>(a + 0x7f, model);
  e.put(a + 0x91, 0);
  for(auto const offset : {0x8bU, 0x8cU, 0xa1U}) {
    e.put<uint8_t>(a + offset, 0);
  }
  auto const metadata{0x47e9b2 + (model & 511) * 18};
  e.put(a + 0x87, (e.get<uint16_t>(metadata) & 2047) | (moving ? 0x7000 : 0));
  e.put(a + 0x83, e.get<uint16_t>(metadata + 2));
  e.put<uint32_t>(a, moving ? 0x45e760 : 0x45e238);
  if(moving) {
    e.put(a + 0xa2, e.get(0x462b70));
  }
}

void construct_aircraft(world_state &e, uint32_t const a, uint32_t const definition) {
  construct_actor(e, a, e.get<uint32_t>(definition), true);
  e.put<uint32_t>(a + 0xfb, definition);
  e.put<uint32_t>(a + 0x171, 0);
  e.put(a + 0x17d, 0);
  e.put<uint32_t>(a, 0x45ecd8);
  e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x10000);
}

void enter_aircraft_waypoint(world_state &e, uint32_t const a, int32_t command, weapon_catalogue const &weapons) {
  flight::actuator_values limits;
  for(uint32_t i{0}; i < limits.size(); ++i) {
    limits[i] = e.get<int16_t>(0x465948 + i * 2);
  }
  flight::actuators animation{e.get<uint16_t>(a + 0x107), e.get<uint16_t>(a + 0x109), e.get(a + 0x10b), {}};
  for(uint32_t i{0}; i < limits.size(); ++i) {
    animation.values[i] = e.get<int16_t>(a + 0x10f + i * 2);
  }
  for(auto const offset : {0x1e8U, 0x1e4U, 0x1d8U, 0x1dcU}) {
    e.put(a + offset, 1);
  }
  for(auto const offset : {0x194U, 0x21eU, 0x22eU, 0x22aU, 0x226U, 0x198U, 0x1e0U, 0x1ecU}) {
    e.put(a + offset, 0);
  }
  e.put(a + 0x1a0, 16);
  e.put(a + 0x1f0, e.get(e.get<uint32_t>(a + 0xfb) + 0x37));
  animation.change(flight::actuator_change::clear, 0x77, e.get(0x462b70), limits);
  e.put<uint32_t>(a + 0x216, e.get<uint32_t>(a + 0x216) & 0xfffffd01);
  e.reference(a + 0x24a, 0);
  e.reference(a + 0x24e, 0);
  e.put<uint32_t>(a + 0x11f, 0);
  e.put(a + 0x23a, 0);
  e.put(a + 0x236, 1);
  int16_t const index{e.get<int16_t>(a + 0xff)};
  if(index < 0 || index >= e.get<int16_t>(a + 0x101)) {
    throw format_error{"AI waypoint index outside route"};
  }
  auto const route{e.get<uint32_t>(a + 0x103) + static_cast<uint32_t>(index) * 18};
  auto const leader{e.get<uint32_t>(a + 0x171)};
  e.put(a + 0x1c8, e.get<int16_t>(route + 12));
  e.put(a + 0x1a4, e.get(route + 4));
  e.put(a + 0x202, e.get(a + 0x29));
  e.put(a + 0x242, 0);
  if(leader) {
    if(command == 1) {
      e.put(a + 0x1e4, 3);
      command = 13;
    } else if(command == 9 || (command == 2 && !(e.get<uint16_t>(a + 0x17b) & 32))) {
      command = 13;
    }
  }
  auto const select{[&](uint16_t id){
    payloads payload;
    payload.changed = e.get<uint16_t>(a + 0x11d);
    payload.selected_slot = e.get<int16_t>(a + 0x123);
    for(uint32_t i{0}; i < payload.slots.size(); ++i) {
      payload.slots[i] = {e.get<int16_t>(a + 0x129 + i * 6), weapons.identifier(e.get<uint32_t>(a + 0x12b + i * 6))};
    }
    payload.select_definition(id, weapons, e.get<uint16_t>(e.get<uint32_t>(a + 0x125)));
    e.put<uint32_t>(a + 0x11f, weapons.at(payload.selected).address);
    e.put<int16_t>(a + 0x123, payload.selected_slot);
  }};
  switch(command) {
  case 0:
  case 7:
  case 8:
    if(e.get<uint32_t>(a + 0x23e) & 0x5e) {
      e.put(a + 0x242, 3);
    } else if(e.get<uint32_t>(a + 0x23e) & 0x100) {
      e.put(a + 0x242, 8);
    } else if(e.get<uint32_t>(a + 0x23e) & 0x800) {
      e.put(a + 0x242, 9);
    }
    break;
  case 1:
    e.put(a + 0x242, 1);
    animation = flight::actuators::initialise(1, e.get(0x462b70), limits);
    e.put<uint32_t>(a + 0x216, e.get<uint32_t>(a + 0x216) | 4);
    break;
  case 2:
    e.put(a + 0x242, 2);
    break;
  case 3:
    {
    e.put(a + 0x242, 5);
    select(17);
    auto const selected{e.get<uint32_t>(a + 0x11f)};
    if(!selected) {
      e.put(a + 0x236, 0);
    } else {
      auto const slot{static_cast<uint32_t>(e.get<int16_t>(a + 0x123))};
      auto const p{a + 0x129 + slot * 6};
      int32_t quantity{e.get<uint16_t>(p)};
      if(e.get<uint32_t>(p + 8) == selected) {
        quantity += e.get<uint16_t>(p + 6);
      }
      e.put(a + 0x236, quantity);
    }
    break;
  }
  case 4:
    // October 0x42464a enters this waypoint immediately for every member.
    e.put(a + 0x242, 6);
    select(10);
    if(e.showcase == demo_edition::windows) break;
    if(leader) e.put(a + 0x21e, 256);
    if(e.get<uint32_t>(a + 0x23e) & 256) {
      e.put(a + 0x23a, 256);
    }
    break;
  case 5:
    e.put(a + 0x242, 5);
    select(12);
    e.put(a + 0x23a, 512);
    break;
  case 6:
    e.put(a + 0x242, 7);
    select(22);
    break;
  case 10:
    e.put(a + 0x242, 11);
    break;
  case 13:
    if(!leader) {
      throw format_error{"formation waypoint has no leader"};
    }
    e.put(a + 0x242, 4);
    if(e.get(a + 0x29) < 321) {
      animation = flight::actuators::initialise(e.get<uint16_t>(leader + 0x107), e.get(0x462b70), limits);
    }
    e.put<uint32_t>(a + 0x216, e.get<uint32_t>(a + 0x216) | 0x14);
    e.put<uint16_t>(a + 0x17b, (e.get<uint16_t>(a + 0x17b) | 3) & ~32);
    break;
  case 15:
    e.put(a + 0x242, 10);
    e.put<uint32_t>(a + 0x216, e.get<uint32_t>(a + 0x216) | 4);
    break;
  default:
    break;
  }
  e.put<uint16_t>(a + 0x107, animation.desired);
  e.put<uint16_t>(a + 0x109, animation.changing);
  e.put(a + 0x10b, animation.tick);
  for(uint32_t i{0}; i < limits.size(); ++i) {
    e.put<int16_t>(a + 0x10f + i * 2, animation.values[i]);
  }
}

void construct_ai_aircraft(world_state &e, uint32_t const a, vector3i const &position,
  int16_t const heading, uint32_t const definition, std::span<uint8_t const> const descriptor,
  uint32_t const route, int16_t const index, uint32_t const leader,
  game_data const &data, weapon_catalogue const &weapons) {
  if(descriptor.size() != 68) {
    throw format_error{"invalid aircraft descriptor"};
  }
  construct_aircraft(e, a, definition);
  e.put<int16_t>(a + 0x182, 0);
  e.put<uint8_t>(a + 0x184, 0);
  for(auto const offset : {0x185U, 0x186U, 0x187U}) {
    e.put<uint8_t>(a + offset, 1);
  }
  e.put(a + 0x188, 2);
  e.put<uint32_t>(a + 0x23e, 1U << (descriptor[5] & 31));
  for(auto const offset : {0x24aU, 0x24eU, 0x252U}) {
    e.put<uint32_t>(a + offset, 0);
  }
  e.put<uint32_t>(a, 0x45e710);
  initialise_aircraft(e, a, position, heading, definition, descriptor, route, index, leader, data, weapons);
  e.put<uint32_t>(0x4647c4, a + 0x87);
  e.put<uint32_t>(a + 0x1a8, 0);
  e.put<int16_t>(a + 0xf1, 0);
  e.put(a + 0x246, 0);
  e.put(a + 0x21a, 0);
  e.put(a + 0x216, 1);
  auto const waypoint{e.get<int16_t>(a + 0xff)};
  if(waypoint < 0 || waypoint >= e.get<int16_t>(a + 0x101)) {
    throw format_error{"AI starting waypoint outside route"};
  }
  enter_aircraft_waypoint(e, a, e.get<int16_t>(route + static_cast<uint32_t>(waypoint) * 18 + 14), weapons);
  e.put(a + 0x19c, e.get(definition + 0x53));
}

void initialise_aircraft(world_state &e, uint32_t const a, vector3i const &position,
  int16_t const heading, uint32_t const definition, std::span<uint8_t const> const descriptor,
  uint32_t const route, int16_t const index, uint32_t const leader,
  game_data const &data, weapon_catalogue const &weapons) {
  if(descriptor.size() != 68) {
    throw format_error{"invalid aircraft descriptor"};
  }
  for(uint32_t i{0}; i < descriptor.size(); ++i) {
    e.put<uint8_t>(a + 0xa6 + i, descriptor[i]);
  }
  e.put<uint32_t>(a + 0xfb, definition);
  e.put<uint32_t>(a + 0x103, route);
  e.reference(a + 0x171, leader);
  e.put<int16_t>(a + 0x175, 0);
  e.put<uint8_t>(a + 0xa1, 255);
  e.put<uint16_t>(a + 0xf9, 0);
  uint32_t const model{e.get<uint32_t>(definition)};
  e.put<uint32_t>(a + 0x87, (e.get<uint16_t>(0x47e9b2 + (model & 511) * 18) & 2047) | 0x17000);
  e.put<uint8_t>(a + 0xea, descriptor[1]);
  e.put<int16_t>(a + 0x101, descriptor[6]);
  e.put<uint8_t>(a + 0x12, descriptor[2]);
  int16_t const speed{route ? e.get<int16_t>(route + 12) : int16_t{0}};
  e.put(a + 0x91, speed);
  e.put<int16_t>(a + 0xef, speed);
  auto basis{identity_basis()};
  rotate(basis, 1, heading, data.trigonometry);
  e.set_basis(a + 0x13, basis);
  e.set_vector(a + 0x25, position);
  vector3s velocity;
  for(size_t i{0}; i < 3; ++i) {
    velocity[i] = narrow16(basis[0][i] * speed >> 14);
  }
  e.set_vector(a + 0x95, velocity);
  for(uint32_t offset : {0xebU, 0xedU, 0x177U, 0x179U, 0x17bU, 0xf3U, 0xf5U, 0xf7U}) {
    e.put<int16_t>(a + offset, 0);
  }
  flight::actuator_values limits;
  for(uint32_t i{0}; i < limits.size(); ++i) {
    limits[i] = e.get<int16_t>(0x465948 + i * 2);
  }
  bool const ground{position[1] < 320};
  auto const animation{flight::actuators::initialise(ground ? 1 : 0, e.get(0x462b70), limits)};
  e.put<uint16_t>(a + 0x107, animation.desired);
  e.put<uint16_t>(a + 0x109, animation.changing);
  e.put(a + 0x10b, animation.tick);
  for(uint32_t i{0}; i < limits.size(); ++i) {
    e.put<int16_t>(a + 0x10f + i * 2, animation.values[i]);
  }
  if(ground) {
    e.put(a + 0x29, e.get(definition + 0x3b));
    e.put<int16_t>(a + 0xff, 0);
  } else {
    e.put<int16_t>(a + 0xff, leader ? 0 : index ? index : 1);
  }
  auto precise_position{e.vector<int32_t>(a + 0x25)};
  for(auto &v : precise_position) {
    v = shift_left(v, 3);
  }
  e.set_vector(a + 0x73, precise_position);
  basis3i precise_basis;
  for(size_t j{0}; j < 3; ++j) {
    for(size_t i{0}; i < 3; ++i) {
      precise_basis[j][i] = basis[j][i] * 8;
    }
  }
  e.set_basis(a + 0x4f, precise_basis);
  e.set_basis(a + 0x31, basis);
  e.set_vector(a + 0x43, e.vector<int32_t>(a + 0x25));
  std::array<std::array<uint16_t, 2>, 12> pairs;
  binary_view const raw{descriptor};
  for(size_t i{0}; i < pairs.size(); ++i) {
    pairs[i] = {raw.read<uint16_t>(20 + i * 4), raw.read<uint16_t>(22 + i * 4)};
  }
  auto payload{payloads::load(pairs, weapons)};
  payload.selected_slot = e.get<int16_t>(a + 0x123);
  auto const layout{e.get<uint32_t>(definition + 0x5b)};
  e.put<uint32_t>(a + 0x125, layout);
  auto const result{payload.select_definition(40, weapons, e.get<uint16_t>(layout))};
  e.put<uint16_t>(a + 0x11d, payload.changed);
  e.put<uint32_t>(a + 0x11f, weapons.at(payload.selected).address);
  e.put<int16_t>(a + 0x123, payload.selected_slot);
  for(uint32_t i{0}; i < payload.slots.size(); ++i) {
    e.put<int16_t>(a + 0x129 + i * 6, payload.slots[i].quantity);
    e.put<uint32_t>(a + 0x12b + i * 6, weapons.at(payload.slots[i].weapon).address);
  }
  if(result) {
    e.put<uint8_t>(a + 0x8c, e.get<uint8_t>(a + 0x8c) | 0x42);
  }
}

void move_actor(world_state &e, uint32_t const a, bool const fine) {
  auto const offset{a + (fine ? 0x73U : 0x25U)};
  auto position{e.vector<int32_t>(offset)};
  auto const velocity{e.vector(a + 0x95)};
  for(size_t i{0}; i < 3; ++i) {
    position[i] = narrow32(int64_t{position[i]} + velocity[i]);
  }
  e.set_vector(offset, position);
  if(fine) {
    for(auto &v : position) {
      v >>= 3;
    }
    e.set_vector(a + 0x25, position);
  }
}

void move_aircraft(world_state &e, uint32_t const a, bool const fine) {
  move_actor(e, a, fine);
  e.put<int16_t>(a + 0xf3, e.get<int16_t>(a + 0x1f8));
  for(auto const &[out, request] : std::array<std::pair<uint32_t, uint32_t>, 2>{{{0xf7, 0x1fc}, {0xf5, 0x1fa}}}) {
    int16_t const current{e.get<int16_t>(a + out)};
    int16_t const desired{e.get<int16_t>(a + request)};
    if(e.early_aircraft_motion() && out == 0xf5) {
      e.put<int16_t>(a + out, desired);
      continue;
    }
    int16_t const delta{narrow16((desired - current) >> 1)};
    e.put<int16_t>(a + out, delta == 0 || delta == -1 ? desired : current + delta);
  }
  std::array<std::array<int, 3>, 3> const turns{{{1, 2, e.get<int16_t>(a + 0x1f8)}, {0, 2, -e.get<int16_t>(a + 0xf5)}, {0, 1, e.get<int16_t>(a + 0xf7)}}};
  if(fine) {
    auto basis{e.basis<int32_t>(a + 0x4f)};
    for(auto const &[row, other, rate] : turns) {
      for(size_t i{0}; i < 3; ++i) {
        basis[static_cast<size_t>(row)][i] = narrow32(int64_t{basis[static_cast<size_t>(row)][i]} + multiply17(rate, basis[static_cast<size_t>(other)][i]));
      }
    }
    basis = orthonormalise17(basis);
    e.set_basis(a + 0x4f, basis);
    basis3s short_basis;
    for(size_t j{0}; j < 3; ++j) {
      for(size_t i{0}; i < 3; ++i) {
        short_basis[j][i] = narrow16(basis[j][i] >> 3);
      }
    }
    e.set_basis(a + 0x13, short_basis);
  } else {
    auto basis{e.basis(a + 0x13)};
    for(auto const &[row, other, rate] : turns) {
      for(size_t i{0}; i < 3; ++i) {
        basis[static_cast<size_t>(row)][i] = narrow16(basis[static_cast<size_t>(row)][i] + (rate * basis[static_cast<size_t>(other)][i] >> 14));
      }
    }
    e.set_basis(a + 0x13, orthonormalise14(basis));
  }
}

namespace {
void display_pose(world_state &e, uint32_t const a, int16_t const milliseconds, bool const enabled, uint32_t const velocity_offset) {
  e.set_basis(a + 0x31, e.basis(a + 0x13));
  auto position{e.vector<int32_t>(a + 0x25)};
  if(enabled) {
    auto const velocity{e.vector(a + velocity_offset)};
    for(size_t i{0}; i < 3; ++i) {
      position[i] = narrow32(int64_t{position[i]} + divide(narrow32(int64_t{velocity[i]} * milliseconds * 16), 1000));
    }
  }
  e.set_vector(a + 0x43, position);
}

} // anonymous namespace

void display_actor(world_state &e, uint32_t const a, int16_t const milliseconds, bool const enabled) {
  display_pose(e, a, milliseconds, enabled, 0x95);
}

void display_aircraft(world_state &e, uint32_t const a, int16_t const milliseconds, bool const enabled) {
  display_pose(e, a, milliseconds, enabled, 0x9b);
}

void display_player(world_state &e, uint32_t const a, int16_t const milliseconds, bool const enabled) {
  display_aircraft(e, a, milliseconds, enabled);
  e.set_basis(a + 0x258, e.basis(a + 0x21c));
  auto position{e.vector<int32_t>(a + 0x22e)};
  auto const drawn{e.vector<int32_t>(a + 0x43)};
  auto const simulated{e.vector<int32_t>(a + 0x25)};
  for(size_t i{0}; i < 3; ++i) {
    position[i] = narrow32(int64_t{position[i]} + drawn[i] - simulated[i]);
  }
  e.set_vector(a + 0x26a, position);
}

} // namespace flanker::simulation::detail
