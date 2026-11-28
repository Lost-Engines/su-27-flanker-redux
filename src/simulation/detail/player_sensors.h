#pragma once
#include "math/attitude.h"
#include "simulation/detail/actor_reference.h"
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

bool sight_ground_intersection(vector3i &result, vector3i const &origin, vector3s const &direction);

class weapon_deployment;

/// Pylon and lock outcome observed in the original showcase.
struct confirmed_release {
  int station{-1};
  uint32_t target{};
  uint32_t selected_store{};
};

class player_sensors {
public:
  explicit player_sensors(world_state &world, uint32_t state = 0x481b80);
  std::function<bool(uint32_t)> visible = [](uint32_t)->bool {throw format_error{"sensor terrain visibility is not connected"};};
  std::function<void(actor_event const &)> notify = [](auto const &){throw format_error{"sensor event delivery is not connected"};};
  std::function<void()> scan_complete = []{throw format_error{"sensor scan notification is not connected"};};
  std::function<bool(vector3i const &, vector3i const &)> ground_visible = [](auto const &, auto const &)->bool {throw format_error{"ground sight visibility is not connected"};};
  std::function<actor_reference(vector3i const &, int32_t, uint16_t, uint16_t)> find_ground_target = [](auto const &, int32_t, uint16_t, uint16_t)->uint32_t {throw format_error{"ground sight target search is not connected"};};
  std::function<void(int32_t, int32_t)> sound = [](int32_t, int32_t){throw format_error{"weapon sound is not connected"};};
  std::function<void(uint32_t, uint32_t)> camera_key = [](uint32_t, uint32_t){throw format_error{"sensor camera command is not connected"};};
  void initialise();
  void clear_weapon_cues();
  void tick(weapon_deployment &deployment, confirmed_release const *recorded = nullptr);
  void ground_distance();
  void ground_geometry();
  void ground_initialise();
  void ground_slew();
  void ground_track();
  void geometry(uint32_t target);
  void angles(bool level);
  void search();
  void close_combat_search();
  void track();
  void air_launch_solution();
  void infrared_boresight();
  bool object_launch_solution(uint32_t target);
  void radar_ground_launch();
  bool weapon_sight_intersection();
  bool weapon_sight_slew();
  bool weapon_sight_track();
  void ground_missile_solution();
  void emitter_launch_solution();
  void air_gun_solution();
  void ground_gun_solution();
  void bomb_solution();
  void release_point_solution();
  void cluster_solution();
  void clear_contacts();
  void clear_radar();
  void clear_infrared();
  void reset_track();
  void reset_weapon();
  void weapon_direction();
  uint16_t select_slot(int32_t index);
  uint16_t select_class(int32_t code);
  bool next_weapon();
  void cycle_weapon();
  void default_weapon();
  void mode_changed();
private:
  world_state &e;
  uint32_t s;
  sine_table sin;
  angle_table atan;
  template<typename type = int32_t> type get(uint32_t offset) const {
    return e.get<type>(s + offset);
  }
  template<typename type = int32_t> void put(uint32_t offset, int64_t value) {
    e.put<type>(s + offset, value);
  }
  int contacts() const;
  int slots() const;
  void clear_references();
  void emit(uint32_t actor, int16_t code, int16_t value = 0);
  int32_t radar(uint32_t actor, int32_t range, bool ignore_ecm) const;
  int32_t infrared(uint32_t actor) const;
};

} // namespace flanker::simulation::detail
