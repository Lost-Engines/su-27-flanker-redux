#include "mission_rules.h"
#include <algorithm>
#include "math/fixed.h"

namespace flanker::simulation::detail {
void initialise_mission_rules(world_state &e) {
  // 0x416c50 converts through milliseconds / 125 before multiplying by 16.
  // Preserve its even-tick quantisation and signed 32-bit fine-clock wrap.
  auto const milliseconds{uint64_t{e.get<uint32_t>(0x482362)} * 1000 / 16};
  auto const tick{narrow32(static_cast<int64_t>((milliseconds / 125) * 16)) >> 3};
  e.put<uint64_t>(0x462b88, static_cast<int64_t>(milliseconds));
  e.put(0x462b90, tick);
  e.put(0x462b94, 0);
  e.put(0x462b70, tick);
  e.put<uint32_t>(0x465768, e.get<uint32_t>(0x482366));
  auto const flags{e.get<uint8_t>(0x48236e)};
  e.put<uint16_t>(0x464400, flags & 1);
  e.put<uint16_t>(0x464404, (flags & 2) ? 0 : 0x1001);
  e.put<uint16_t>(0x464408, (flags & 4) != 0);
  e.put<uint16_t>(0x4643fc, e.get<uint8_t>(0x48236a));
  e.put<uint16_t>(0x464414, e.get<uint8_t>(0x48236b) == 1);
  auto const strength{std::min(3, int{e.get<uint8_t>(0x482386)})};
  for(uint32_t j{0}; j < 15; ++j) {
    e.put<int16_t>(0x463830 + j * 2, (j < 13 ? 10 : 30) << strength);
  }
  e.put(0x481dd3, 80 << strength);
}
} // namespace flanker::simulation::detail
