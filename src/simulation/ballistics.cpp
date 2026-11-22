#include "ballistics.h"
#include <algorithm>
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation {

bomb_estimate predict_bomb(vector3i const &position, vector3s const &velocity, uint32_t const flags) {
  int32_t const horizontal{integer_sqrt(static_cast<uint32_t>(narrow32(int64_t{velocity[0]} * velocity[0] + int64_t{velocity[2]} * velocity[2])))};
  int32_t const vertical{velocity[1] - (flags == 0x222 ? 0 : 2)};
  int32_t const terminal{flags == 0x221 || flags == 0x224 ? -70 : -100};
  std::array<int32_t, 2> const drag{flags == 0x221 ? 80360 : flags == 0x224 ? 40180 : 2511, flags == 0x221 ? 80360 : flags == 0x224 ? 40180 : flags == 0x222 ? 6696 : 2511};
  int32_t const numerator{shift_left(vertical - terminal, 14)};
  int32_t const gravity{numerator > 0 ? 20090 : -2512};
  int32_t const transition{divide(numerator, gravity)};
  int32_t const height{narrow32(int64_t{narrow32(int64_t{vertical} * transition)} - (narrow32(int64_t{narrow32(int64_t{gravity} * transition) >> 4} * transition) >> 11) + position[1])};
  bomb_estimate result;
  if(height > 0) {
    result.ticks = narrow32(int64_t{transition} - divide(height, terminal));
  } else {
    int32_t const initial{divide(shift_left(vertical, 14), gravity)};
    int32_t ticks{integer_sqrt(static_cast<uint32_t>(narrow32(int64_t{divide(shift_left(position[1], 9), gravity >> 6)} + narrow32(int64_t{initial} * initial))))};
    if(gravity < 0) {
      ticks = -ticks;
    }
    result.ticks = narrow32(int64_t{ticks} + initial);
  }
  auto const direction{normalise14({velocity[0], 0, velocity[2]}).first};
  result.count = drag[0] == drag[1] ? 1 : 2;
  for(size_t n{0}; n < result.count; ++n) {
    int32_t const coefficient{drag[n]};
    int32_t speed{narrow32(int64_t{horizontal} - (static_cast<uint32_t>(narrow32(int64_t{coefficient >> 3} * result.ticks)) >> 11))};
    int32_t travel{result.ticks};
    if(speed < 0) {
      speed = 0;
      travel = divide(shift_left(horizontal, 14), coefficient);
    }
    uint32_t const first{static_cast<uint32_t>(narrow32(int64_t{coefficient} * travel)) >> 4};
    uint32_t const lost{static_cast<uint32_t>(narrow32(int64_t{first} * travel)) >> 11};
    auto &impact{result.impacts[n]};
    for(size_t j{0}; j < 3; ++j) {
      impact[j] = j == 1 ? 0 : narrow32(int64_t{position[j]} + narrow32(int64_t{velocity[j]} * travel) - narrow32(int64_t{lost} * direction[j] >> 14));
      if(flags == 0x224) {
        impact[j] = narrow32(int64_t{impact[j]} + narrow16(direction[j] * narrow16((90 - narrow16(speed)) * 16) >> 14));
      }
    }
  }
  return result;
}

std::pair<vector3s, int16_t> gun_lead(vector3i const &position, vector3s const &shooter_velocity, vector3i const &target_position, vector3s const &target_velocity, vector3s const &target_rates, uint32_t const target_flags, int16_t const muzzle_speed) {
  auto const [direction, length]{detail::ai_unit(detail::ai_difference(target_position, position))};
  vector3s relative;
  for(size_t j{0}; j < 3; ++j) {
    relative[j] = narrow16(shooter_velocity[j] - target_velocity[j]);
  }
  if(target_flags & 0x10000) {
    auto velocity{target_velocity};
    for(auto &x : velocity) {
      x = narrow16(x * 8);
    }
    auto const correction{cross14(velocity, {0, target_rates[1], target_rates[2]})};
    for(size_t j{0}; j < 3; ++j) {
      relative[j] = narrow16(relative[j] - correction[j]);
    }
  }
  int32_t const closure{dot14(relative, direction)};
  int32_t const speed{std::max(200, int{narrow16(muzzle_speed + narrow16(closure))})};
  int16_t const ticks{narrow16(divide(shift_left(length, 4), speed))};
  int16_t const drop{narrow16(ticks * 20090 >> 19)};
  vector3s correction;
  for(size_t j{0}; j < 3; ++j) {
    correction[j] = narrow16(divide(shift_left(narrow16(relative[j] - (j == 1 ? drop : 0)), 14), muzzle_speed));
  }
  int16_t const factor{narrow16(16384 - narrow16(divide(shift_left(narrow16(-narrow16(closure)), 14), muzzle_speed)))};
  vector3s aimed;
  for(size_t j{0}; j < 3; ++j) {
    aimed[j] = narrow16(narrow16(direction[j] * factor >> 14) - correction[j]);
  }
  return {normalise14(aimed).first, narrow16(ticks >> 4)};
}

} // namespace flanker::simulation
