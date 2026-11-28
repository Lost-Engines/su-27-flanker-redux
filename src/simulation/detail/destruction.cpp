#include "destruction.h"

namespace flanker::simulation::detail {

int32_t destruction_system::scenery_step(uint32_t const task) {
  auto const actor{e.get<uint32_t>(task + 12)};
  if(!actor) {
    return 0;
  }
  auto const model{e.get<uint32_t>(actor + 0x7f)};
  auto const replacement{e.get<uint16_t>(0x47e9b8 + (model & 511) * 18)};
  if(e.get<uint16_t>(actor + 0x10)) {
    e.put<uint32_t>(actor + 0x87, e.get<uint32_t>(actor + 0x87) & ~0x8000U);
    e.deactivate(actor);
    e.put<uint8_t>(actor + 0xaa, e.get<uint8_t>(actor + 0xaa) | 128);
    e.put<uint16_t>(actor + 0xbd, replacement);
    detach(actor);
    std::array<uint8_t, 21> descriptor;
    for(uint32_t i{0}; i < descriptor.size(); ++i) {
      descriptor[i] = e.get<uint8_t>(actor + 0xaa + i);
    }
    persisted.insert(persisted.begin(), descriptor);
    persist(descriptor);
  }
  auto const radius{e.get<int16_t>(0x47e9ac + (e.get<uint32_t>(actor + 0x7f) & 511) * 18)};
  auto const scale{radius < 61 ? radius * 256 : 0};
  auto const phase{e.get<uint8_t>(task + 16)};
  e.put<uint8_t>(task + 16, phase + 1);
  auto const position{e.vector<int32_t>(actor + 0x25)};
  if(phase == 0) {
    return 24;
  }
  if(phase == 1) {
    effect({effect_motion::stationary, 0x112, position, {}, 24, 0, scale >> 1, 0});
    return 20;
  }
  if(phase == 2) {
    auto const flags{e.get<uint16_t>(0x47e9b2 + (e.get<uint32_t>(actor + 0x7f) & 511) * 18)};
    blast(position, narrow16(radius * 32), (flags & 512) ? -128 : 16);
  }
  if(phase == 2 || phase == 3) {
    auto const flags{e.get<uint16_t>(0x47e9b2 + (e.get<uint32_t>(actor + 0x7f) & 511) * 18)};
    if(flags & 0x3000) {
      return 12;
    }
    effect({effect_motion::stationary, (flags & 512) ? 0x107 : 0x106, position, {}, 216, 0, scale, 0});
    return 32;
  }
  if(phase == 4 && e.get<uint32_t>(actor + 0x7f) != replacement) {
    e.put<uint32_t>(actor + 0x7f, replacement);
    if(replacement) {
      update(actor);
    } else {
      remove(actor);
    }
  }
  return 0;
}

int32_t destruction_system::aircraft_step(uint32_t const task) {
  auto const actor{e.find(e.get<int16_t>(task + 12))};
  if(!actor) {
    return 0;
  }
  auto const phase{e.get<uint8_t>(task + 14)};
  e.put<uint8_t>(task + 14, phase + 1);
  auto const radius{e.get<int16_t>(0x480330 + e.get<uint32_t>(actor + 0x7f) * 2)};
  auto const position{e.vector<int32_t>(actor + 0x25)};
  auto const velocity{e.vector(actor + 0x95)};
  if(phase == 0) {
    effect({effect_motion::moving, 0x112, position, velocity, 24, 0, radius * (e.dos_demo() ? 4 : 2), 0});
    attached_blast(actor, radius);
    return 48;
  }
  if(phase == 1) {
    auto const delay{15 - static_cast<uint16_t>(random(static_cast<uint16_t>(narrow32(int64_t{1} - e.get(actor + 0x83)))))};
    trail(actor, 8, 1, 4, 3);
    return (delay < 3 ? 2 : delay) * 16;
  }
  if(phase == 2) {
    explosion(actor, 0x4663c8);
    auto const scale{e.dos_demo() ? radius * 16 : (radius < 1921 ? radius * 8 : 0)};
    effect({effect_motion::moving, 0x112, e.vector<int32_t>(actor + 0x25), e.vector(actor + 0x95), 24, -1, scale, 0});
    return 20;
  }
  if(phase == 3) {
    auto const parts{e.get<uint32_t>(e.get<uint32_t>(actor + 0xfb) + 0x5f)};
    auto const basis{e.basis(actor + 0x13)};
    // The DOS breakup (0x145ce) sends the third fragment up and spreads the four pieces faster.
    auto directions{std::array{basis[2], basis[0], e.dos_demo() ? basis[1] : basis[2], basis[0]}};
    for(size_t i{e.dos_demo() ? 3U : 2U}; i < directions.size(); ++i) {
      for(auto &v : directions[i]) {
        v = narrow16(-v);
      }
    }
    int const shift{e.dos_demo() ? 7 : 8};
    for(uint32_t i{0}; i < directions.size(); ++i) {
      vector3s scattered;
      for(size_t j{0}; j < 3; ++j) {
        scattered[j] = narrow16(velocity[j] + (directions[i][j] >> shift));
      }
      auto const piece{effect({effect_motion::moving, e.get<int16_t>(parts + i * 2), position, scattered, 480, 3276, 0, 0})};
      offset_trail(piece, {}, 7, 4, 16, 2);
    }
    e.put(0x4645f8, int64_t{e.get(0x4645f8)} + 1);
    e.put<uint32_t>(actor + 0x87, e.get<uint32_t>(actor + 0x87) & ~0x8000U);
  }
  return 0;
}

} // namespace flanker::simulation::detail
