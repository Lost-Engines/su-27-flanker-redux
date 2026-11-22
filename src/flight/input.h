#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace flanker::flight {

struct joystick_profile {
  std::array<std::array<int16_t, 4>, 3> calibration{{{0, 328, 16056, 16056}, {0, 328, 16056, 16056}, {0, 328, 16056, 16056}}};
  std::vector<std::array<int16_t, 2>> throttle_curve{{-16384, 0}, {12110, 3560}, {16384, 4096}};
  bool rudder{false};
  bool throttle{false};
};
struct joystick_sample {
  std::array<int16_t, 4> axes{};                                               // Roll, pitch, rudder, throttle; calibrated raw values.
  uint16_t buttons{0};                                                         // Original held-action mask after host button mapping.
};

struct controls {
  int16_t pitch{0};
  int16_t roll{0};
  int16_t rudder{0};
  int16_t throttle{0};
  int16_t trim_roll{0};
  int16_t trim_pitch{0};
  int16_t trim_rudder{0};
  uint16_t held{0};
  uint16_t trim_held{0};
  int16_t left_throttle{0};
  int16_t right_throttle{0};
  int16_t pitch_step{8};
  int16_t pitch_acceleration{0};

  void update();
  void update_joystick(joystick_profile const &profile, joystick_sample const &sample);
private:
  void update_trim();
  void keyboard_throttle();
};

uint16_t merge_joystick_buttons(uint16_t held, uint16_t previous, uint16_t current);
int16_t joystick_throttle(std::span<std::array<int16_t, 2> const> curve, int16_t value);
int16_t joystick_response(std::array<int16_t, 4> calibration, int16_t value);

} // namespace flanker::flight
