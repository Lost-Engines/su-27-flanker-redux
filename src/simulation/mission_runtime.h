#pragma once
#include <memory>
#include "flight/input.h"
#include "flight/player.h"
#include "network/session_protocol.h"
#include "render/scene.h"
#include "render/video.h"
#include "resources/debrief.h"
#include "resources/game_data.h"
#include "resources/mission.h"
#include "simulation/detail/world_state.h"

namespace flanker::simulation {

struct runtime_event {
  enum class kind {
    sound,
    sound_start,
    camera,
    contact,
    log,
    blast,
    crater,
    feedback,
    camera_input,
    settings
  };
  kind type;
  int32_t tick{0};
  std::array<int32_t, 8> values{};
};

struct mission_network {
  uint8_t slot{0};                                                             // Slot zero hosts; other slots join the host's world.
  std::function<void(network::session_packet const &)> send;
  std::function<void()> service;
  std::function<bool(uint8_t)> peer_active;
  std::function<size_t(uint8_t)> pending;
  std::function<uint32_t()> milliseconds;
};

/// Shared mission simulation. Presentation consumes events without advancing time.
class mission_runtime {
public:
  mission_runtime(game_data const &data, mission const &scenario, bool replay = false, uint8_t detail = 3,
    std::optional<mission_network> online = {}, int damage_fragment_multiplier = default_damage_fragment_multiplier);
  ~mission_runtime();
  mission_runtime(mission_runtime const &) = delete;
  mission_runtime &operator=(mission_runtime const &) = delete;
  flight::controls input;
  void step();                                                                 // One 1/128-second movement step; actors update every eight steps.
  void key(uint32_t scan_code);
  void release_keys();
  void joystick(std::optional<flight::joystick_sample> sample, flight::joystick_profile const &profile);
  void prepare_frame();
  void prepare_frame(int16_t milliseconds);
  void prepare_cockpit();
  int speed() const;
  bool fast_forward() const;
  void pause();
  void resume();
  void command(uint16_t actions, uint16_t navigation = 0);
  flight::player_telemetry telemetry() const;
  world_scene scene();
  std::optional<vector3i> tower_position(vector3i const &position);
  int32_t ticks() const;                                                       // Elapsed ticks; telemetry().mission_time is the absolute mission clock.
  uint8_t substep() const;
  bool player_present() const;
  bool player_crashed() const;
  detail::world_state const &world() const;
  detail::world_state &presentation_state();                                   // Original instrument drawing also updates targeting state.
  std::vector<runtime_event> take_events();
  debrief_log const &debrief() const;
  mission recorded_mission() const;
  bool can_save_recording() const;
  bool can_recover() const;
  void recover();
  mission saved_mission();                                                     // Original tactical save, not a suspended-machine snapshot.
  bool replaying() const;
  bool replay_finished() const;
  bool can_take_control() const;
  void take_control();
  bool network_ready() const;
  void network_join_request();
  void network_update();
  void network_advance();                                                      // Advance to the synchronised clock, with bounded catch-up.
  void network_receive(uint8_t sender, std::span<uint8_t const> payload);
  void network_leave();
private:
  friend struct mission_probe;
  struct implementation;
  std::unique_ptr<implementation> state;
};

} // namespace flanker::simulation
