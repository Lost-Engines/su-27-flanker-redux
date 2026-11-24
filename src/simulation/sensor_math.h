#pragma once
#include "math/attitude.h"

namespace flanker::simulation {

namespace detail { class world_state; }

int32_t infrared_range(vector3s const &forward, vector3s const &direction);
int32_t radar_range(detail::world_state const &world, uint32_t target, vector3s const &direction, int32_t base_range, bool ignore_ecm = false);

} // namespace flanker::simulation
