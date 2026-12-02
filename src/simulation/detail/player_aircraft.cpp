#include "player_aircraft.h"
#include <algorithm>
#include "flight/actuators.h"
#include "flight/detail/navigation.h"
#include "resources/mission.h"

namespace flanker::simulation::detail {

player_aircraft::player_aircraft(world_state &world, game_data const &data, weapon_catalogue const &weapons)
  : environment{world.image, world.blocks},
    e{world},
    data{data},
    weapons{weapons} {
  request = [](player_request, std::span<int32_t const>)->int32_t {throw format_error{"player system interface is not connected"};};
  random = [](int16_t)->int16_t {throw format_error{"player random source is not connected"};};
  reset_input = []{throw format_error{"player input setup is not connected"};};
  reset_sensors = []{throw format_error{"player sensor reset is not connected"};};
}

void player_aircraft::radio_member(int32_t const member) {
  if(!member) {
    e.put(0x481c58, 0);
    return;
  }
  for(uint32_t j{0}; j < 3; ++j) {
    auto const p{0x481c5c + j * 6};
    auto const existing{e.get<uint8_t>(p)};
    if(existing == member) {
      return;
    }
    if(!existing) {
      e.put<uint8_t>(p, member);
      return;
    }
  }
}

void player_aircraft::update_actuators() {
  flight::actuator_values limits;
  flight::actuators animation{e.get<uint16_t>(address + 0x107), e.get<uint16_t>(address + 0x109), e.get(address + 0x10b), {}};
  for(uint32_t j{0}; j < 7; ++j) {
    limits[j] = e.get<int16_t>(0x465948 + j * 2);
    animation.values[j] = e.get<int16_t>(address + 0x10f + j * 2);
  }
  auto const tick{e.get(0x462b70)};
  animation.update(tick, limits);
  animation.changing &= 0x807f;
  e.put<uint16_t>(address + 0x107, animation.desired);
  e.put<uint16_t>(address + 0x109, animation.changing);
  e.put(address + 0x10b, animation.tick);
  for(uint32_t j{0}; j < 7; ++j) {
    e.put<int16_t>(address + 0x10f + j * 2, animation.values[j]);
  }
  e.put(0x481d10, animation.desired ^ ((tick & 2) ? animation.changing & 0x7f : 0));
  for(uint32_t j{0}; j < 3; ++j) {
    e.put(0x481d18 + j * 4, 0);
  }
  for(uint32_t i{0}; i < 4; ++i) {
    auto const amount{narrow16(divide(animation.values[i] * 16384, limits[i]))};
    for(uint32_t j{0}; j < 3; ++j) {
      auto const out{0x481d18 + j * 4};
      e.put(out, int64_t{e.get(out)} + flight::detail::scaled(e.get(0x463868 + i * 12 + j * 4), amount, 14));
    }
  }
}

void player_aircraft::initialise(vector3i const &position, int16_t const heading, uint32_t const definition,
  uint32_t const descriptor, uint32_t const route, int16_t const waypoint, uint32_t const leader) {
  for(uint32_t j{0}; j < 24; ++j) {
    e.put<uint8_t>(0x462a30 + j, 0);
  }
  reset_input();
  std::array<uint32_t, 7> const dynamics{0x405260, 0x405650, 0x405650, 0x405650, 0x406460, 0x4067a0, 0x406980};
  for(uint32_t j{0}; j < dynamics.size(); ++j) {
    e.put<uint32_t>(0x462430 + j * 4, dynamics[j]);
  }
  flight::detail::aerodynamic_initialise(environment);
  for(uint32_t j{0}; j < 5; ++j) {
    e.put(0x463850 + j * 4, j < 3 ? 0 : 32);
  }
  for(uint32_t p : {0x4820e0U, 0x463824U, 0x463828U, 0x46382cU}) {
    e.put(p, 0);
  }
  e.put<uint16_t>(0x463820, 0);
  e.put(0x463818, 128);
  e.put(0x46381c, 128);
  e.put(address + 4, int64_t{e.get(address + 4)} + 3);
  std::array<uint8_t, 68> descriptor_bytes;
  for(uint32_t j{0}; j < descriptor_bytes.size(); ++j) {
    descriptor_bytes[j] = e.get<uint8_t>(descriptor + j);
  }
  for(uint32_t j{0}; j < 48; ++j) {
    e.put<uint8_t>(address + 0x182 + j, descriptor_bytes[20 + j]);
  }
  initialise_aircraft(e, address, position, heading, definition, descriptor_bytes, route, waypoint, leader, data, weapons);
  bool const f15{descriptor_bytes[3] == f15_aircraft_type};
  if(f15) {
    // The preallocated player actor starts with the Su-27 exterior.
    e.put<uint32_t>(address + 0x7f, e.get<uint32_t>(definition));
    environment.configure_f15(data.editor_image, e.get(definition + 0x3b));
  }
  std::vector<flight::detail::payload_load> payloads;
  if(descriptor_bytes[7] > 12) {
    throw format_error{"too many player payloads"};
  }
  for(uint32_t j{0}; j < descriptor_bytes[7]; ++j) {
    if(auto const weapon{e.get<uint32_t>(address + 0x12b + j * 6)}) {
      payloads.push_back({e.get<uint16_t>(address + 0x129 + j * 6), e.get(weapon + 30), e.get<uint8_t>(weapon + 34)});
    }
  }
  flight::detail::player_state state;
  auto const storage{e.mutable_bytes(address, state.data.size())};
  std::copy(storage.begin(), storage.end(), state.data.begin());
  flight::detail::initialise_flight(state, environment, e.get(descriptor + 12), payloads);
  std::copy(state.data.begin(), state.data.end(), storage.begin());
  e.put<uint16_t>(0x481b58, 35);
  e.put<uint16_t>(0x481b5a, 0);
  e.put<int16_t>(0x481b5c, 3);
  e.put<int16_t>(0x481b5e, 6);
  reset_sensors();
  flight::detail::initialise_navigation(state_record{e.mutable_bytes(0x482090, 76)}, environment);
  update_actuators();
  radio_member(0);
  e.put(0x462428, 1);
  e.put<uint16_t>(0x463820, (e.get<uint16_t>(0x463820) & 0x7fff) | 0x800);
  if(!f15 && e.get<uint16_t>(0x464414) && !e.get(0x463ce0)) {
    e.put<uint32_t>(address + 0x7f, 255);
  }
}

} // namespace flanker::simulation::detail
