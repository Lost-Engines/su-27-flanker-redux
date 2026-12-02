#pragma once
#include "math/attitude.h"
#include "flight/model.h"
#include "flight/detail/player_state.h"
#include "resources/data_tables.h"

namespace flanker::flight::detail {

struct motion_environment {
  explicit motion_environment(data_tables const &image);
  model flight_model{model::retail};
  bool mig29_mod{false};
  bool on_belly(player_state const &p) const { return mig29_mod && !p.gear_down(); }
  static constexpr int32_t belly_drop{64}; // Two metres below the wheel contact height.
  sine_table sine;
  angle_table atan;
  int32_t side_coefficient{-5916};
  int32_t rudder{0};
  int32_t ground_height{162};
  int32_t ground_origin{32};
  vector3s wheel_offset{32, -129, 0};
};

void body_transform(player_state &player, motion_environment const &environment);
void movement(player_state &player, motion_environment const &environment, bool fine = true);

} // namespace flanker::flight::detail
