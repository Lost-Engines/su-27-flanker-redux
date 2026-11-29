#pragma once
#include "render/animation.h"
#include "render/cockpit.h"
#include "render/detail/cameras.h"
#include "render/lighting.h"
#include "render/tactical_map.h"
#include "render/video.h"
#include "render/world.h"
#include "resources/editor_catalog.h"
#include "resources/font.h"
#include "simulation/mission_runtime.h"

namespace flanker {

enum class flight_camera {
  cockpit,
  outside,
  tower,
  chase,
  ground,
  stores,
  stores_chase,
  ships,
  tactical_map,
  launch_clock
};

struct follow_selector {
  unsigned function_key{0};                                                    // Zero selects from all camera subjects.
  size_t number{0};                                                            // One-based.
};
follow_selector parse_follow_selector(std::string_view text);

struct camera_subject {
  int16_t id;
  unsigned function_key;
  std::string name;
  std::string_view side;
};

class flight_view {
public:
  explicit flight_view(game_data const &data, palette_source palette = palette_source::automatic);
  std::optional<double> horizontal_fov;
  double detail_distance{default_detail_distance};
  void look(int x_steps, int y_steps);
  void centre(bool down = false);
  void select(flight_camera camera);
  void key(int scan_code, uint32_t modifiers = 0);
  flight_camera selected() const;
  void event(simulation::runtime_event const &event);
  void click(simulation::mission_runtime &mission, int x, int y);
  std::vector<camera_subject> opening_subjects(simulation::mission_runtime const &mission, unsigned function_key = 0) const;
  void follow(simulation::mission_runtime &mission, camera_subject const &subject);
  std::array<rgb, 256> const &palette() const;
  void draw(framebuffer &target, flight::player_telemetry const &player, int32_t tick, unsigned sub_tick = 0);
  void draw(framebuffer &target, simulation::mission_runtime &mission);
private:
  friend struct flight_view_probe;
  game_data const &data;
  world_renderer world;
  tactical_map_renderer map;
  mission_clock clock;
  model_animation animation;
  detail::camera_state cameras;
  flight_camera camera_mode{flight_camera::cockpit};
  bool camera_changed{true};
  bool crash_camera{false};
  bool cycle_subject{false};
  uint32_t selection_modifiers{0};
  struct {
    uint32_t controller{0};
    int16_t subject_id{0};
  } opening_follow;
  bool outside_camera() const;
  bool chase_camera() const;
  std::vector<std::pair<int, uint32_t>> camera_keys;
  static uint32_t constexpr subject_address{0x481d50};
  uint32_t controller() const;
  void update_camera(flight::player_telemetry const &player, int32_t tick, unsigned sub_tick, simulation::detail::world_state *world);
  view_context projection(point2s size = {640, 480}) const;
  void draw_scene(framebuffer &target, flight::player_telemetry const &player, int32_t tick, unsigned sub_tick, simulation::mission_runtime *mission);
  void camera_world(simulation::detail::world_state const &world);
  uint32_t followed_actor{subject_address};
  void status_strip(framebuffer &target, int32_t tick, simulation::detail::world_state const *state) const;
  editor_catalog catalogue;
  bitmap_font status_font;
  time_lighting time_of_day;
  cockpit_renderer cockpit;
  framebuffer overlay;
  lighting_state lighting;
  palette_effects effects;
  std::array<rgb, 256> colours;
  bool light_initialised{false};
  int head_x{0};
  int head_y{0};
};

} // namespace flanker
