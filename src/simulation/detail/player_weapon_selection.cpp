#include <array>
#include "player_sensors.h"

namespace flanker::simulation::detail {

void player_sensors::weapon_direction() {
  int32_t const yaw{get<int16_t>(0x78)};
  int32_t const pitch{get<int16_t>(0x7a)};
  int32_t const c{sine(pitch + 4096, sin)};
  e.set_vector(s + 0xbc, vector3s{narrow16(sine(yaw + 4096, sin) * c >> 14), narrow16(sine(pitch, sin)), narrow16(sine(yaw, sin) * c >> 14)});
}
void player_sensors::reset_weapon() {
  put<uint8_t>(0xd5, 11);
  put<int16_t>(0x9a, 0);
  put(0x96, e.get(0x462b70));
  for(auto off : {0x82U, 0x80U, 0x70U, 0x6eU, 0x7aU, 0x78U, 0xb8U, 0xd0U}) {
    put<int16_t>(off, 0);
  }
  e.reference(s + 0x5a, 0);
  put<int16_t>(0xba, 455);
  auto const available{get<uint16_t>(0xd2)};
  if(available) {
    auto const mode{e.get(0x481d2c)};
    auto const code{e.get(e.get<uint32_t>(0x481e6f) + 1)};
    if(mode != 3) {
      if((code >> 8) == 1) {
        put<uint16_t>(0xd0, available);
        put<uint8_t>(0xd5, 6);
      } else if((code >> 8) == 4) {
        if(mode == 4 || (mode == 5 && !(get<uint16_t>(0) & 0x50) && !(e.get<uint32_t>(0x4820e0) & 1024))) {
          if(code == 0x411 || code == 0x412 || code == 0x414) {
            put<uint8_t>(0xd5, 2);
          }
        } else {
          put<uint8_t>(0xd5, 1);
        }
      }
    } else {
      switch(code) {
      case 0x100:
      case 0x320:
        put<uint16_t>(0xd0, available);
        put<uint8_t>(0xd5, 7);
        break;
      case 0x220:
      case 0x221:
      case 0x223:
        put<uint16_t>(0xd0, available);
        put<uint8_t>(0xd5, (get<uint16_t>(0) & 4) ? 9 : 8);
        break;
      case 0x222:
        put<uint8_t>(0xd5, 10);
        put<int16_t>(0x9a, 4);
        put<int16_t>(0x7a, -455);
        put<int16_t>(0xba, 0);
        break;
      case 0x425:
        put<uint8_t>(0xd5, 3);
        put<int16_t>(0x9a, 4);
        break;
      case 0x426:
        put<uint8_t>(0xd5, 3);
        put<int16_t>(0x9a, 1);
        break;
      case 0x428:
        put<uint8_t>(0xd5, 3);
        break;
      case 0x467:
        put<uint8_t>(0xd5, 5);
        put<int16_t>(0x9a, 512);
        break;
      case 0x489:
      case 0x48a:
        put<uint8_t>(0xd5, 4);
        break;
      default:
        break;
      }
    }
  }
  weapon_direction();
}
uint16_t player_sensors::select_slot(int32_t const index) {
  put<int16_t>(0xd0, 0);
  put<int16_t>(0xd2, 0);
  put<int16_t>(0xce, 0);
  if(index >= 0 && index < slots()) {
    auto const definition{e.get<uint32_t>(0x481e7b + static_cast<uint32_t>(index) * 6)};
    if(definition) {
      e.put<int16_t>(0x481e73, index);
      e.put<uint32_t>(0x481e6f, definition);
      for(int i{0}; i < slots(); ++i) {
        uint32_t const slot{0x481e79 + static_cast<uint32_t>(i) * 6};
        if(e.get<uint32_t>(slot + 2) == definition && e.get<uint16_t>(slot)) {
          put<uint16_t>(0xd2, get<uint16_t>(0xd2) | (1 << i));
          put<uint16_t>(0xce, get<uint16_t>(0xce) + e.get<uint16_t>(slot));
        }
      }
      if((e.get<uint32_t>(definition + 1) & 0xffffff00U) != 0x400) {
        put<uint16_t>(0xd0, get<uint16_t>(0xd2));
      }
      return get<uint16_t>(0xd2);
    }
  }
  e.put<int16_t>(0x481e73, 0);
  e.put<uint32_t>(0x481e6f, 0);
  return 0;
}
uint16_t player_sensors::select_class(int32_t const code) {
  int const mask{(static_cast<uint32_t>(code) & 0xfffff80fU) ? -1 : 0x7f0};
  int const pattern{code & mask};
  for(int i{0}; i < slots(); ++i) {
    auto const def{e.get<uint32_t>(0x481e7b + static_cast<uint32_t>(i) * 6)};
    if(def && (e.get(def + 1) & mask) == pattern && select_slot(i)) {
      return get<uint16_t>(0xd2);
    }
  }
  e.put<uint32_t>(0x481e6f, 0);
  put<int16_t>(0xd0, 0);
  put<int16_t>(0xd2, 0);
  put<int16_t>(0xce, 0);
  return 0;
}
bool player_sensors::next_weapon() {
  put<int16_t>(0xd2, 0);
  put<int16_t>(0xd0, 0);
  e.put<uint32_t>(0x481e6f, 0);
  int wraps{0};
  int const count{slots()};
  for(int guard{0}; guard < count * 2 + 3; ++guard) {
    int index{narrow16(e.get<int16_t>(0x481e73) + 1)};
    if(index >= count) {
      index = 0;
      e.put<int16_t>(0x481e73, index);
      if(wraps++) {
        return false;
      }
    }
    e.put<int16_t>(0x481e73, index);
    if(index < 0 || index >= 12) {
      throw format_error{"weapon selection index outside payloads"};
    }
    auto const def{e.get<uint32_t>(0x481e7b + static_cast<uint32_t>(index) * 6)};
    if(!def) {
      continue;
    }
    int first{0};
    while(first < index && e.get<uint32_t>(0x481e7b + static_cast<uint32_t>(first) * 6) != def) {
      ++first;
    }
    if(first == index && select_slot(first)) {
      return true;
    }
  }
  throw format_error{"unbounded weapon selection"};
}
void player_sensors::cycle_weapon() {
  e.reference(s + 0x5a, 0);
  if(get<uint16_t>(0) & 8) {
    select_slot(0);
    reset_weapon();
    return;
  }
  if(next_weapon()) {
    int const initial{e.get<int16_t>(0x481e73)};
    int const mode{e.get(0x481d2c)};
    bool found{false};
    for(int guard{0}; guard < 16; ++guard) {
      auto const def{e.get<uint32_t>(0x481e6f)};
      auto const code{e.get<uint32_t>(def + 1)};
      if((mode == 3 && (code & 0xe0)) || ((mode == 1 || mode == 2 || mode == 4 || mode == 5) && (code & 0x7f0) == 0x410)) {
        found = true;
        break;
      }
      if(mode < 1 || mode > 5) {
        break;
      }
      next_weapon();
      if(e.get<int16_t>(0x481e73) == initial) {
        break;
      }
    }
    if(!found) {
      select_slot(-1);
    }
  }
  reset_weapon();
}
void player_sensors::default_weapon() {
  if(get<uint16_t>(0) & 8) {
    select_class(0x100);
  } else {
    auto const mode{e.get(0x481d2c)};
    if(mode == 3) {
      for(auto code : {0x320, 0x220, 0x420, 0x467, 0x480, 0x40b}) {
        if(select_class(code)) {
          break;
        }
      }
    } else if(mode == 1) {
      for(auto code : {0x413, 0x412, 0x411, 0x414}) {
        if(select_class(code)) {
          break;
        }
      }
    } else if(mode == 2 || mode == 4 || mode == 5) {
      for(auto code : {0x412, 0x411, 0x414, 0x413}) {
        if(select_class(code)) {
          break;
        }
      }
    }
  }
  reset_weapon();
}
void player_sensors::mode_changed() {
  put<uint16_t>(0, get<uint16_t>(0) & ~32);
  clear_radar();
  auto const mode{e.get(0x481d2c)};
  if(get<uint16_t>(0) & 8) {
    select_class(0x100);
    if(mode != 3) {
      put<uint8_t>(0xd4, 0);
    }
    reset_weapon();
    return;
  }
  if(mode == 1) {
    put<uint8_t>(0xd4, 1);
  } else if(mode == 2 || mode == 5) {
    put<uint8_t>(0xd4, 2);
  } else if(mode == 3) {
    if(get<uint8_t>(0xd4) != 5 && get<uint8_t>(0xd4) != 6) {
      put<uint8_t>(0xd4, 4);
    }
  } else if(mode == 4) {
    put<uint8_t>(0xd4, 0);
  }
  default_weapon();
}

} // namespace flanker::simulation::detail
