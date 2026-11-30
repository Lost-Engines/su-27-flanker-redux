#pragma once
#include <functional>
#include <optional>
#include "flight/model.h"
#include "io/address_space.h"
#include "resources/demo_edition.h"

namespace flanker::simulation::detail {

struct actor_event {
  int16_t sender{0};
  int16_t recipient{0};
  int16_t code{0};
  int16_t value{0};
};

/// Intrusive actor and event ordering retained for original-code comparisons.
class world_state : public address_space {
public:
  explicit world_state(data_tables const &image);
  demo_edition showcase{demo_edition::none};
  std::optional<flight::waypoint_steering> steering_override;
  bool terrain_relative_routes{false};                                         // Playback of older Redux tracks marked 'AC'.
  flight::waypoint_steering waypoint_steering_mode() const {
    if(steering_override) return *steering_override;
    // The original engine retained DOS steering for recordings through FM11.
    return get<uint32_t>(0x4643f8) <= 0x31314d46 ? flight::waypoint_steering::dos : flight::waypoint_steering::windows;
  }
  bool dos_demo() const { return showcase == demo_edition::dos; }
  bool early_aircraft_motion() const { return showcase != demo_edition::none; }
  std::function<uint32_t(size_t)> allocate;
  std::function<uint32_t(size_t)> allocate_temporary;
  std::function<void(uint32_t)> destroy_actor;
  std::function<void(uint32_t)> release_event;
  std::function<void(uint32_t)> update_placement = [](uint32_t){};
  std::function<void(uint32_t, uint32_t, uint32_t)> log = [](uint32_t, uint32_t, uint32_t){};
  std::function<int32_t(uint32_t)> actor_tick;
  std::function<void(uint32_t)> actor_move;
  std::function<void(uint32_t, actor_event const &)> dispatch_event;

  // Original network side effects; absent interfaces fail only when used.
  std::function<void(uint32_t)> send_created_actor = [](uint32_t){throw format_error{"actor creation transport is not connected"};};
  std::function<void(uint16_t)> send_removed_actor = [](uint16_t){throw format_error{"actor removal transport is not connected"};};
  std::function<void(actor_event const &, bool)> send_event = [](auto const &, bool){throw format_error{"actor event transport is not connected"};};

  static uint8_t bucket(int16_t identifier);
  void reference(uint32_t address, uint32_t value);
  uint32_t find(int16_t identifier) const;
  uint32_t next_actor(uint32_t &cursor, uint32_t mask) const;
  void register_actor(uint32_t actor);
  void register_remote_actor(uint32_t actor, uint16_t identifier);
  void remove_actor(uint32_t actor);
  void deactivate(uint32_t actor);
  uint32_t enqueue(actor_event const &event);
  void dispatch();
  void main_tick(uint32_t guard_address);
  int32_t ownership_check(uint32_t task);
private:
  void insert_actor(uint32_t actor, std::optional<uint16_t> identifier);
  uint32_t next_address{0x20000000};
  uint32_t u(uint32_t address) const {
    return get<uint32_t>(address);
  }
};

} // namespace flanker::simulation::detail
