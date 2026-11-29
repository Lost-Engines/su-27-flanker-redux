#pragma once
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "resources/game_data.h"

namespace flanker {

enum class palette_source { automatic, retail, dos_demo, windows_demo };
inline constexpr size_t retail_palette_bytes{236 * 3};
using game_palette = std::array<uint8_t, 256 * 3>;
int32_t constexpr day_ticks{24 * 60 * 60 * 16};

struct colour_keyframe {
  int32_t tick{0};
  std::array<uint8_t, 238> record{};
};

struct lighting_state {
  lighting_state() = default;
  explicit lighting_state(game_data const &data);
  int32_t refresh_countdown{0};
  int32_t palette_countdown{0};
  colour_keyframe first;
  colour_keyframe last;
  int16_t diffuse{0};
  int16_t ambient{0};
  vector3s direction{};
  int32_t sun_strength{0};
  uint16_t view_flags{0};
  int16_t first_glow{0};
  int16_t second_glow{0};
  int16_t night_colour{0};
  game_palette palette{};
};

class time_lighting {
public:
  explicit time_lighting(game_data const &data, palette_source palette = palette_source::automatic);
  int update(lighting_state &state, int32_t time, std::function<void()> refresh_cockpit = {}) const;
  int32_t panel_brightness(uint32_t time) const;
  bool uses_demo_inks() const {return palette == palette_source::dos_demo || palette == palette_source::windows_demo;}

private:
  game_data const &data;
  palette_source palette;
  struct endpoint {
    int32_t tick;
    std::string name;
  };
  struct interval {
    int32_t start;
    int32_t end;
    uint16_t flags;
  };
  std::array<endpoint, 19> times;
  std::vector<interval> intervals;
  std::array<int32_t, 4> daylight;
};

struct palette_effects {
  int32_t filtered_g{0};
  int16_t previous_glare{0};
  int16_t previous_g{0};
  bool special_active{false};

  static int32_t filter_load(int32_t previous, int16_t load);
  void frame(lighting_state &lighting, int16_t g_load, int32_t glare,
    std::function<bool()> refresh, std::function<void(game_palette const &)> upload,
    std::function<void()> special, bool advance_load = true);
};

game_palette tint_palette(game_palette const &palette, int32_t strength, std::array<int32_t, 3> const &colour);
std::array<rgb, 256> display_palette(game_palette const &palette);

} // namespace flanker
