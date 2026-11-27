#pragma once
#include <deque>
#include "flight/keyboard.h"
#include "network/session_actions.h"
#include "network/session_flow.h"
#include "render/actor_animation.h"
#include "render/detail/cockpit_views.h"
#include "resources/recording.h"
#include "simulation/detail/ai_aircraft.h"
#include "simulation/detail/collision_schedule.h"
#include "simulation/detail/damage.h"
#include "simulation/detail/damage_fragments.h"
#include "simulation/detail/destruction.h"
#include "simulation/detail/ejection.h"
#include "simulation/detail/mission_spawn.h"
#include "simulation/detail/mission_tasks.h"
#include "simulation/detail/player_aircraft.h"
#include "simulation/detail/player_sensors.h"
#include "simulation/detail/scenery_history.h"
#include "simulation/detail/surface_batteries.h"
#include "simulation/detail/task_queue.h"
#include "simulation/detail/weapon_deployment.h"
#include "simulation/mission_runtime.h"

namespace flanker::simulation {

struct mission_runtime::implementation {
  static constexpr uint32_t dos_scenery_blast_task{0x2059dc};
  implementation(game_data const &data, mission const &scenario, flight::controls &input, bool replay, uint8_t detail,
    std::optional<mission_network> online = {}, int fragment_multiplier = default_damage_fragment_multiplier);
  game_data const &data;
  mission scenario;
  flight::controls &input;
  detail::world_state e;
  weapon_catalogue weapons;
  angle_table angles;
  std::optional<mission_network> online;
  network::session_outbox network_outbox;
  network::actor_codec network_codec;
  network::actor_replication network_actors;
  network::session_commands network_commands;
  network::session_clock network_clock;
  network::session_flow network_flow;
  network::session_actions network_actions;
  std::deque<recorded_packet> incoming_packets;
  uint64_t network_elapsed{0};
  uint64_t network_time_base{0};
  uint32_t network_wall_base{0};
  bool network_driven{false};
  flight::terrain_queries terrain;
  flight::airports airports;
  detail::scenery_store scenery;
  detail::scenery_history history;
  detail::collision_schedule collision;
  detail::task_queue tasks;
  detail::mission_tasks special_tasks;
  detail::player_aircraft player;
  detail::player_sensors sensors;
  detail::weapon_deployment deployment;
  detail::surface_sensors surface_sensors;
  detail::surface_weapons surface_weapons;
  detail::damage_system damage;
  detail::explosion_system explosions;
  detail::destruction_system destruction;
  detail::damage_fragments fragments;
  detail::ejection_system ejection;
  detail::mission_spawner spawner;
  actor_animation appearance;
  flight::keyboard keys;
  flanker::detail::cockpit_views head;
  std::vector<runtime_event> events;
  debrief_log flight_log;
  input_recorder recorder;
  std::optional<input_playback> playback;
  uint32_t start_tick{0};
  uint32_t host_modifiers{0};
  std::array<bool, 128> held_keys{};
  bool playback_complete{false};
  bool recording_interrupted{false};
  std::optional<flight::joystick_sample> stick;
  flight::joystick_profile stick_profile;
  uint8_t ground_detail{3};
  std::vector<waypoint> display_route;
  uint32_t guard{0};
  uint8_t fine{0};
  static uint32_t constexpr player_address{detail::player_aircraft::address};

  void initialise();
  void populate(bool client = false);
  void find_observer_subject();
  void connect_network();
  void set_network_time(uint32_t milliseconds);
  void receive_network(uint8_t sender, uint32_t received_at, std::span<uint8_t const> payload);
  void connect();
  void connect_combat();
  void connect_input();
  void aircraft_camera_key(uint32_t camera, uint8_t code);
  void read_input();
  void surface(std::span<uint8_t const> descriptor);
  void register_side(uint8_t side);
  int32_t expire_contacts(uint32_t country);
  int32_t random(uint16_t bound);
  void record(runtime_event::kind type, std::initializer_list<int32_t> values);
  uint32_t allocate_actor(size_t size);
  uint32_t make_task(uint32_t type, size_t size, uint32_t delay);
  void destroy_actor(uint32_t actor);
  uint32_t run_task(uint32_t task);
  void release_task(uint32_t task);
  int32_t tick_actor(uint32_t actor);
  void move_actor(uint32_t actor, bool fine = true);
  void event(uint32_t actor, detail::actor_event const &event);
  int32_t player_call(detail::player_request kind, std::span<int32_t const> args);
  detail::ai_aircraft ai(uint32_t actor);
  bool visible(uint32_t first, uint32_t second) const;
  detail::actor_reference ground_target(vector3i const &position, int32_t radius, uint16_t include, uint16_t exclude);
  void group_event(uint32_t actor, int32_t code, int32_t value, bool all = false);
  void group_complete(uint32_t actor);
  uint32_t make_effect(detail::effect_request const &request);
  uint32_t make_projectile(detail::projectile_request const &request);
  uint32_t make_surface_shot(detail::surface_shot const &request);
  uint32_t make_trail(uint32_t parent, uint8_t colour, uint8_t width, int32_t extent, uint8_t flags, bool insert = true, std::optional<vector3s> offset = {});
  void explode(uint32_t source, uint32_t position_actor, uint32_t definition, uint32_t contact = 0);
  void step();
};

} // namespace flanker::simulation
