#pragma once
#include <array>
#include <cstdint>
#include "math/fixed.h"
#include "flight/input.h"
#include "flight/model.h"

namespace flanker::flight {

struct controller_sample {
  uint32_t system_flags{0};
  uint32_t damage{0};
  int32_t altitude{0};
  int32_t bank{0};
  int32_t pitch{0};
  int32_t pitch_acceleration{0};
  int32_t precise_speed{0};
  int32_t speed{0};
  int16_t roll_rate{0};
  int16_t pitch_rate{0};
  int16_t angle_of_attack{0};
  int16_t vertical_basis{0};
  model flight_model{model::retail};
  int32_t mass{0};
  int32_t wing_area{65};
};

struct controller {
  uint16_t enabled{0x23};
  uint16_t active{0};
  int16_t bank_gain{3};
  int16_t pitch_gain{6};
  int16_t target_pitch{0};
  int16_t target_bank{0};
  std::array<int16_t, 4> correction{};
  std::array<int16_t, 4> output{};
  int32_t target_altitude{0};

  void update(controls &manual, controller_sample const &sample, sine_table const &sine);

private:
  void hold_pitch(controller_sample const &sample);
};

} // namespace flanker::flight
