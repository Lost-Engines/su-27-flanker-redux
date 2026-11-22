#include "remote_aircraft.h"
#include <algorithm>
#include "math/attitude.h"
#include "flight/atmosphere.h"
#include "simulation/detail/aircraft.h"

namespace flanker::network {
namespace {
int16_t length(vector3s const &v) {
  uint32_t square{0};
  for(auto n : v) {
    square += static_cast<uint32_t>(n * n);
  }
  return narrow16(integer_sqrt(square));
}
}
void remote_aircraft::initialise() {
  simulation::detail::construct_actor(e, a, 0, true);
  e.put<uint32_t>(a + 0x171, 0);
  e.put<uint32_t>(a + 0x17d, 0);
  e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x10000U);
  e.set_vector(a + 0x1a4, vector3i{0, 131072, 0});
  e.set_vector(a + 0x1b0, vector3i{0, 131072, 0});
  e.put<uint32_t>(a, 0x45e858);
}
int32_t remote_aircraft::tick() {
  auto const delay{narrow16(int64_t{e.get(a + 0x182)} + e.get<int16_t>(a + 0x1c0))};
  auto const target{e.vector<int32_t>(a + 0x186)};
  auto const desired{e.vector(a + 0x192)};
  auto velocity{e.vector(a + 0x95)};
  auto const position{e.vector<int32_t>(a + 0x25)};
  vector3s correction;
  for(size_t i{0}; i < 3; ++i) {
    auto const predicted{narrow32(int64_t{target[i]} + int64_t{desired[i]} * delay)};
    correction[i] = narrow16((narrow16(int64_t{predicted} - position[i]) >> 3) - velocity[i] + desired[i]);
  }
  do {
    for(auto &v : correction) {
      v = narrow16(v >> 1);
    }
  } while(length(correction) > 24);
  for(size_t i{0}; i < 3; ++i) {
    velocity[i] = narrow16(velocity[i] + correction[i]);
  }
  e.set_vector(a + 0x95, velocity);
  auto const speed{e.get(a + 0x91)};
  if(speed > 120) {
    correction[1] = narrow16(correction[1] + 1);
    auto const basis{e.basis(a + 0x13)};
    vector3s local;
    for(size_t i{0}; i < 3; ++i) {
      local[i] = narrow16(dot14(basis[i], correction));
    }
    if(length(local) < speed) {
      auto const yaw{e.get<int16_t>(a + 0xf5)};
      auto const pitch{e.get<int16_t>(a + 0xf7)};
      e.put<int16_t>(a + 0xf5, yaw + (-(divide(local[2] * 16384, speed) + yaw) >> 2));
      e.put<int16_t>(a + 0xf7, pitch + ((divide(local[1] * 16384, speed) - pitch) >> 2));
    }
  } else {
    e.put<int16_t>(a + 0xf5, 0);
    e.put<int16_t>(a + 0xf7, 0);
  }
  auto const countdown{narrow32(int64_t{e.get(a + 0x1bc)} - 1)};
  e.put(a + 0x1bc, countdown);
  if(countdown < 0) {
    flight::weather_words weather;
    for(uint32_t i{0}; i < weather.size(); ++i) {
      weather[i] = e.get<int16_t>(0x465770 + i * 2);
    }
    auto const altitude{std::clamp(e.get(a + 0x29) >> 5, 1, 20000)};
    e.put<int16_t>(a + 0xf1, flight::air_data(weather, altitude, speed).first);
    e.put(a + 0x1bc, 15);
  }
  auto const age{narrow32(int64_t{e.get(a + 0x1c0)} + 1)};
  e.put(a + 0x1c0, age);
  if(age > 160) {
    e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) & ~0x200000U);
    return 1;
  }
  return (e.get<uint32_t>(a + 0x87) & 0x8000) ? 0 : 1;
}
void remote_aircraft::move(bool const fine) {
  auto const velocity{e.vector(a + 0x95)};
  if(fine) {
    for(uint32_t i{0}; i < 3; ++i) {
      auto const p{a + 0x73 + i * 4};
      e.put(p, narrow32(int64_t{e.get(p)} + velocity[i]));
    }
    auto b{e.basis<int32_t>(a + 0x4f)};
    std::array<vector3i, 2> delta;
    for(uint32_t j{0}; j < 2; ++j) {
      for(uint32_t i{0}; i < 3; ++i) {
        delta[j][i] = narrow32(int64_t{e.get(a + 0x1a4 + j * 12 + i * 4)} - b[j][i]) >> 2;
        b[j][i] = narrow32(int64_t{b[j][i]} + delta[j][i]);
      }
    }
    b = orthonormalise17(b);
    e.set_basis(a + 0x4f, b);
    e.put<int16_t>(a + 0xf3, dot17(delta[1], b[2]) >> 3);
    basis3s shown;
    for(size_t j{0}; j < 3; ++j) {
      for(size_t i{0}; i < 3; ++i) {
        shown[j][i] = narrow16(b[j][i] >> 3);
      }
    }
    e.set_basis(a + 0x13, shown);
    auto position{e.vector<int32_t>(a + 0x73)};
    for(auto &v : position) {
      v >>= 3;
    }
    e.set_vector(a + 0x25, position);
  } else {
    for(uint32_t i{0}; i < 3; ++i) {
      auto const p{a + 0x25 + i * 4};
      e.put(p, narrow32(int64_t{e.get(p)} + velocity[i]));
    }
    auto b{e.basis(a + 0x13)};
    std::array<vector3s, 2> delta;
    for(uint32_t j{0}; j < 2; ++j) {
      for(uint32_t i{0}; i < 3; ++i) {
        delta[j][i] = narrow16(narrow16(e.get<int16_t>(a + 0x198 + j * 6 + i * 2) - b[j][i]) >> 2);
        b[j][i] = narrow16(b[j][i] + delta[j][i]);
      }
    }
    b = orthonormalise14(b);
    e.set_basis(a + 0x13, b);
    e.put<int16_t>(a + 0xf3, dot14(delta[1], b[2]));
  }
}
void remote_aircraft::event(int16_t const code) {
  if(code == 5) {
    e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) & 0xffff7ff0U);
  }
}

} // namespace flanker::network
