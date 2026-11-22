#include "input.h"
#include <algorithm>
#include "math/fixed.h"

namespace flanker::flight {
namespace {

int16_t spring_axis(int16_t const value, int16_t const trim, uint16_t const held, uint16_t const positive, uint16_t const negative) {
  if(held & (positive | negative)) {
    auto v{narrow16(value - trim)};
    if(held & positive) {
      v = narrow16(v + 128);
    }
    if(held & negative) {
      v = narrow16(v - 128);
    }
    return static_cast<int16_t>(std::clamp(int{narrow16(v + trim)}, -4096, 4096));
  }
  if(value != trim) {
    auto v{narrow16(value - trim)};
    v = v > 4096 ? narrow16(v - 4096) : v < -4096 ? narrow16(v + 4096) : 0;
    return static_cast<int16_t>(std::clamp(int{narrow16(v + trim)}, -4096, 4096));
  }
  return value;
}

} // anonymous namespace

int16_t joystick_response(std::array<int16_t, 4> const calibration, int16_t const value) {
  auto const [centre, dead_zone, negative_range, positive_range]{calibration};
  int16_t const delta{narrow16(value - centre)};
  if(delta > dead_zone) {
    auto const amount{narrow16(delta - dead_zone)};
    if(amount > positive_range) {
      return 4096;
    }
    auto const q{narrow16(divide(amount * 4096, positive_range) * 2)};
    return narrow16(q * q >> 14);
  }
  if(delta + dead_zone < 0) {
    auto const amount{narrow16(-narrow16(delta + dead_zone))};
    if(amount > negative_range) {
      return -4096;
    }
    auto const q{narrow16(divide(amount * 4096, negative_range) * 2)};
    return narrow16(-(q * q >> 14));
  }
  return 0;
}

void controls::update_trim() {
  if(trim_held & 63) {
    std::array<int16_t *, 3> const trims{&trim_roll, &trim_pitch, &trim_rudder};
    for(size_t i{0}; i < trims.size(); ++i) {
      auto &value{*trims[i]};
      if(trim_held & (1U << (i * 2))) {
        value = narrow16(value + 16);
      }
      if(trim_held & (2U << (i * 2))) {
        value = narrow16(value - 16);
      }
      value = static_cast<int16_t>(std::clamp(int{value}, -2048, 2048));
    }
  }
}

void controls::update() {
  // Advance once per simulation tick, independently of display frame rate.
  update_trim();
  if(held & 12) {
    trim_pitch = 0;
    if(held & 4) {
      pitch = narrow16(std::min(4096, pitch + pitch_step));
    }
    if(held & 8) {
      pitch = narrow16(std::max(-4096, pitch - pitch_step));
    }
    pitch_acceleration = narrow16(pitch_acceleration + 1);
    pitch_step = narrow16(std::min(250, int{narrow16(pitch_step + pitch_acceleration)}));
  } else {
    pitch_step = 8;
    pitch_acceleration = 0;
  }
  roll = spring_axis(roll, trim_roll, held, 1, 2);
  rudder = spring_axis(rudder, trim_rudder, held, 64, 128);
  keyboard_throttle();
}
void controls::keyboard_throttle() {
  if(held & 48) {
    if(held & 16) {
      throttle = narrow16(std::min(4096, throttle + 32));
    }
    if(held & 32) {
      throttle = narrow16(std::max(0, throttle - 32));
    }
    left_throttle = throttle;
    right_throttle = throttle;
  }
}

uint16_t merge_joystick_buttons(uint16_t const held, uint16_t const previous, uint16_t const current) {
  return current == previous ? held : static_cast<uint16_t>((held & ~previous) | current);
}
int16_t joystick_throttle(std::span<std::array<int16_t, 2> const> const curve, int16_t const value) {
  if(curve.size() < 2 || !std::ranges::is_sorted(curve, {}, [](auto const &p){return p[0];})) {
    throw format_error{"invalid joystick throttle curve"};
  }
  if(value <= curve.front()[0]) {
    return curve.front()[1];
  }
  if(value >= curve.back()[0]) {
    return curve.back()[1];
  }
  auto const upper{std::ranges::lower_bound(curve, value, {}, [](auto const &p){return p[0];})};
  auto const &low{*(upper - 1)};
  auto const &high{*upper};
  auto const numerator{narrow32(int64_t{high[1] - low[1]} * narrow16(value - low[0]))};
  return narrow16(divide(numerator, high[0] - low[0]) + low[1]);
}
void controls::update_joystick(joystick_profile const &profile, joystick_sample const &sample) {
  update_trim();
  roll = narrow16(trim_roll - joystick_response(profile.calibration[0], sample.axes[0]));
  pitch = narrow16(trim_pitch - joystick_response(profile.calibration[1], sample.axes[1]));
  rudder = profile.rudder ? narrow16(trim_rudder - joystick_response(profile.calibration[2], sample.axes[2])) : spring_axis(rudder, trim_rudder, held, 64, 128);
  if(profile.throttle) {
    throttle = joystick_throttle(profile.throttle_curve, sample.axes[3]);
    left_throttle = right_throttle = throttle;
  } else {
    keyboard_throttle();
  }
}

} // namespace flanker::flight
