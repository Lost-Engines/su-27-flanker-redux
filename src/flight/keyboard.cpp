#include "keyboard.h"
#include <algorithm>
#include <cstdlib>
#include "math/fixed.h"

namespace flanker::flight {

void keyboard::modifier(uint32_t const mask) {
  auto const value{e.get<uint32_t>(0x462da0) & mask};
  e.put<uint32_t>(0x462da0, value);
  if(!value) {
    e.put<uint8_t>(0x462a43, e.get<uint8_t>(0x462a43) & 0xc0);
  }
}

void keyboard::stores() {
  if(e.get(0x481f28) == 0) {
    if(e.get(0x481de1) != 0 || !(e.get<uint8_t>(0x463821) & 16)) {
      return;
    }
    reload_payload();
    e.put(0x482074, narrow32(int64_t{e.get(0x463c80)} + e.get(0x463b70)));
    auto const layout{e.get<uint32_t>(0x481e75)};
    auto const count{e.get<int16_t>(layout)};
    if(count < 0 || count > 12) {
      throw format_error{"invalid payload layout in keyboard handler"};
    }
    for(uint32_t i{0}; i < static_cast<uint32_t>(count); ++i) {
      auto const definition{e.get<uint32_t>(0x481e7b + i * 6)};
      if(definition) {
        auto const quantity{e.get<uint16_t>(0x481e79 + i * 6)};
        e.put(0x482074, narrow32(int64_t{e.get(0x482074)} + int64_t{quantity} * e.get(definition + 30) * 1024));
        e.put(0x463ce0, narrow32(int64_t{e.get(0x463ce0)} + quantity * e.get<uint8_t>(definition + 34)));
      }
    }
    refill_countermeasures();
    e.put(0x482078, e.get(0x482074) >> 12);
    e.put(0x48207c, divide(narrow32(int64_t{e.get<uint32_t>(0x463b70) & 0xfffff000U} * 4), e.get(0x482078)));
    e.put<uint16_t>(0x463820, e.get<uint16_t>(0x463820) & 0xefff);
    e.put<uint8_t>(0x481df1, e.get<uint8_t>(0x481df1) | 32);
    e.put<uint8_t>(0x482860, e.get<uint8_t>(0x482860) | 64);
  } else {
    if(narrow16(std::abs(e.get<int16_t>(0x481e43))) >= 204 || narrow16(std::abs(e.get<int16_t>(0x481e3b))) >= 910) {
      return;
    }
    auto const [mask, count]{jettison()};
    e.put<uint8_t>(0x463821, e.get<uint8_t>(0x463821) | 16);
    if(mask & e.get<uint16_t>(0x481c52)) {
      e.put<uint16_t>(0x481c52, e.get<uint16_t>(0x481c52) & ~mask);
      e.put<uint16_t>(0x481c50, e.get<uint16_t>(0x481c50) & ~mask);
      e.put<int16_t>(0x481c4e, narrow16(e.get<int16_t>(0x481c4e) - count));
    }
  }
}

void keyboard::event(uint32_t const raw_code) {
  auto const code{static_cast<uint8_t>(raw_code)};
  auto const modifiers{e.get<uint32_t>(0x462da0)};
  switch(code) {
  case 0x1d:
  case 0x38:
    e.put<uint32_t>(0x462da0, modifiers | 16);
    return;
  case 0x6a:
  case 0x75:
    e.put<uint32_t>(0x462da0, modifiers | 32);
    return;
  case 0x2a:
    e.put<uint32_t>(0x462da0, modifiers | 1);
    return;
  case 0x36:
    e.put<uint32_t>(0x462da0, modifiers | 2);
    return;
  case 0x9d:
  case 0xb8:
    modifier(~16U);
    return;
  case 0xea:
  case 0xf5:
    modifier(~32U);
    return;
  case 0xaa:
    e.put<uint32_t>(0x462da0, modifiers & ~1U);
    return;
  case 0xb6:
    if(modifiers & 2) {
      e.put<uint32_t>(0x462da0, (modifiers & ~2U) | 0x1000);
    }
    return;
  default:
    break;
  }
  if((modifiers & 0x1000) && (code & 128)) {
    e.put<uint32_t>(0x462da0, modifiers & ~0x1000U);
    return;
  }
  bool const active{e.get(0x462428) && !(e.get<uint8_t>(0x463821) & 128) && e.get(0x481dd3) > 0};
  auto const trim{[&](uint8_t bit, bool down){
    auto const old{e.get<uint8_t>(0x462a43)};
    e.put<uint8_t>(0x462a43, down ? old | bit : old & ~bit);
  }};
  if(modifiers & 48) {
    switch(code) {
    case 0x10:
      e.put(0x462da0, 0);
      e.put(0x47bac0, 7);
      return;
    case 0x11:
      if(active) {
        stores();
      }
      return;
    case 0x12:
      if(active) {
        system_key(0x2c);
      }
      return;
    case 0x14:
      e.put<int16_t>(0x462a3c, 0);
      e.put<int16_t>(0x462a3e, 0);
      e.put<int16_t>(0x462a40, 0);
      return;
    case 0x17:
      if(active) {
        system_key(0x2d);
      }
      return;
    case 0x1e:
      if(!(e.get<uint8_t>(0x482860) & 4) && e.get<uint16_t>(0x462ba8) < 128 && e.get(0x462bac) < 15) {
        auto const speed{e.get<uint16_t>(0x462ba8)};
        e.put<uint16_t>(0x462ba8, static_cast<uint16_t>(speed + std::min<uint16_t>(speed, 4)));
      }
      return;
    case 0x1f:
      sound_options();
      return;
    case 0x21:
      if(active && (e.get<uint8_t>(0x481e57) & 2)) {
        system_key(raw_code);
      }
      return;
    case 0x24:
      e.put<uint32_t>(0x47baac, e.get<uint32_t>(0x47baac) ^ 8);
      return;
    case 0x27:
      trim(4, true);
      return;
    case 0x2c:
      trim(16, true);
      return;
    case 0x2d:
      trim(32, true);
      return;
    case 0x2e:
      calibrate();
      return;
    case 0x2f:
      if(active) {
        system_key(0x2f);
      }
      return;
    case 0x30:
      if(active && (e.get<uint8_t>(0x481e57) & 4)) {
        system_key(raw_code);
      }
      return;
    case 0x32:
      e.put<uint8_t>(0x463821, e.get<uint8_t>(0x463821) ^ 8);
      return;
    case 0x33:
      trim(1, true);
      return;
    case 0x34:
      trim(8, true);
      return;
    case 0x35:
      trim(2, true);
      return;
    case 0xa7:
      trim(4, false);
      return;
    case 0xac:
      trim(16, false);
      return;
    case 0xad:
      trim(32, false);
      return;
    case 0xb3:
      trim(1, false);
      return;
    case 0xb4:
      trim(8, false);
      return;
    case 0xb5:
      trim(2, false);
      return;
    default:
      break;
    }
  } else if(active) {
    auto const held{[&](uint16_t bit, bool down){
      auto const old{e.get<uint16_t>(0x462a32)};
      e.put<uint16_t>(0x462a32, down ? old | bit : old & ~bit);
    }};
    auto const axis{[&](uint8_t bit, bool down){
      auto const old{e.get<uint8_t>(0x462a42)};
      e.put<uint8_t>(0x462a42, down ? old | bit : old & ~bit);
    }};
    switch(code) {
    case 1:
      e.put(0x462da0, 0);
      e.put(0x47bac0, 7);
      break;
    case 2:
    case 3:
    case 4:
    case 5:
    case 6:
    case 7:
      held(64, true);
      e.put(0x481d2c, code - 2);
      break;
    case 0x0b:
    case 0x0e:
    case 0x3a:
      held(2, true);
      break;
    case 0x0c:
    case 0x0d:
      {
      auto const p{e.get(0x481d2c) == 3 && (e.get<uint16_t>(0x481b80) & 16) ? 0x481c1cU : 0x483108U};
      e.put<int16_t>(p, narrow16(e.get<int16_t>(p) + (code == 0x0c ? 1 : -1)));
      break;
    }
    case 0x0f:
      held(16, true);
      break;
    case 0x10:
    case 0x11:
    case 0x12:
    case 0x17:
    case 0x18:
    case 0x19:
    case 0x1a:
    case 0x1b:
    case 0x1e:
    case 0x22:
    case 0x23:
    case 0x25:
    case 0x26:
    case 0x2e:
    case 0x67:
    case 0x6f:
    case 0x72:
    case 0x73:
    case 0x91:
    case 0xa6:
      system_key(raw_code);
      break;
    case 0x21:
      if(!(modifiers & 3) || !(e.get<uint8_t>(0x481e57) & 2)) {
        system_key(raw_code);
      }
      break;
    case 0x27:
      held(0x4000, true);
      break;
    case 0x28:
      e.put<uint16_t>(0x462a32, e.get<uint16_t>(0x462a32) & 0x0fff);
      break;
    case 0x29:
      held(32, true);
      break;
    case 0x2c:
      axis(64, true);
      break;
    case 0x2d:
      axis(128, true);
      break;
    case 0x30:
      if(!(modifiers & 3) || !(e.get<uint8_t>(0x481e57) & 4)) {
        system_key(raw_code);
      }
      break;
    case 0x32:
      e.put<int16_t>(0x481d3c, 0);
      e.put(0x481d3e, 0);
      e.put(0x481d42, 0);
      e.put(0x481d46, 0);
      break;
    case 0x33:
      held(0x1000, true);
      break;
    case 0x34:
      held(0x8000, true);
      break;
    case 0x35:
      held(0x2000, true);
      break;
    case 0x39:
      held(1, true);
      break;
    case 0x4a:
      axis(32, true);
      break;
    case 0x4e:
      axis(16, true);
      break;
    case 0x68:
      axis(4, true);
      break;
    case 0x6b:
      axis(1, true);
      break;
    case 0x6d:
      axis(2, true);
      break;
    case 0x70:
      axis(8, true);
      break;
    case 0x69:
      {
      auto const value{e.get<int16_t>(0x462a3a)};
      for(auto v : {819, 3560, 3750, 4096}) {
        if(value < v) {
          e.put<int16_t>(0x462a3a, static_cast<int16_t>(v));
          break;
        }
      }
      break;
    }
    case 0x71:
      {
      auto const value{e.get<int16_t>(0x462a3a)};
      for(auto v : {3750, 3560, 819, 0}) {
        if(value > v) {
          e.put<int16_t>(0x462a3a, static_cast<int16_t>(v));
          break;
        }
      }
      break;
    }
    case 0x8b:
    case 0x8e:
    case 0xba:
      held(2, false);
      break;
    case 0x8f:
      held(16, false);
      break;
    case 0xa9:
      held(32, false);
      break;
    case 0xb9:
      held(1, false);
      break;
    case 0xa7:
      if(!(modifiers & 3)) {
        held(0x4000, false);
      }
      break;
    case 0xb3:
      if(!(modifiers & 3)) {
        held(0x1000, false);
      }
      break;
    case 0xb4:
      if(!(modifiers & 3)) {
        held(0x8000, false);
      }
      break;
    case 0xb5:
      if(!(modifiers & 3)) {
        held(0x2000, false);
      }
      break;
    case 0xac:
      axis(64, false);
      break;
    case 0xad:
      axis(128, false);
      break;
    case 0xca:
      axis(32, false);
      break;
    case 0xce:
      axis(16, false);
      break;
    case 0xe8:
      axis(4, false);
      break;
    case 0xeb:
      axis(1, false);
      break;
    case 0xed:
      axis(2, false);
      break;
    case 0xf0:
      axis(8, false);
      break;
    default:
      break;
    }
    auto const zoom{std::clamp<int16_t>(e.get<int16_t>(0x481c1c), 0, 2)};
    e.put<int16_t>(0x481c1c, zoom);
    if(e.get(0x481d2c) == 3 && zoom == 2) {
      e.put<int16_t>(0x481c2c, 0);
    }
  }
  auto const switch_if_needed{[&]{
    if(e.get<uint32_t>(0x4643f8) != 0x30314d46 && e.get<uint32_t>(0x46596c) != e.get<uint32_t>(0x465970)) {
      switch_camera();
    }
  }};
  switch(code) {
  case 0x14:
    smoke();
    break;
  case 0x1f:
    if(!(e.get<uint8_t>(0x482860) & 4)) {
      e.put<uint16_t>(0x462ba8, e.get<uint16_t>(0x462ba8) == 1 ? 0 : 1);
    }
    break;
  case 0x37:
  case 0x43:
  case 0x45:
  case 0x47:
  case 0x48:
  case 0x49:
  case 0x4b:
  case 0x4c:
  case 0x4d:
  case 0x4f:
  case 0x50:
  case 0x51:
  case 0x53:
  case 0x74:
    switch_if_needed();
    if(auto const p = e.get<uint32_t>(0x465970)) {
      camera_key(p, code);
    }
    break;
  case 0x3b:
  case 0x3c:
  case 0x3d:
  case 0x3e:
  case 0x3f:
  case 0x40:
  case 0x41:
  case 0x42:
  case 0x44:
  case 0x57:
    if(e.get<uint8_t>(0x464404) & 1) {
      switch_if_needed();
      auto const p{e.get<uint32_t>(code == 0x57 ? 0x4659a0 : 0x46588c + code * 4U)};
      e.put<uint32_t>(0x46596c, p);
      if(e.get<uint32_t>(0x465970) == p) {
        if(p) {
          next_camera(p);
        }
      } else {
        switch_if_needed();
      }
    }
    break;
  case 0x52:
  case 0xd2:
    lower_view(code);
    break;
  default:
    break;
  }
}

void keyboard::latch() {
  auto const held{e.get<uint16_t>(0x462a32)};
  auto const previous{e.get<uint16_t>(0x462a58)};
  auto const changed{static_cast<uint16_t>(held ^ previous)};
  if(changed) {
    e.put<uint16_t>(0x462a58, held);
    e.put<uint16_t>(0x462a30, (e.get<uint16_t>(0x462a30) & ~changed) | (held & changed));
  }
}

void keyboard::release_all() {
  e.put(0x462da0, 0);
  e.put<uint16_t>(0x462a42, 0);
  e.put<uint16_t>(0x462a32, 0);
  latch();
}

} // namespace flanker::flight
