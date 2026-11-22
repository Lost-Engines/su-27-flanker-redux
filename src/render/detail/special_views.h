#pragma once
#include "io/address_space.h"

namespace flanker::detail {
inline uint32_t constexpr launch_clock_controller{0x4cfe60};
void enter_special_view(address_space &state, uint32_t controller);
void leave_special_view(address_space &state, uint32_t controller);
void repeat_special_view(address_space &state, uint32_t controller);
}
