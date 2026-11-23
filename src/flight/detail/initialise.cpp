#include <algorithm>
#include "environment.h"

namespace flanker::flight::detail {

void aerodynamic_initialise(environment &e) {
  std::array<int32_t, 19> const values{0x4639c8, 0x463b98, -5916, -1092, 921, -17840, -26123, 4824, -12000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  for(size_t i{0}; i < values.size(); ++i) {
    e.put(0x463ca0 + static_cast<uint32_t>(i * 4), values[i]);
  }
}

void initialise_flight(player_state &p, environment &e, int32_t const fuel, std::span<payload_load const> const payloads) {
  /// Player-specific setup follows the common aircraft pose, route and payload setup.
  if(e.get(0x4643f8) > 0x32314d46 && e.motion.flight_model != model::dos_demo) {
    p.put<uint32_t>(0x87, p.get<uint32_t>(0x87) | 0x20000);
  }
  auto const basis{p.basis(0x13)};
  auto position{p.vector<int32_t>(0x25)};
  p.set_basis(0x21c, basis);
  p.set_vector(0x22e, position);
  p.set_basis(0x23a, transpose(basis));
  basis3i precise;
  for(size_t i{0}; i < 3; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      precise[i][j] = basis[i][j] * 8;
    }
  }
  p.set_basis(0x276, precise);
  p.set_basis(0x2a6, transpose(precise));
  p.put(0x1f4, shift_left(p.get(0x91), 14));
  int32_t const altitude{std::clamp(p.get(0x29) >> 5, 1, 23000)};
  p.put(0x300, altitude);
  p.put(0x1ba, 0);
  p.put(0x1be, 0);
  p.put(0x1c2, altitude);
  p.set_vector(0x2f4, vector3s{0, 128, 0});
  p.set_vector(0x330, vector3s{0, 0, 0});
  p.put(0x336, 0);
  p.put(0x1ec, 0);
  p.put(0x1d4, 0);
  weather_words weather;
  for(size_t i{0}; i < weather.size(); ++i) {
    weather[i] = e.get<int16_t>(0x465770 + static_cast<uint32_t>(i * 2));
  }
  auto const [mach, density]{air_data(weather, altitude, p.get(0x91))};
  p.put<int16_t>(0xf1, mach);
  p.put(0x304, density);
  e.put<int16_t>(0x4623ea, 1);
  e.put(0x4623e4, 0);
  e.put<int16_t>(0x4623e8, 1);
  e.put(0x4623e0, 0);
  e.put<int16_t>(0x4623ee, 0);
  e.put<int16_t>(0x4623ec, 0);
  auto engines{read_engines(e)};
  engines.dry_limit = e.tables.thrust[0][1];
  engines.wet_limit = e.tables.thrust[0][3];
  engines.fuel = shift_left(fuel, 10);
  e.put(0x463c94, 0x402410);
  e.put(0x463c98, 0x402410);
  engines.limits_and_fuel(e.tables, mach, altitude, weather);
  write_engines(e, engines);
  if(!(p.get<uint16_t>(0x107) & 1)) {
    p.put(0x1d8, 1);
    e.put(0x463c88, 4096);
    e.put(0x463c84, 4096);
    e.put(0x463c78, engines.dry_limit);
    e.put(0x463c74, engines.dry_limit);
    e.put<int16_t>(0x462a3a, 3560);
    int32_t const pressure{mul(mul(density, p.get(0x91)) >> 12, p.get(0x91)) >> 6};
    p.put(0x30c, pressure);
    if(pressure) {
      p.put<int16_t>(0xeb, divide(0x2ea7c, pressure));
    }
  } else {
    p.put(0x1d8, 0);
  }
  auto motion{e.motion};
  motion.side_coefficient = e.get(0x463ca8);
  motion.ground_height = e.get(0x463b84);
  motion.ground_origin = e.get(0x463b88);
  for(size_t i{0}; i < 3; ++i) {
    motion.wheel_offset[i] = e.get<int16_t>(0x463b8c + static_cast<uint32_t>(i * 2));
  }
  body_transform(p, motion);
  position = p.vector<int32_t>(0x22e);
  auto high_position{position};
  for(size_t i{0}; i < 3; ++i) {
    position[i] = shift_left(position[i], 2);
    high_position[i] = shift_left(high_position[i], 5);
  }
  p.set_vector(0x204, position);
  p.set_vector(0x210, high_position);
  int32_t mass{narrow32(int64_t{e.get(0x463c80)} + e.get(0x463b70))};
  for(auto const &payload : payloads) {
    mass = narrow32(int64_t{mass} + int64_t{payload.mass} * payload.quantity * 1024);
    e.put(0x463ce0, int64_t{e.get(0x463ce0)} + payload.drag * payload.quantity);
  }
  p.put(0x324, mass);
  p.put(0x328, mass >> 12);
  p.put(0x32c, divide(shift_left(e.get(0x463b70) & -4096, 2), p.get(0x328)));
  p.put<uint8_t>(0x1c8, 7);
  p.put<int16_t>(0x1c6, 1);
}

} // namespace flanker::flight::detail
