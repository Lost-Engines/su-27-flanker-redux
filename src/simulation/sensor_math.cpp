#include "sensor_math.h"
#include <algorithm>
#include <cstdlib>
#include "simulation/detail/world_state.h"

namespace flanker::simulation {

int32_t infrared_range(vector3s const &forward, vector3s const &direction) {
  int32_t const cosine{dot14(direction, forward)};
  return shift_left(narrow16(narrow16((cosine >> 1) + 16384) * 3750 >> 14), 8);
}

int32_t radar_range(detail::world_state const &world, uint32_t const target, vector3s const &direction, int32_t const base_range, bool const ignore_ecm) {
  auto const model{world.get<uint32_t>(target + 0x7f) & 511U};
  auto const extent{world.get<int16_t>(0x480330 + model * 2)};
  int32_t const size{extent >> 5};
  int32_t const category{size <= 10 ? 10 : size < 25 ? 20 : size < 35 ? 25 : 45};
  // The upper two bits belong to the retail actor state used by Redux.
  int const reduction{ignore_ecm ? 0 : 2 * (world.get<uint8_t>(target + 0x8c) & 63)};
  if(world.showcase != demo_edition::none) {
    // Both 1995 showcases use model size here (September 0x44ec8, October 0x444150).
    return divide(narrow32(int64_t{category - reduction} * base_range), 45);
  }
  auto const forward{world.vector(target + 0x13)};
  int16_t const cosine{narrow16(-dot14(forward, direction))};
  int16_t factor{narrow16((16384 - (std::abs(int{cosine}) >> 1)) * ((cosine >> 4) + 16384) >> 14)};
  factor = narrow16((factor * category >> 13) & ~1);
  factor = narrow16(factor - reduction);
  factor = std::min<int16_t>(45, factor);
  return divide(narrow32(int64_t{factor} * base_range), 45);
}

} // namespace flanker::simulation
