#include <algorithm>
#include <cstdlib>
#include "environment.h"

namespace flanker::flight::detail {

engines read_engines(environment const &e) {
  engines result;
  result.fuel = e.get(0x463c80);
  result.dry_limit = e.get(0x463c60);
  result.wet_limit = e.get(0x463c64);
  for(size_t i{0}; i < 2; ++i) {
    uint32_t const offset{static_cast<uint32_t>(i * 4)};
    result.thrust[i] = e.get(0x463c74 + offset);
    result.rpm[i] = e.get(0x463c84 + offset);
    result.temperature[i] = e.get(0x463c8c + offset);
    result.drag[i] = e.get(0x463c68 + offset);
    result.running[i] = e.get(0x463c94 + offset) == 0x402410;
  }
  result.flags = e.get<uint32_t>(0x481d34);
  result.segment_index = static_cast<size_t>((e.get(0x463c50) - 0x463928) / 20);
  return result;
}

void write_engines(environment &e, engines const &v) {
  e.put(0x463c50, 0x463928 + static_cast<int64_t>(v.segment_index) * 20);
  e.put(0x463c60, v.dry_limit);
  e.put(0x463c64, v.wet_limit);
  e.put(0x463c80, v.fuel);
  e.put(0x481d34, v.flags);
  for(size_t i{0}; i < 2; ++i) {
    uint32_t const offset{static_cast<uint32_t>(i * 4)};
    e.put(0x463c68 + offset, v.drag[i]);
    e.put(0x463c74 + offset, v.thrust[i]);
    e.put(0x463c84 + offset, v.rpm[i]);
    e.put(0x463c8c + offset, v.temperature[i]);
  }
}

namespace {

void engine_tick(environment &e, size_t const index) {
  auto v{read_engines(e)};
  uint32_t const offset{static_cast<uint32_t>(index * 4)};
  uint32_t const short_offset{static_cast<uint32_t>(index * 2)};
  switch(e.get(0x463c94 + offset)) {
  case 0x402410:
    {
    bool const warning{v.running_tick(index, e.get<int16_t>(0x481b76), e.home_distance)};
    if(!v.running[index]) {
      e.put(0x463c94 + offset, 0x4021d0);
    }
    if(warning) {
      e.put<uint16_t>(0x481d3c, e.get<uint16_t>(0x481d3c) | 2);
    }
    break;
  }
  case 0x4021d0:
    {
    if(e.get<int16_t>(0x4623e8 + short_offset) == 0) {
      if(e.get<int16_t>(0x4623ec + short_offset) == 0 && v.fuel > 1925120) {
        e.put(0x463c94 + offset, 0x402410);
      }
      return;
    }
    if(v.rpm[index] > 10) {
      v.rpm[index] -= 10;
    }
    if((e.get(0x462b70) & 15) == 0 && v.temperature[index] > 25) {
      v.temperature[index] -= 5;
    }
    if(v.rpm[index] < 11 && v.temperature[index] < 26) {
      e.put<int16_t>(0x4623e8 + short_offset, 0);
    }
    uint32_t const bit{0x800U << index};
    v.flags = v.temperature[index] > e.get(0x47e8d8) ? v.flags | bit : v.flags & ~bit;
    break;
  }
  case 0x402370:
    if(v.temperature[index] < 900) {
      v.temperature[index] += 2;
    }
    if(v.rpm[index] > 2700) {
      v.rpm[index] -= 25;
    }
    if(v.temperature[index] > 899) {
      e.put(0x463c94 + offset, 0x4021d0);
      e.put<int16_t>(0x4623ec + short_offset, 1);
      v.thrust[index] = 0;
      v.drag[index] = e.get(0x463c5c) * 2;
      if(e.get(0x4623e0 + offset)) {
        e.events.push_back({event_kind::detach_engine_effect, static_cast<int32_t>(index), 0});
        e.put(0x4623e0 + offset, 0);
      }
      v.flags &= ~(0x200U << index);
    }
    break;
  default:
    throw format_error{"unrecognised engine state"};
  }
  write_engines(e, v);
}

} // anonymous namespace

void preparation(player_state &p, environment &e) {
  /// Pressure and engine preparation runs before the current flight-state equations.
  int32_t const speed{p.get(0x1f4) >> 14};
  p.put(0x91, speed);
  int32_t const altitude{std::clamp(p.get(0x29) >> 5, 1, 23000)};
  p.put(0x300, altitude);
  p.put(0x1ba, altitude - p.get(0x1be));
  p.put(0x1c2, p.get(0x1c2) + ((altitude - p.get(0x1c2)) >> 5));
  int32_t const pressure{scaled(mul(p.get(0x304), speed) >> 12, speed, 1)};
  p.put(0x308, pressure);
  p.put<int16_t>(0xef, integer_sqrt(static_cast<uint32_t>(mul(pressure, 2))));
  p.put(0x30c, pressure >> 5);
  p.put(0x310, pressure >> 5);
  if(e.get(0x4820e0) & 0x100) {
    p.put<int16_t>(0xef, p.get<int16_t>(0xef) - (p.get<int16_t>(0xef) >> 2));
    p.put(0x310, std::min(2730, (pressure >> 5) * 2));
  }
  int32_t const area_pressure{mul(e.get(0x463b74), pressure)};
  p.put(0x318, area_pressure);
  int32_t const lift_scale{divide(shift_left(divide(area_pressure, p.get(0x328)), 5), 156)};
  p.put(0x31c, lift_scale);
  p.put(0x320, shift_left(lift_scale, 2));
  auto const acceleration{p.vector(0x2f4)};
  auto const body{p.basis(0x2d6)};
  vector3s relative;
  for(size_t i{0}; i < 3; ++i) {
    relative[i] = narrow16(dot14(body[i], acceleration));
  }
  p.set_vector(0x2fa, relative);
  p.put(0x33a, angle_atan2(relative[2] == -1 ? 0 : relative[2], narrow16(std::abs(int{relative[1]})), e.motion.atan));
  if(p.get(0x1d4) == 0) {
    int32_t const target{divide(shift_left(e.get(0x463b70) & -4096, 2), p.get(0x328))};
    p.put(0x32c, e.motion.flight_model != model::retail ? target : p.get(0x32c) + ((target - p.get(0x32c)) >> 3));
    weather_words weather;
    for(size_t i{0}; i < weather.size(); ++i) {
      weather[i] = e.get<int16_t>(0x465770 + static_cast<uint32_t>(i * 2));
    }
    auto const [mach, density]{air_data(weather, altitude, speed)};
    p.put<int16_t>(0xf1, mach);
    p.put(0x304, density);
    std::array<size_t, 2> const segments{static_cast<size_t>((e.get(0x463ca0) - 0x4639c8) / 28), static_cast<size_t>((e.get(0x463ca4) - 0x463b98) / 20)};
    auto const result{aerodynamic_coefficients(e.tables, mach, segments)};
    std::array<uint32_t, 5> const addresses{0x463cc4, 0x463cc8, 0x463ccc, 0x463ce4, 0x463ce8};
    for(size_t i{0}; i < addresses.size(); ++i) {
      e.put(addresses[i], result.coefficients[i]);
    }
    e.put(0x463ca0, 0x4639c8 + static_cast<int64_t>(result.segments[0]) * 28);
    e.put(0x463ca4, 0x463b98 + static_cast<int64_t>(result.segments[1]) * 20);
    auto engines{read_engines(e)};
    int32_t const loss{engines.limits_and_fuel(e.tables, mach, altitude, weather)};
    write_engines(e, engines);
    p.put(0x324, int64_t{p.get(0x324)} - loss);
    p.put(0x328, p.get(0x324) >> 12);
    auto const [turbulence, wind]{wind_at(weather, p.get(0x29))};
    p.put(0x336, turbulence);
    p.set_vector(0x330, wind);
    int32_t const bound{e.terrain_bound(p)};
    if(bound && !turbulence) {
      int32_t const agl{p.get(0x1ba)};
      if(agl < (e.motion.flight_model == model::windows_demo ? 100 : 20)) {
        p.put(0x336, 0);
      } else if(p.get(0x29) < bound * 2) {
        uint32_t square{0};
        for(auto const value : wind) {
          square += static_cast<uint32_t>(value * value);
        }
        p.put(0x336, std::min(int{narrow16(integer_sqrt(square)) >> 1}, int{weather[4]}));
      } else if(agl < 2048) {
        p.put(0x336, 0);
        p.put<int16_t>(0x332, (2048 - agl) * std::min(20, p.get(0x1be) >> 3) >> 12);
      }
    }
    e.put(0x463828, 0);
    e.put(0x463cdc, 0);
    if(mach < 3687) {
      e.put(0x463828, (p.get<uint16_t>(0x107) & 2) ? 546 : std::clamp(p.get<int16_t>(0xeb) - 182, 0, 546));
    }
    p.put(0x1d4, 16);
  }
  e.put(0x463824, e.get(0x463824) + ((e.get(0x463828) - e.get(0x463824)) >> 4));
  auto air_move{p.vector(0x21c)};
  for(auto &value : air_move) {
    value = narrow16(scaled(value, narrow16(p.get(0x1f4) >> 12), 14));
  }
  if(p.get(0x1d8) == 0) {
    p.set_vector(0x1fe, air_move);
  } else {
    auto moved{p.vector(0x330)};
    for(size_t i{0}; i < 3; ++i) {
      moved[i] = narrow16(moved[i] * 4 + air_move[i]);
    }
    p.set_vector(0x1fe, moved);
    if(p.get(0x336)) {
      int32_t const turbulence{scaled(p.get(0x336), sine(mul(p.get(0x91), e.get(0x462b70)), e.motion.sine), 14)};
      e.put(0x463cdc, p.get(0x91) > 10 ? divide(shift_left(turbulence, 12), p.get(0x91)) >> 1 : 0);
      p.put<int16_t>(0x200, p.get<int16_t>(0x200) + turbulence * 4);
    }
    uint32_t square{0};
    for(auto const value : p.vector(0x1fe)) {
      square += static_cast<uint32_t>(value * value);
    }
    p.put(0x91, narrow16(integer_sqrt(square)) >> 2);
  }
  auto const old_velocity{p.vector(0x95)};
  auto velocity{p.vector(0x1fe)};
  auto air_velocity{air_move};
  vector3s prediction;
  for(size_t i{0}; i < 3; ++i) {
    velocity[i] = narrow16(velocity[i] >> 2);
    air_velocity[i] = narrow16(air_velocity[i] >> 2);
    prediction[i] = narrow16(2 * velocity[i] - old_velocity[i]);
  }
  p.set_vector(0x95, velocity);
  p.set_vector(0x1f8, air_velocity);
  p.set_vector(0x9b, prediction);
  engine_tick(e, 0);
  engine_tick(e, 1);
  e.put(0x463c7c, (e.get(0x463c74) + e.get(0x463c78)) >> 1);
  e.put(0x463c70, (e.get(0x463c68) + e.get(0x463c6c)) >> 1);
  p.put(0x314, divide(shift_left(e.get(0x463c7c), 12), p.get(0x328)) >> 5);
  e.put(0x463cd0, e.get(0x463cd0) + ((e.get(0x481d20) - e.get(0x463cd0)) >> 4));
  if(altitude < 32) {
    int32_t const denominator{std::max(2048, mul(p.get(0x232), 32))};
    e.put(0x463cd4, std::clamp((divide(shift_left(e.get(0x463cbc), 12), denominator) >> 1) + e.get(0x463ccc), -32767, 32768));
    e.put(0x463cd8, (divide(shift_left(e.get(0x463cc0), 12), denominator) >> 1) + e.get(0x463cb4));
  } else {
    e.put(0x463cd4, e.get(0x463ccc));
    e.put(0x463cd8, e.get(0x463cb4));
  }
  p.put(0x1d4, p.get(0x1d4) - 1);
}

} // namespace flanker::flight::detail
