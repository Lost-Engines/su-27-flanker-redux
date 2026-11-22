#include "player_aircraft.h"
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation::detail {
using operation = player_request;

void player_aircraft::system_key(uint32_t const key) {
  if(e.get<uint16_t>(0x463820) & 32768) {
    return;
  }
  switch(key) {
  case 0x11:
    e.put<uint16_t>(0x481e57, e.get<uint16_t>(0x481e57) | 256);
    e.put(0x481d24, 2048);
    break;
  case 0x12:
    if(!(e.get(0x4820e0) & 4096)) {
      e.put<uint8_t>(address + 0x8c, e.get<uint8_t>(address + 0x8c) ^ 129);
    }
    break;
  case 0x17:
  case 0x18:
    {
    auto const bit{key == 0x17 ? 16U : 64U};
    auto const damage{key == 0x17 ? 1U : 4U};
    if(!(e.get<uint32_t>(0x4820e0) & damage)) {
      e.put<uint16_t>(0x481b80, e.get<uint16_t>(0x481b80) ^ bit);
      call(key == 0x17 ? operation::radar : operation::eos);
    }
    break;
  }
  case 0x19:
    if(!(e.get<uint16_t>(0x463820) & 16384) && !e.get(0x481f28) && e.get(0x481de1) > 50) {
      call(operation::sound, {8, 0});
      actuate(flight::actuator_change::toggle, 8);
      e.put<uint16_t>(0x463820, e.get<uint16_t>(0x463820) | 16384);
    }
    break;
  case 0x1e:
  case 0x23:
    {
    auto const bit{key == 0x1e ? 128U : 256U};
    auto const other{key == 0x1e ? 256U : 128U};
    if(!(e.get<uint32_t>(0x481d34) & other)) {
      e.put<uint16_t>(0x481b5a, (e.get<uint32_t>(0x481d34) & bit) ? 2 : 1);
      e.put<uint32_t>(0x481d34, e.get<uint32_t>(0x481d34) ^ bit);
    }
    break;
  }
  case 0x21:
  case 0x30:
    if(!(e.get(0x4820e0) & 16)) {
      call(operation::sound, {key == 0x21 ? 6 : 7, 0});
      actuate(flight::actuator_change::toggle, key == 0x21 ? 2 : 4);
    }
    break;
  case 0x25:
    call(operation::cobra);
    break;
  case 0x26:
    e.put<uint16_t>(0x481e57, e.get<uint16_t>(0x481e57) | 512);
    break;
  case 0x2c:
    e.put(0x481c58, 0);
    e.put<uint16_t>(0x463820, (e.get<uint16_t>(0x463820) & ~2048U) | 32768);
    e.put<uint16_t>(address + 0x17b, e.get<uint16_t>(address + 0x17b) | 32768);
    e.put<uint8_t>(address + 0x181, e.get<uint8_t>(address + 0x181) | 128);
    for(uint32_t j{0}; j < 24; ++j) {
      e.put<uint8_t>(0x462a30 + j, 0);
    }
    call(operation::eject, {0});
    call(operation::group_departure, {12, 0});
    e.put(0x47bac0, 4);
    e.put(0x46382c, int64_t{e.get(0x46382c)} + 1);
    break;
  case 0x2d:
    if(!(e.get<uint16_t>(0x481b80) & 36)) {
      if(e.get(0x481d2c) == 3) {
        e.put<int16_t>(0x481c2c, 0);
        e.put<int16_t>(0x481c2e, -455);
      } else {
        call(operation::sensor_recentre);
        e.put<int16_t>(0x481c2e, 0);
        e.put<int16_t>(0x481c2c, 0);
      }
    }
    break;
  case 0x2e:
    e.put<uint16_t>(0x481b80, e.get<uint16_t>(0x481b80) ^ 8);
    call(!(e.get<uint16_t>(0x481b80) & 36) || e.get(0x481d2c) == 3 ? operation::sensor_mode : operation::sensor_track_mode);
    break;
  case 0x2f:
    e.put<uint16_t>(0x481b80, e.get<uint16_t>(0x481b80) ^ 128);
    break;
  case 0x91:
    e.put<uint16_t>(0x481e57, e.get<uint16_t>(0x481e57) & ~256U);
    e.put(0x481d24, 0);
    break;
  case 0xa6:
    e.put<uint16_t>(0x481e57, e.get<uint16_t>(0x481e57) & ~512U);
    break;
  default:
    break;
  }
  if(!e.get(0x481f28)) {
    return;
  }
  if(key == 0x10) {
    if(!(e.get(0x4820e0) & 512) && e.get<uint32_t>(0x463858) <= e.get<uint32_t>(0x462b70) && e.get(0x46385c) > 0) {
      e.put(0x46385c, int64_t{e.get(0x46385c)} - 1);
      e.put(0x463858, int64_t{e.get(0x462b70)} + 32);
      call(operation::countermeasures);
      call(operation::sound, {12, 0});
    }
  } else if(key == 0x22) {
    if(!(e.get<uint8_t>(address + 0x107) & 1)) {
      if(e.get(0x48205c) < 1800) {
        actuate(flight::actuator_change::toggle, 1);
        call(operation::sound, {5, 0});
        e.put<uint16_t>(0x463820, e.get<uint16_t>(0x463820) | 4096);
        if(e.get(0x481d2c)) {
          e.put<uint16_t>(0x481c52, 0);
          e.put<uint16_t>(0x481c50, 0);
          e.put(0x481d2c, 0);
          e.put(0x481d28, 3);
          e.put<uint8_t>(0x48209f, 0);
          call(operation::nav_next);
          e.put<uint16_t>(0x481b80, e.get<uint16_t>(0x481b80) & ~4U);
        }
      }
    } else if(!(e.get(0x4820e0) & 16)) {
      actuate(flight::actuator_change::toggle, 1);
      call(operation::sound, {5, 0});
    }
  } else if(key == 0x67 || key == 0x72) {
    call(operation::all_order, {key == 0x67 ? 9 : 11, 0});
  } else if(key == 0x6f || key == 0x73) {
    call(operation::one_order, {key == 0x6f ? 16 : 10, 0});
  } else if((key == 0x1a || key == 0x1b) && e.get<int16_t>(address + 0x177)) {
    uint32_t target{0};
    if((key == 0x1a && e.get(0x481d2c) == 1 && e.get<int8_t>(0x481c54) == 1 && (e.get<uint16_t>(0x481b80) & 16)) || (e.get<uint16_t>(0x481b80) & 64)) {
      auto const index{e.get<int16_t>(0x481b84)};
      if(index < 0 || index >= 25) {
        throw format_error{"selected sensor contact outside table"};
      }
      target = e.get<uint32_t>(0x481b86 + static_cast<uint32_t>(index) * 8);
    }
    if(target) {
      if(e.get<uint8_t>(address + 18) != e.get<uint8_t>(target + 18)) {
        call(operation::one_order, {14, e.get<int16_t>(target + 16)});
      }
      return;
    }
    for(uint32_t pass{0}; pass < 2; ++pass) {
      target = 0;
      int32_t nearest{480000};
      auto q{e.get<uint32_t>(0x482450)};
      for(size_t n{0}; q; ++n, q = e.get<uint32_t>(q + 8)) {
        if(n > 65536) {
          throw format_error{"cyclic wingman target list"};
        }
        if((e.get<uint32_t>(q + 0x87) & 0x1100a) != 0x1100a || e.get<uint8_t>(q + 18) == e.get<uint8_t>(address + 18) || e.get(q + 0x29) <= 479) {
          continue;
        }
        if(!pass && call(operation::assigned, {e.get<int16_t>(q + 16)})) {
          continue;
        }
        auto const [direction, length]{ai_unit(ai_difference(e.vector<int32_t>(q + 0x25), e.vector<int32_t>(address + 0x25)))};
        auto const forward{e.vector<int16_t>(address + 0x13)};
        int64_t dot{0};
        for(size_t j{0}; j < 3; ++j) {
          dot += int64_t{forward[j]} * direction[j];
        }
        auto const facing{narrow32(dot) >> 14};
        if((key == 0x1a ? facing >= 0 : facing <= 0) && length < nearest) {
          nearest = length;
          target = q;
        }
      }
      q = static_cast<uint32_t>(call(operation::tail));
      if(!target) {
        for(size_t n{0}; q && q != address && !(e.get<uint16_t>(q + 0x17b) & 2); ++n, q = e.get<uint32_t>(q + 0x171)) {
          if(n > 65536) {
            throw format_error{"cyclic wingman tail"};
          }
        }
        if(q && q != address) {
          call(operation::wingman_message, {narrow32(q), 8});
        }
      } else {
        uint32_t chosen{0};
        nearest = 800000;
        for(size_t n{0}; q && q != address; ++n, q = e.get<uint32_t>(q + 0x171)) {
          if(n > 65536) {
            throw format_error{"cyclic wingman selection"};
          }
          if(e.get<uint8_t>(q + 0x17b) & 2) {
            auto const length{approximate_distance(ai_difference(e.vector<int32_t>(q + 0x25), e.vector<int32_t>(target + 0x25)))};
            auto const armed{call(operation::wingman_payload, {narrow32(q), 0x410})};
            if((armed || length < 128001) && length < nearest) {
              nearest = length;
              chosen = q;
            }
          }
        }
        if(chosen) {
          call(operation::send_event, {e.get<uint16_t>(address + 16), e.get<uint16_t>(chosen + 16), 14, e.get<int16_t>(target + 16)});
          return;
        }
      }
    }
  }
}

} // namespace flanker::simulation::detail
