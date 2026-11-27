#pragma once
#include <array>
#include <map>
#include <utility>
#include "flight/player.h"
#include "render/instruments/hud.h"
#include "render/mirrors.h"
#include "render/raster.h"
#include "render/world.h"
#include "resources/font.h"

namespace flanker {

class cockpit_renderer {
public:
  explicit cockpit_renderer(game_data const &data, bool dos_palette = false);
  void draw(framebuffer &target, flight::player_telemetry const &player, int32_t tick, int head_x = 0, int head_y = 0, address_space *mission = nullptr, world_scene *scene = nullptr, view_context const &view = {}, vector3s light = {0, 12000, -10000}, framebuffer *hud_display = nullptr, double scale = 1);
  void brightness(int32_t value);
  void commands(framebuffer &target, std::span<instruments::command const> commands, instruments::point origin);
  void image(framebuffer &target, indexed_image const &image, instruments::point point) const;

private:
  void hud_commands(framebuffer &display, double scale, instruments::point from_centre, std::span<instruments::command const> list);
  std::array<std::pair<uint32_t, mirror_geometry>, 3> mirrors;
  world_scene *live_scene{nullptr};
  double detail_distance{1.0};
  game_data const &data;
  bool dos_palette;
  instruments::state values;
  angle_table atans;
  std::map<std::string, indexed_image> images;
  std::map<std::string, bytes> original_images;
  int32_t panel_brightness{0};
  world_renderer scenery;
  bitmap_font small_font;
  bitmap_font large_font;
};

} // namespace flanker
