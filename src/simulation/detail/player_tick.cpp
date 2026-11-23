#include <algorithm>
#include "flight/controller.h"
#include "flight/detail/navigation.h"
#include "player_aircraft.h"
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation::detail {

void player_aircraft::automatic_control() {
  flight::controller control;
  control.enabled = e.get<uint16_t>(0x481b58);
  control.active = e.get<uint16_t>(0x481b5a);
  control.bank_gain = e.get<int16_t>(0x481b5c);
  control.pitch_gain = e.get<int16_t>(0x481b5e);
  control.target_pitch = e.get<int16_t>(0x481b60);
  control.target_bank = e.get<int16_t>(0x481b62);
  for(uint32_t j{0}; j < 4; ++j) {
    control.correction[j] = e.get<int16_t>(0x481b68 + j * 2);
    control.output[j] = e.get<int16_t>(0x481b70 + j * 2);
  }
  control.target_altitude = e.get(0x481b78);
  flight::controls manual;
  manual.pitch = e.get<int16_t>(0x462a34);
  manual.roll = e.get<int16_t>(0x462a36);
  manual.rudder = e.get<int16_t>(0x462a38);
  manual.throttle = e.get<int16_t>(0x462a3a);
  flight::controller_sample const sample{e.get<uint32_t>(0x481d34), e.get<uint32_t>(0x4820e0), e.get(address + 0x29), e.get(address + 0x1b2), e.get(address + 0x1b6), e.get(address + 0x1ec), e.get(address + 0x1f4), e.get(address + 0x91), e.get<int16_t>(address + 0xf3), e.get<int16_t>(address + 0xf7), e.get<int16_t>(address + 0xeb), e.get<int16_t>(address + 0x21e), environment.motion.flight_model, e.get(address + 0x328), e.get(0x463b74)};
  control.update(manual, sample, data.trigonometry);
  e.put<uint16_t>(0x481b58, control.enabled);
  e.put<uint16_t>(0x481b5a, control.active);
  e.put<int16_t>(0x481b60, control.target_pitch);
  e.put<int16_t>(0x481b62, control.target_bank);
  for(uint32_t j{0}; j < 4; ++j) {
    e.put<int16_t>(0x481b68 + j * 2, control.correction[j]);
    e.put<int16_t>(0x481b70 + j * 2, control.output[j]);
  }
  e.put(0x481b78, control.target_altitude);
  e.put<int16_t>(0x462a34, manual.pitch);
}

void player_aircraft::navigation_tick() {
  flight::detail::update_navigation(state_record{e.mutable_bytes(0x482090, 76)}, environment);
}
void player_aircraft::next_navigation() {
  flight::detail::next_navigation_mode(state_record{e.mutable_bytes(0x482090, 76)}, environment);
}

bool player_aircraft::ground_warning() const {
  using flight::detail::mul;
  if(e.get(address + 0x1ba) > 2000 || e.get<int16_t>(address + 0x97) > -14) {
    return false;
  }
  auto const lift{std::clamp(mul(e.get(address + 0x320), 6250) >> 12, 64, 704)};
  auto const recovery{std::max(0, divide(mul(lift - e.get<int16_t>(address + 0x2f6), 60), lift))};
  auto const bank{e.get(address + 0x1b2)};
  auto const absolute{bank < 0 ? narrow32(-int64_t{bank}) : bank};
  auto const descent{mul(-16 - (absolute >> 10) - recovery, e.get<int16_t>(address + 0x97)) >> 5};
  auto const radius{divide(shift_left(e.get(address + 0x91), 10), shift_left(mul(e.get(address + 0x1e4), lift), 2) >> 9)};
  auto const vertical{e.get<int16_t>(address + 0x21e)};
  auto const square{mul(mul(16384 - (vertical * vertical >> 14), radius) >> 14, radius)};
  auto const clearance{narrow32(int64_t{radius} - integer_sqrt(static_cast<uint32_t>(square)) + descent + 30)};
  return clearance > e.get(address + 0x1ba);
}

void player_aircraft::cobra() {
  auto const pressure{e.get(address + 0x30c)};
  if(e.get(address + 0x1d8) == 1 && pressure > 500 && pressure < 1200 && e.get<int16_t>(address + 0xf1) < 3481 && !(e.get(0x481d34) & 384) && !(e.get(0x4820e0) & 192)) {
    auto const amount{divide(flight::detail::mul(pressure, 20), e.get(address + 0x91))};
    e.put(0x46244c, amount);
    e.put(address + 0x1d8, 5);
    e.put(address + 0x1ec, amount);
    e.put(address + 0x1d0, 0);
    e.put<uint16_t>(0x465964, 0);
  }
}

void player_aircraft::depart_flight() {
  e.put<int16_t>(address + 0xf3, 204);
  e.put(address + 0x1d8, 6);
  for(uint32_t j{0}; j < 3; ++j) {
    e.put<int16_t>(address + 0x2f4 + j * 2, 0);
  }
  e.put(address + 0x1e0, 0);
  e.put(address + 0x1dc, 0);
}

int32_t player_aircraft::main_tick() {
  int32_t result{0};
  if(e.get(address + 0x83) > 0) {
    if(!e.get<uint8_t>(0x47babc) && (e.get<uint16_t>(0x462a30) & 0xf000)) {
      std::array<int32_t, 4> const keys{0x4b, 0x4d, 0x48, 0x50};
      for(uint32_t j{0}; j < keys.size(); ++j) {
        if(e.get<uint16_t>(0x462a30) & (0x1000U << j)) {
          call(player_request::camera_key, {keys[j]});
        }
      }
      e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) & 4095);
    }
    if(e.get<uint16_t>(0x462a30) & 0x300) {
      if(e.get<uint16_t>(0x462a30) & 0x100) {
        system_key(0x2e);
      }
      if(e.get<uint16_t>(0x462a30) & 0x200) {
        system_key(0x30);
      }
      e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) & ~0x300U);
    }
    result = systems_tick();
  }
  if(e.get<uint16_t>(address + 0x109)) {
    update_actuators();
  }
  flight::detail::player_state state;
  auto const storage{e.mutable_bytes(address, state.data.size())};
  std::ranges::copy(storage, state.data.begin());
  auto const approach{e.get<uint32_t>(0x482094)};
  environment.home_distance = approximate_distance(ai_difference(e.vector<int32_t>(address + 0x25), e.vector<int32_t>(approach + 0x1c)));
  std::array<uint32_t, 2> const engine_trails{e.get<uint32_t>(0x4623e0), e.get<uint32_t>(0x4623e4)};
  flight::detail::preparation(state, environment);
  if(!result) {
    result = state.get(0x1ba) < 0 ? environment.impact() : flight::detail::dynamics(state, environment);
  }
  std::ranges::copy(state.data, storage.begin());
  for(auto const &event : environment.events) {
    if(event.kind == flight::detail::event_kind::sound) {
      call(player_request::sound, {event.first, event.second});
    } else if(event.kind == flight::detail::event_kind::mission_event) {
      call(player_request::group_departure, {event.first, event.second});
    } else if(release_engine_trail) {
      if(event.first < 0 || event.first > 1) {
        throw format_error{"invalid detached engine trail"};
      }
      release_engine_trail(engine_trails[static_cast<size_t>(event.first)]);
    } else {
      call(player_request::detach_engine_effect, {event.first});
    }
  }
  environment.events.clear();
  if(result == 2) {
    if(!e.get(0x46382c)) {
      call(player_request::crash_feedback);
    }
    call(player_request::flight_completed);
    auto const status{e.get(0x47bac0)};
    if(status == 2 || status == 3 || status == 6 || status == 9) {
      call(player_request::crash_effect);
    }
  }
  return result;
}

void player_aircraft::movement_step(bool const fine) {
  flight::detail::player_state state;
  auto const storage{e.mutable_bytes(address, state.data.size())};
  std::ranges::copy(storage, state.data.begin());
  auto motion{environment.motion};
  motion.side_coefficient = e.get(0x463ca8);
  motion.rudder = e.get<int16_t>(0x481b74);
  motion.ground_height = e.get(0x463b84);
  motion.ground_origin = e.get(0x463b88);
  motion.wheel_offset = e.vector<int16_t>(0x463b8c);
  flight::detail::movement(state, motion, fine);
  std::ranges::copy(state.data, storage.begin());
}

} // namespace flanker::simulation::detail
