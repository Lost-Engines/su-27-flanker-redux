#include <bit>
#include "player_sensors.h"
#include "weapon_deployment.h"

namespace flanker::simulation::detail {

void player_sensors::initialise() {
  put<int16_t>(0xd0, 0);
  put<int16_t>(0xd2, 0);
  clear_radar();
  clear_infrared();
  e.reference(s + 0x5a, 0);
  put<uint8_t>(0xd4, 2);
  put<uint8_t>(0xd5, 11);
}
void player_sensors::clear_weapon_cues() {
  for(auto off : {0x88U, 0x80U, 0x82U, 0x70U, 0x6eU}) {
    put<int16_t>(off, 0);
  }
  put(0x90, 0);
  put<uint8_t>(0xd5, 0);
}
void player_sensors::tick(weapon_deployment &deployment, confirmed_release const *const recorded) {
  e.put<uint32_t>(0x481d30, 0);
  put<int16_t>(0x94, 0);
  switch(get<uint8_t>(0xd4)) {
  case 0:
    break;
  case 1:
    search();
    break;
  case 2:
    close_combat_search();
    break;
  case 3:
    track();
    break;
  case 4:
    ground_initialise();
    break;
  case 5:
    ground_slew();
    break;
  case 6:
    ground_track();
    break;
  default:
    throw format_error{"unknown player scanner mode"};
  }
  switch(get<uint8_t>(0xd5)) {
  case 0:
    break;
  case 1:
    air_launch_solution();
    break;
  case 2:
    infrared_boresight();
    break;
  case 3:
    ground_missile_solution();
    break;
  case 4:
    emitter_launch_solution();
    break;
  case 5:
    radar_ground_launch();
    break;
  case 6:
    air_gun_solution();
    break;
  case 7:
    ground_gun_solution();
    break;
  case 8:
    bomb_solution();
    break;
  case 9:
    release_point_solution();
    break;
  case 10:
    cluster_solution();
    break;
  case 11:
    clear_weapon_cues();
    break;
  default:
    throw format_error{"unknown player weapon mode"};
  }
  auto const events{e.get<uint16_t>(0x462a30)};
  e.put<uint16_t>(0x462a30, events & ~32);
  if((events & 32) && get<uint8_t>(0xd4) == 2) {
    if(auto const camera = e.get<uint32_t>(0x465970)) {
      camera_key(camera, 55);
    }
  }
  if(!(e.get<uint16_t>(0x462a30) & 1)) {
    return;
  }
  if(recorded ? recorded->station < 0 : (!get<int16_t>(0x94) || !get<uint16_t>(0xd0))) {
    return;
  }
  auto const definition{recorded ? recorded->selected_store : e.get<uint32_t>(0x481e6f)};
  auto const delay{e.get<uint8_t>(definition + 29)};
  auto const now{e.get(0x462b70)};
  if(!recorded && narrow16(int64_t{now} - delay - get<int16_t>(0x96)) <= 0) {
    return;
  }
  put(0x96, now);
  int const slot{recorded ? recorded->station : std::countr_zero(get<uint16_t>(0xd0))};
  if(slot >= 12) {
    throw format_error{"firing mask outside pylons"};
  }
  auto const update_slot{[&](int index){
    if(index < 0 || index >= 12) {
      throw format_error{"weapon salvo outside pylons"};
    }
    uint32_t const p{0x481e79 + static_cast<uint32_t>(index) * 6};
    if(!e.get<uint32_t>(p + 2)) {
      put<uint16_t>(0xd2, get<uint16_t>(0xd2) ^ (1 << index));
    }
    if(!e.get<uint16_t>(p)) {
      put<uint16_t>(0xd0, get<uint16_t>(0xd0) ^ (1 << index));
    }
  }};
  auto const code{e.get(definition + 1)};
  auto const kind{code >> 8};
  if(kind == 1) {
    sound(10, 0);
    deployment.release(0x481e6d, 0x481d50, slot);
    put<int16_t>(0xce, get<int16_t>(0xce) - 2);
    uint32_t const p{0x481e79 + static_cast<uint32_t>(slot) * 6};
    e.put<uint16_t>(p, e.get<uint16_t>(p) - 1);
  } else if(kind == 2 || kind == 3) {
    if(kind == 3) {
      sound(11, 0);
    }
    if(code != 0x222 && slot + 1 < 12 && e.get<uint32_t>(0x481e7b + static_cast<uint32_t>(slot + 1) * 6) == definition) {
      for(int i{slot + 1}; i < 12; ++i) {
        if(e.get<uint32_t>(0x481e7b + static_cast<uint32_t>(i) * 6) != e.get<uint32_t>(0x481e6f)) {
          break;
        }
        put<int16_t>(0xce, get<int16_t>(0xce) - 1);
        deployment.release(0x481e6d, 0x481d50, i);
        update_slot(i);
        if(!(get<uint16_t>(0) & 128)) {
          break;
        }
      }
    }
    put<int16_t>(0xce, get<int16_t>(0xce) - 1);
    deployment.release(0x481e6d, 0x481d50, slot, get<uint32_t>(0x5a));
  } else if(kind == 4) {
    put<int16_t>(0xce, get<int16_t>(0xce) - 1);
    auto target{get<uint32_t>(0x56)};
    if(!target) {
      target = get<uint32_t>(0x5a);
    }
    deployment.launch(0x481e6d, 0x481d50, recorded ? recorded->target : target, slot, recorded ? definition : 0);
    sound(11, 0);
  }
  if(get<int16_t>(0xce) <= 0) {
    default_weapon();
    return;
  }
  update_slot(slot);
}

} // namespace flanker::simulation::detail
