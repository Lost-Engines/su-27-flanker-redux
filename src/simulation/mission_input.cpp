#include "render/detail/special_views.h"
#include "render/detail/tactical_map.h"
#include "simulation/detail/mission_runtime_state.h"

namespace flanker::simulation {

void mission_runtime::implementation::aircraft_camera_key(uint32_t camera, uint8_t code) {
  if(!playback || !playback->manual_camera) {
    keys.camera_key(camera, code);
  }
}

void mission_runtime::implementation::connect_input() {
  head.reference = [this](uint32_t slot, uint32_t value){e.reference(slot, value);};
  head.nearest_airport = [this](vector3i const &position){return airports.nearest(position).identifier;};
  keys.system_key = [this](uint32_t code){player.system_key(code);};
  keys.reload_payload = [this]{
    std::array<std::array<uint16_t, 2>, 12> pairs;
    for(uint32_t i{0}; i < pairs.size(); ++i) {
      pairs[i] = {e.get<uint16_t>(0x481ed2 + i * 4), e.get<uint16_t>(0x481ed4 + i * 4)};
    }
    auto const loaded{payloads::load(pairs, weapons)};
    e.put<uint16_t>(0x481e6d, loaded.changed);
    for(uint32_t i{0}; i < loaded.slots.size(); ++i) {
      auto const &slot{loaded.slots[i]};
      e.put<int16_t>(0x481e79 + i * 6, slot.quantity);
      e.put<uint32_t>(0x481e7b + i * 6, slot.weapon ? weapons.at(slot.weapon).address : 0);
    }
  };
  keys.refill_countermeasures = [this]{
    for(uint32_t i{0}; i < 5; ++i) {
      e.put(0x463850 + i * 4, i < 3 ? 0 : 32);
    }
  };
  keys.jettison = [this]{return deployment.jettison(0x481e6d, player_address);};
  keys.smoke = [this]{
    if(!e.get<uint32_t>(0x4621a0) && !e.get<uint32_t>(0x4621a4)) {
      auto const first{make_trail(player_address, 12, 2, 0, 0, false, e.vector(0x4638c8))};
      e.put<uint32_t>(0x4621a0, first);
      auto const second{make_trail(player_address, 9, 2, 0, 0, false, e.vector(0x4638d0))};
      e.put<uint32_t>(0x4621a4, second);
      e.register_actor(first);
      e.register_actor(second);
    } else {
      for(uint32_t slot : {0x4621a0U, 0x4621a4U}) {
        if(auto const p = e.get<uint32_t>(slot)) {
          e.reference(p + 0xb7, 0);
        }
        e.put<uint32_t>(slot, 0);
      }
    }
  };
  keys.sound_options = [this]{record(runtime_event::kind::settings, {0});};
  keys.calibrate = [this]{record(runtime_event::kind::settings, {1});};
  keys.switch_camera = [this]{
    auto const camera{e.get<uint32_t>(0x46596c)};
    auto const old{e.get<uint32_t>(0x465970)};
    flanker::detail::leave_special_view(e, old);
    flanker::detail::enter_special_view(e, camera);
    // October keeps the tracked aircraft while an external shot is on screen.
    if(old == 0x51ae94 && camera != old && e.showcase != demo_edition::windows) {
      head.select(1);
    }
    if(camera == 0x51ae94) {
      head.select(0);
    }
    auto const flags{e.get<uint8_t>(0x465960)};
    e.put<uint8_t>(0x465960, camera == 0x51ae94 ? flags | 2 : flags & ~2);
    e.put<uint32_t>(0x465970, camera);
    record(runtime_event::kind::camera_input, {0, narrow32(camera), 0, e.get(0x462da0)});
  };
  keys.next_camera = [this](uint32_t camera){
    flanker::detail::repeat_special_view(e, camera);
    record(runtime_event::kind::camera_input, {1, narrow32(camera), 0, e.get(0x462da0)});
  };
  keys.camera_key = [this](uint32_t camera, uint8_t code){
    if(camera == 0x51ae94) {
      // The demo's recorded vertical keypad directions predate the SCE layout.
      // Manual camera input and flight takeover keep the current controls.
      if(scenario.showcase != demo_edition::none && playback && !playback->manual_camera) {
        if(code >= 0x47 && code <= 0x49) {
          code += 8;
        } else if(code >= 0x4f && code <= 0x51) {
          code -= 8;
        }
      }
      head.select(code);
    } else if(camera == 0x484e20) {
      flanker::detail::tactical_map_state{e}.key(code);
    } else {
      record(runtime_event::kind::camera_input, {2, narrow32(camera), code, e.get(0x462da0)});
    }
  };
  keys.lower_view = [this](uint8_t code){
    if(code == 0x52 && e.get<uint8_t>(0x4659b0) && e.get<uint32_t>(0x465978) == 0x51ae94) {
      e.put<uint8_t>(0x4659b0, 0);
      e.put<int16_t>(0x4659b4, e.get<int16_t>(0x4631a0));
      e.put<int16_t>(0x4659b8, e.get<int16_t>(0x4631a4));
      e.put<uint8_t>(0x4659bc, e.get<uint8_t>(0x4631b4));
      e.put<uint32_t>(0x4659ac, e.get<uint32_t>(0x46596c));
      e.put<uint32_t>(0x46596c, 0x51ae94);
      keys.switch_camera();
      head.select(0x52);
    } else if(code == 0xd2 && !e.get<uint8_t>(0x4659b0)) {
      e.put<uint8_t>(0x4659b0, 1);
      e.put<uint32_t>(0x46596c, e.get<uint32_t>(0x4659ac));
      if(e.get<uint32_t>(0x46596c) == 0x51ae94) {
        e.put<int16_t>(0x4631a0, e.get<int16_t>(0x4659b4));
        e.put<int16_t>(0x4631a4, e.get<int16_t>(0x4659b8));
        e.put<uint8_t>(0x4631b4, e.get<uint8_t>(0x4659bc));
      }
      keys.switch_camera();
      keys.camera_key(e.get<uint32_t>(0x465970), 0);
    }
  };
}

void mission_runtime::implementation::read_input() {
  input.held = e.get<uint8_t>(0x462a42);
  input.trim_held = e.get<uint8_t>(0x462a43);
  input.throttle = e.get<int16_t>(0x462a3a);
  input.trim_roll = e.get<int16_t>(0x462a3c);
  input.trim_pitch = e.get<int16_t>(0x462a3e);
  input.trim_rudder = e.get<int16_t>(0x462a40);
}

} // namespace flanker::simulation
