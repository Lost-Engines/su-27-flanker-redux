#pragma once
#include "math/attitude.h"
#include "flight/model.h"
#include "flight/detail/player_state.h"
#include "resources/data_tables.h"

namespace flanker::flight::detail {

struct motion_environment {
  explicit motion_environment(data_tables const &image);
  model flight_model{model::retail};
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
