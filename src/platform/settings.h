#pragma once
#include <string>
#include "platform/window.h"
#include "flight/input.h"
#include "render/video.h"
#include "resources/font.h"
#include "resources/game_data.h"

namespace flanker {
struct game_settings {
  bool joystick{false};
  bool mirrors{true};
  bool smooth{false};
  int sound{0};
  int detail{3};
  int device_index{-1};
  int dead_zone{2};
  double detail_distance{default_detail_distance};
  std::string device_guid;
  std::string device_name;
  std::array<int, 4> units{1, 0, 0, 0};                                        // Speed, weight, altitude, distance (editor only).
  std::array<uint8_t, 10> side_colours{231, 221, 222, 220, 227, 232, 223, 233, 224, 225};
  std::array<int, 4> axes{0, 1, -1, -1};
  std::array<bool, 4> invert{false, false, false, true};
  std::array<int16_t, 3> centres{};
  std::array<uint16_t, 4> buttons{1, 16, 2, 32};
  flight::joystick_profile profile() const;
};
game_settings load_settings();
void save_settings(game_settings const &settings);
bool calibrate_joystick(game_settings &settings);
std::optional<flight::joystick_sample> sample_joystick(game_settings const &settings);

class mission_editor;
class settings_menu {
public:
  enum class action {
    none,
    apply,
    cancel
  };
  settings_menu(game_data const &data, game_settings const &current);
  ~settings_menu();
  auto palette() const->std::array<rgb, 256>;
  action update(window const &input);
  void draw(framebuffer &target) const;
  game_settings value;
private:
  std::unique_ptr<mission_editor> planner;
};
} // namespace flanker
