#include <algorithm>
#include "player_aircraft.h"
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation::detail {
using operation = player_request;

void player_aircraft::warning(int32_t const kind, int32_t const duration) {
  auto const bit{uint32_t{1} << (static_cast<uint32_t>(kind) & 31)};
  if(bit & 30) {
    e.put<uint16_t>(0x481d3c, e.get<uint16_t>(0x481d3c) | bit);
    if(kind >= 2) {
      e.put(0x481d3e + static_cast<uint32_t>(kind - 2) * 4, duration);
    }
  }
}

void player_aircraft::radio_message(int32_t const member, uint8_t const message) {
  for(uint32_t j{0}; j < 3; ++j) {
    auto const p{0x481c5c + j * 6};
    if(e.get<uint8_t>(p) == member && (!e.get(p + 2) || e.get<uint8_t>(p + 1) >= message)) {
      e.put(0x481c58, 80);
      e.put(p + 2, 80);
      e.put<uint8_t>(p + 1, message);
      return;
    }
  }
}

void player_aircraft::radio_tick() {
  if(!e.get(0x481c58)) {
    return;
  }
  e.put(0x481c58, int64_t{e.get(0x481c58)} - 1);
  for(uint32_t j{0}; j < 3; ++j) {
    auto const p{0x481c5e + j * 6};
    if(e.get(p)) {
      e.put(p, int64_t{e.get(p)} - 1);
    }
  }
}

void player_aircraft::actuate(flight::actuator_change const operation, uint16_t const mask) {
  flight::actuator_values limits;
  flight::actuators animation{e.get<uint16_t>(address + 0x107), e.get<uint16_t>(address + 0x109), e.get(address + 0x10b), {}};
  for(uint32_t j{0}; j < 7; ++j) {
    limits[j] = e.get<int16_t>(0x465948 + j * 2);
    animation.values[j] = e.get<int16_t>(address + 0x10f + j * 2);
  }
  animation.change(operation, mask, e.get(0x462b70), limits);
  e.put<uint16_t>(address + 0x107, animation.desired);
  e.put<uint16_t>(address + 0x109, animation.changing);
  e.put(address + 0x10b, animation.tick);
  for(uint32_t j{0}; j < 7; ++j) {
    e.put<int16_t>(address + 0x10f + j * 2, animation.values[j]);
  }
}

void player_aircraft::fail_systems(uint32_t const mask) {
  auto const changed{mask & ~e.get<uint32_t>(0x4820e0)};
  e.put<uint32_t>(0x4820e0, e.get<uint32_t>(0x4820e0) | changed);
  if(changed & 32) {
    e.put<int16_t>(0x481b5c, e.get<int16_t>(0x481b5c) * 4);
    e.put<int16_t>(0x481b5e, e.get<int16_t>(0x481b5e) * 4);
  }
  if((changed & 16) && (e.get<uint8_t>(address + 0x107) & 4)) {
    actuate(flight::actuator_change::toggle, 4);
  }
  if(changed & 64) {
    call(operation::engine_failure, {0});
  }
  if(changed & 128) {
    call(operation::engine_failure, {1});
  }
  if(changed & 1) {
    call(operation::radar);
    e.put<uint16_t>(0x481b80, e.get<uint16_t>(0x481b80) & ~16U);
  }
  if(changed & 4) {
    call(operation::eos);
    e.put<uint16_t>(0x481b80, e.get<uint16_t>(0x481b80) & ~64U);
  }
  if(changed & 2) {
    e.put(0x481cc8, 0);
  }
  if(changed & 4096) {
    e.put<uint8_t>(address + 0x8c, (e.get<uint8_t>(address + 0x8c) & 60U) | 192);
  }
  if(changed & 512) {
    e.put(0x46385c, 0);
  }
  if(changed & 0x76ff) {
    warning(1, 32000);
  }
}

void player_aircraft::handle_event(actor_event const &event) {
  auto const source{e.find(event.sender)};
  int32_t const code{event.code};
  int32_t const value{event.value};
  if(e.get<int16_t>(address + 16) != event.recipient && source) {
    auto const recipient{e.find(event.recipient)};
    if(!recipient) {
      return;
    }
    int32_t const member{e.get<uint8_t>(recipient + 0xea) + 1};
    if(code == 1) {
      radio_message(member, (e.get<uint32_t>(source + 0x87) & 4096) ? 14 : 15);
      return;
    }
    if(code == 6) {
      radio_message(member, 3);
      return;
    }
    if(code == 7) {
      radio_message(member, 0);
      if(approximate_distance(ai_difference(e.vector<int32_t>(recipient + 0x25), e.vector<int32_t>(address + 0x25))) >= 12800) {
        return;
      }
    } else if(code == 8) {
      if(e.get<uint8_t>(source + 18) != e.get<uint8_t>(address + 18)) {
        radio_message(member, 16);
      }
      return;
    }
  }
  if((code == 1 || code == 3 || code == 4) && source) {
    int32_t const count{e.get(0x481cc0)};
    int32_t index{0};
    if(count < 0 || count > 10) {
      throw format_error{"player contact list exceeds capacity"};
    }
    while(index < count && e.get<uint32_t>(0x481c70 + static_cast<uint32_t>(index) * 8) != source) {
      ++index;
    }
    if(code != 3 && index < 10) {
      auto const p{0x481c70 + static_cast<uint32_t>(index) * 8};
      if(index == count) {
        e.reference(p, source);
        e.put(0x481cc0, count + 1);
      }
      e.put(p + 4, int64_t{e.get(0x462b70)} + 96);
    }
    if(!(e.get<uint32_t>(0x4820e0) & 2)) {
      auto const direction{ai_unit(ai_difference(e.vector<int32_t>(source + 0x25), e.vector<int32_t>(address + 0x25))).first};
      int32_t const yaw{e.get(address + 0x8d)};
      int32_t const c{sine(yaw + 4096, data.trigonometry)};
      int32_t const s{sine(yaw, data.trigonometry)};
      auto const x{narrow16(narrow16(direction[0] * c >> 14) - narrow16(direction[2] * s >> 14))};
      auto const y{narrow16(narrow16(direction[0] * s >> 14) + narrow16(direction[2] * c >> 14))};
      auto const sector{std::clamp(divide(angle_atan2(y, x, environment.motion.atan) + 8192, 1170), 2, 11)};
      int32_t const expiry{narrow32(int64_t{e.get(0x462b70)} + 40)};
      if(narrow32(int64_t{expiry} - e.get(0x481cc4)) < 1) {
        e.put(0x481cc4, expiry);
      }
      e.put(0x481ccc + static_cast<uint32_t>(sector - 1) * 4, expiry);
      e.put<uint32_t>(0x481cc8, e.get<uint32_t>(0x481cc8) | (1U << (sector - 1)));
      if(value) {
        index = value + 10;
        e.put(0x481ccc, expiry);
        if(index > 10 && index < 16) {
          e.put(0x481ccc + static_cast<uint32_t>(index) * 4, expiry);
          e.put<uint32_t>(0x481cc8, e.get<uint32_t>(0x481cc8) | (1U << index));
        }
        if(code == 3) {
          warning(2, 16);
        } else {
          e.put<uint32_t>(0x481cc8, e.get<uint32_t>(0x481cc8) | 1);
          warning(3, 48);
        }
      }
    }
  } else if(code == 5) {
    e.put<uint32_t>(address + 0x87, e.get<uint32_t>(address + 0x87) & ~15U);
    e.put(0x481c58, 0);
    e.put<uint16_t>(0x463820, e.get<uint16_t>(0x463820) & ~2048U);
    call(operation::depart_flight);
    call(operation::system_key, {0x2c});
    call(operation::group_departure, {12, 0});
  } else if(code == 6 && e.get(address + 0x83) > 0) {
    if(value < 11) {
      e.put(0x465964, 5);
    } else {
      e.put(0x465964, 9);
      if(e.get(0x465960) & 2) {
        e.put(0x463d08, -512);
      }
    }
    e.put(0x465960, e.get(0x465960) | 1);
    uint32_t mask{0};
    int32_t remaining{15};
    int32_t damage{value};
    for(size_t n{0}; ; ++n) {
      if(n > 4096) {
        throw format_error{"player damage distribution did not settle"};
      }
      --remaining;
      auto const index{static_cast<uint16_t>(random(15))};
      if(index >= 15) {
        throw format_error{"random system index outside range"};
      }
      auto const p{0x463830 + index * 2U};
      auto const health{narrow16(e.get<int16_t>(p) - damage)};
      e.put<int16_t>(p, health);
      damage = -health;
      if(damage > 0) {
        e.put<int16_t>(p, 0);
        mask |= 1U << index;
      }
      if((e.get<uint32_t>(0x4643f8) >= 0x32314d47 && remaining < 0) || e.get<int16_t>(p) >= 1) {
        break;
      }
    }
    if(mask != e.get<uint32_t>(0x4820e0)) {
      fail_systems(mask ^ e.get<uint32_t>(0x4820e0));
    }
  } else if(code == 7) {
    if(!(e.get(0x4820e0) & 8)) {
      warning(4, 80);
    }
  } else if(code == 15) {
    call(operation::reassign, {value});
  }
}

int32_t player_aircraft::systems_tick() {
  e.put<int16_t>(address + 0x1c6, e.get<int16_t>(address + 0x1c6) - 1);
  auto const contact{e.get<int16_t>(address + 0x1c6) < 1 ? call(operation::contact) : 0};
  if(contact) {
    if(contact == 4) {
      e.put<uint8_t>(address + 0x1c8, e.get<uint8_t>(address + 0x1c8) & ~4U);
      e.put(0x47bac0, 6);
    } else {
      e.put(0x47bac0, 3);
    }
    return 2;
  }
  auto const previous{e.get(address + 0x1cc)};
  e.put(address + 0x1cc, int64_t{previous} - 1);
  if(previous < 1) {
    auto const x{narrow32(int64_t{e.get<int16_t>(0x481f70) >> 5} + e.get(0x481d7d))};
    auto const y{narrow32(int64_t{e.get<int16_t>(0x481f6c) >> 5} + e.get(0x481d75))};
    // Both showcases reset sampled ground height to sea level (DOS 0x19668, Windows 0x41daca).
    auto const height{environment.motion.flight_model != flight::model::retail ? 0 : call(operation::terrain, {x, y}) >> 5};
    e.put(address + 0x1be, std::max(0, height));
    e.put(address + 0x1cc, height < 1 ? 16 : 2);
  }
  if((e.get<uint8_t>(address + 0x107) & 1) && e.get(0x48205c) > 1800) {
    warning(2, 16);
    e.put(0x481d10, e.get(0x481d10) | 8);
  }
  auto const commands{e.get<uint16_t>(0x462a32)};
  e.put<uint16_t>(0x462a32, commands & ~64U);
  if(commands & 64) {
    e.put<uint16_t>(0x4820a5, 0);
    e.put<uint32_t>(0x4820af, 0);
    e.put(0x47babc, 0);
    if(!e.get(0x481d2c)) {
      e.put(0x481d28, 3);
      call(operation::nav_next);
      call(operation::sensor_reset);
    } else if(!(e.get<uint8_t>(address + 0x107) & 1)) {
      e.put<uint16_t>(0x481b5a, (e.get<uint16_t>(0x481b5a) & 32) ? 32 : 2);
      e.put<uint16_t>(0x481b58, 35);
      e.put<uint32_t>(0x481d34, e.get<uint32_t>(0x481d34) & ~128U);
      call(operation::sensor_mode);
      if(e.get(0x481d2c) == 1 || e.get(0x481d2c) == 3) {
        e.put(0x47babc, 1);
      }
    } else {
      e.put(0x481d2c, 0);
    }
  }
  auto const actions{e.get<uint16_t>(0x462a30)};
  e.put<uint16_t>(0x462a30, actions & ~2U);
  if(actions & 2) {
    call(!e.get(0x481d2c) ? operation::nav_next : operation::sensor_next);
  }
  if(!e.get(0x481f28) && e.get<uint16_t>(0x481b5a)) {
    e.put<uint16_t>(0x481b5a, 2);
    e.put<uint32_t>(0x481d34, e.get<uint32_t>(0x481d34) & ~384U);
  }
  if((e.get<uint8_t>(address + 0x107) & 8) && (e.get(0x481de1) < 50 || e.get(0x481de1) > 200)) {
    call(operation::detach_chute);
    actuate(flight::actuator_change::toggle, 8);
  }
  if(!e.get(0x481d2c)) {
    call(operation::navigation);
    if(e.get(0x47bac0) != 0 && e.get(0x47bac0) != 7) {
      return 2;
    }
  } else {
    call(operation::sensors);
  }
  call(operation::autopilot);
  radio_tick();
  int32_t const tick{e.get(0x462b70)};
  if(narrow32(int64_t{e.get(0x481cc4)} - tick) < 1) {
    e.put(0x481cc4, int64_t{tick} + 48);
    if(!(e.get(0x4820e0) & 2)) {
      for(uint32_t j{0}; j < 16; ++j) {
        auto const bit{1U << j};
        if(!(e.get<uint32_t>(0x481cc8) & bit)) {
          continue;
        }
        auto const expiry{e.get(0x481ccc + j * 4)};
        if(narrow32(int64_t{expiry} - tick) < 1) {
          e.put<uint32_t>(0x481cc8, e.get<uint32_t>(0x481cc8) & ~bit);
        } else if(narrow32(int64_t{expiry} - e.get(0x481cc4)) < 1) {
          e.put(0x481cc4, expiry);
        }
      }
    }
    int32_t const count{e.get(0x481cc0)};
    int32_t kept{0};
    if(count < 0 || count > 10) {
      throw format_error{"player contact list exceeds capacity"};
    }
    for(int32_t j{0}; j < count; ++j) {
      auto const from{0x481c70 + static_cast<uint32_t>(j) * 8};
      auto const to{0x481c70 + static_cast<uint32_t>(kept) * 8};
      if(narrow32(int64_t{e.get(from + 4)} - tick) > 0) {
        if(j != kept) {
          e.reference(to, e.get<uint32_t>(from));
          e.put(to + 4, e.get(from + 4));
        }
        ++kept;
      }
    }
    for(int32_t j{kept}; j < count; ++j) {
      e.reference(0x481c70 + static_cast<uint32_t>(j) * 8, 0);
    }
    e.put(0x481cc0, kept);
  }
  if(!(tick & 3)) {
    auto const value{e.get<int16_t>(0x482046)};
    if(e.get(0x46381c) < value) {
      e.put(0x46381c, value);
    } else if(value < e.get(0x463818)) {
      e.put(0x463818, value);
    }
    if(!(tick & 7)) {
      if(call(operation::ground_warning)) {
        warning(2, 16);
        e.put<uint16_t>(0x463820, e.get<uint16_t>(0x463820) | 8192);
      } else {
        e.put<uint16_t>(0x463820, e.get<uint16_t>(0x463820) & ~8192U);
      }
      if(e.get<uint8_t>(address + 0x107) & 32) {
        if(e.get(0x463c84) < 4101) {
          actuate(flight::actuator_change::clear, 32);
        }
      } else if(e.get(0x463c84) > 4100) {
        actuate(flight::actuator_change::set, 32);
      }
      if(e.get<uint8_t>(0x481e58) & 2) {
        if(!e.get(0x481f28)) {
          if(!e.get(address + 0x91)) {
            e.put(0x463c80, std::min(environment.refuelling_limit, narrow32(int64_t{e.get(0x463c80)} + 12800)));
            e.put<uint16_t>(0x463820, e.get<uint16_t>(0x463820) & ~16384U);
          }
        } else {
          e.put(0x463c80, std::max(0, narrow32(int64_t{e.get(0x463c80)} - 12800)));
        }
      }
      auto flags{static_cast<uint16_t>(e.get<uint16_t>(0x463820) & ~15U)};
      if(!e.get(0x481f28)) {
        flags |= 1;
      }
      if(!e.get<int16_t>(0x462a3c) && !e.get<int16_t>(0x462a3e) && !e.get<int16_t>(0x462a40)) {
        flags |= 2;
      }
      if(e.get<uint8_t>(address + 0x8c) & 129) {
        flags |= 4;
      }
      if(e.get(0x4820e0) & 4096) {
        flags |= 8;
      }
      e.put<uint16_t>(0x463820, flags);
    }
  }
  auto status{(e.get<uint32_t>(0x4820e0) & 63) | e.get<uint32_t>(0x481d34)};
  if(e.get(0x4820e0) & 2048) {
    status |= 32;
  }
  auto const warnings{e.get<uint16_t>(0x481d3c)};
  if(warnings) {
    if((warnings & 14) && (tick & 8)) {
      status |= 16384;
    }
    if(warnings & 4) {
      e.put<uint32_t>(0x481d10, e.get<uint32_t>(0x481d10) & ~8U);
    }
    if((warnings & 16) && (tick & 4)) {
      status |= 8192;
    }
    for(uint32_t j{0}; j < 3; ++j) {
      auto const bit{4U << j};
      auto const p{0x481d3e + j * 4};
      if(warnings & bit) {
        e.put(p, int64_t{e.get(p)} - 1);
        if(e.get(p) < 1) {
          e.put<uint16_t>(0x481d3c, e.get<uint16_t>(0x481d3c) & ~bit);
        }
      }
    }
  }
  e.put<uint32_t>(0x481d38, status);
  // The October event table ends at 17. Retail additionally broadcasts proximity event 18.
  if(e.showcase != demo_edition::windows && !(tick & 127)) {
    auto actor{e.get<uint32_t>(0x482450)};
    for(size_t n{0}; actor; ++n, actor = e.get<uint32_t>(actor + 8)) {
      if(n > 65536) {
        throw format_error{"cyclic player threat list"};
      }
      if((e.get<uint32_t>(actor + 0x87) & 0x1100a) == 0x1100a && e.get<uint8_t>(actor + 18) != e.get<uint8_t>(address + 18) && e.get(actor + 0x29) > 479
          && approximate_distance(ai_difference(e.vector<int32_t>(actor + 0x25), e.vector<int32_t>(address + 0x25))) < 160000) {
        call(operation::send_event, {e.get<uint16_t>(0x481d60), e.get<uint16_t>(actor + 16), 18, 0});
      }
    }
  }
  return 0;
}

} // namespace flanker::simulation::detail
