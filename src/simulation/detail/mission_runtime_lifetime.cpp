#include "mission_runtime_state.h"

namespace flanker::simulation {

void mission_runtime::implementation::destroy_actor(uint32_t const a) {
  auto const type{e.get<uint32_t>(a)};
  auto const release{[&](uint32_t offset){e.reference(a + offset, 0);}};
  auto const tracker{[&](uint32_t state){
    for(int j{5}; j >= 0; --j) {
      auto const slot{state + 20 + static_cast<uint32_t>(j) * 30};
      e.reference(slot + 12, 0);
      e.reference(slot + 8, 0);
    }
  }};
  bool surface{false};
  switch(type) {
  case 0x45e4b0:
    release(0xb4);
    release(0xb0);
    break;
  case 0x45e000:
    // The smoke-switch globals are weak handles. A trail can expire after its
    // parent is retired, before the next recorded smoke toggle arrives.
    for(uint32_t slot : {0x4621a0U, 0x4621a4U}) {
      if(e.get<uint32_t>(slot) == a) {
        e.put<uint32_t>(slot, 0);
      }
    }
    release(0xb7);
    break;
  case 0x45ec58:
    release(0xa2);
    break;
  case 0x45e858:
    e.blocks.erase(e.get<uint32_t>(a + 0x17d));
    release(0x171);
    break;
  case 0x45e710:
    {
    auto const route{e.get<uint32_t>(a + 0x103)};
    if(route) {
      e.put<int16_t>(route + 16, e.get<int16_t>(route + 16) - 1);
      if(e.get<int16_t>(route + 16) <= 0) {
        // Waypoint-zero attack counts can overwrite the original route's owner
        // count. Retain its bounded storage while another aircraft or queued
        // launch still refers to it, instead of reproducing a dangling pointer.
        bool shared{e.get<uint32_t>(player_address + 0x103) == route};
        for(auto const &[p, bytes] : e.blocks) {
          if(shared) {
            break;
          }
          if(p < 0x20000000 || p == a || bytes.size() < 20) {
            continue;
          }
          binary_view const raw{bytes};
          auto const kind{raw.read<uint32_t>(0)};
          shared = (kind == 0x45e710 && bytes.size() >= 0x107 && raw.read<uint32_t>(0x103) == route)
            || (kind == 0x45e5b0 && raw.read<uint32_t>(16) == route);
        }
        if(!shared) {
          e.blocks.erase(route);
        }
      }
    }
    release(0x252);
    release(0x24e);
    release(0x24a);
    e.blocks.erase(e.get<uint32_t>(a + 0x17d));
    release(0x171);
    break;
  }
  case 0x45e2f8:
    {
    auto const mounts{e.get<uint32_t>(a + 0xe3)};
    auto const trackers{e.get<uint32_t>(a + 0xef)};
    for(int j{0}; j < e.get(a + 0xdf); ++j) {
      surface_weapons.assign(mounts + static_cast<uint32_t>(j) * 56, 0);
    }
    e.blocks.erase(mounts);
    for(int j{0}; j < e.get(a + 0xeb); ++j) {
      auto const t{trackers + static_cast<uint32_t>(j) * 204};
      for(int k{0}; k < e.get(t + 16); ++k) {
        surface_sensors.channel(t + 20 + static_cast<uint32_t>(k) * 30, 0);
      }
    }
    e.blocks.erase(trackers);
    surface = true;
    break;
  }
  case 0x45e8c0:
    release(0xcf);
    surface = true;
    break;
  case 0x45e960:
    release(0x19b);
    tracker(a + 0xcb);
    surface = true;
    break;
  case 0x45e910:
  case 0x45ea50:
    tracker(a + 0xcb);
    surface = true;
    break;
  case 0x45eaa0:
    for(int j{11}; j >= 0; --j) {
      release(0xf7 + static_cast<uint32_t>(j) * 4);
    }
    for(int j{5}; j >= 0; --j) {
      release(0xdf + static_cast<uint32_t>(j) * 4);
    }
    release(0xdb);
    surface = true;
    break;
  case 0x45e068:
  case 0x45e2a8:
  case 0x45e9b0:
  case 0x45ea00:
    surface = true;
    break;
  case 0x45e0e8:
    throw format_error{"the static player lost its permanent owner"};
  case 0x45e238:
  case 0x45e760:
  case 0x45e1e8:
  case 0x45ebb0:
  case 0x45e6c0:
  case 0x45e808:
    break;
  case 0x45e670:
    fragments.forget(a);
    break;
  default:
    throw format_error{"unknown actor destructor"};
  }
  if(surface && e.get<int16_t>(a + 0xa8) >= 0) {
    auto const table{scenery.load_cell({e.get<uint16_t>(a + 0xa4), e.get<uint16_t>(a + 0xa6)}, 0)};
    if(!table) {
      throw format_error{"destroyed scenery actor lost its cell"};
    }
    auto const slot{table + 10 + static_cast<uint32_t>(e.get<int16_t>(a + 0xa8)) * 16};
    e.put<uint32_t>(slot + 12, 0);
    e.put<uint16_t>(slot + 10, e.get(a + 0x83));
    auto const manager{e.get<uint32_t>(0x465de4)};
    e.put<int16_t>(manager + 10, e.get<int16_t>(manager + 10) - 1);
  }
  release(12);
  e.blocks.erase(a);
}

} // namespace flanker::simulation
