#include "controller.h"
#include <algorithm>
#include <cstdlib>

namespace flanker::flight {
namespace {

int32_t angle_error(int32_t const current, int32_t const target) {
  int32_t const difference{current - target};
  return difference > 8192 ? 16384 - difference : difference < -8192 ? -16384 - difference : difference;
}

int32_t multiply(int32_t const a, int32_t const b) {
  return narrow32(int64_t{a} * b);
}

} // anonymous namespace

void controller::hold_pitch(controller_sample const &sample) {
  int32_t const error{angle_error(sample.pitch, target_pitch)};
  int32_t value{narrow32((int64_t{sample.pitch_acceleration} + divide(sample.pitch_rate * 9, 6)) * 32 + pitch_gain * error)};
  if(sample.flight_model == model::dos_demo) {
    value = std::clamp(divide(int64_t{value >> 3} * divide(sample.mass, sample.wing_area), 75), -96, 96);
  } else {
    value = std::clamp(multiply(value & -8, 1625) >> 14, -48, 48);
  }
  correction[0] = narrow16(std::clamp(int{narrow16(correction[0] + value)}, -2048, 2048));
}

void controller::update(controls &manual, controller_sample const &sample, sine_table const &table) {
  /// Sample the mode mask once; initialising a hold does not run it in this same tick.
  uint16_t const mask{static_cast<uint16_t>(enabled & active)};
  if(mask & 1) {
    if(sample.system_flags & 0x100) {
      active = 32;
      target_altitude = std::max(1600, sample.altitude);
      correction[1] = 0;
      correction[2] = 0;
    } else if(sample.system_flags & 0x80) {
      active = 12;
    }
  }
  if(mask & 2) {
    correction[1] = 0;
    correction[2] = 0;
    int const release{sample.flight_model == model::dos_demo ? 6 : 3};
    if(narrow16(std::abs(int{correction[0]})) < release * 16) {
      correction[0] = 0;
      active = 0;
    } else {
      correction[0] = narrow16(correction[0] - (correction[0] > 0 ? release : -release));
    }
  }
  if(mask & 32) {
    int32_t const delta{narrow32(int64_t{sample.altitude} - target_altitude)};
    int32_t const height_error{std::clamp(delta >> 1, -20000, 20000)};
    int32_t const taper{20000 - std::abs(height_error)};
    int32_t const speed{(multiply(sample.precise_speed >> 10, sample.vertical_basis) & -12289) >> 12};
    int32_t const amount{multiply(divide(multiply(speed, taper), 20000), taper)};
    int32_t const bank_cosine{std::max(5603, sine(narrow16(sample.bank) + 4096, table))};
    int32_t const low{sample.speed <= 399 ? -546 : divide(-218400, sample.speed)};
    int32_t const target{((16384 - bank_cosine) >> 4) + sample.angle_of_attack - narrow32(int64_t{height_error} + divide(amount, 20000))};
    target_pitch = narrow16(std::clamp(target, low, 1365));
    hold_pitch(sample);
  }
  if(mask & 4) {
    int32_t const error{angle_error(sample.bank, target_bank)};
    int32_t const amount{std::clamp(bank_gain * error + sample.roll_rate * 8, -64, 64)};
    correction[1] = narrow16(std::clamp(int{narrow16(correction[1] + amount)}, -2048, 2048));
  }
  if(mask & 8) {
    hold_pitch(sample);
  }
  output[3] = narrow16(std::clamp(correction[3] + manual.throttle, 0, (sample.damage & 192) ? 3560 : 4096));
  output[1] = narrow16(std::clamp(correction[1] + manual.roll, -4096, 4096));
  output[2] = narrow16(std::clamp(correction[2] + manual.rudder, -4600, 4600));
  output[0] = narrow16(std::clamp(correction[0] + manual.pitch, -4096, 2048));
  if(manual.pitch > 2048) {
    manual.pitch = 2048;
  }
}

} // namespace flanker::flight
