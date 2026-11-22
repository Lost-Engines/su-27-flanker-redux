#pragma once
#include <optional>
#include "simulation/detail/shared_contacts.h"

namespace flanker::simulation::detail {

/// Original search radar and up to six simultaneous guidance channels.
class surface_sensors {
public:
  surface_sensors(world_state &world, angle_table const &angles)
    : e{world},
      angles{angles} {}
  std::function<bool(uint32_t, uint32_t)> line_of_sight = [](uint32_t, uint32_t)->bool {throw format_error{"surface visibility is not connected"};};
  std::function<int32_t(uint16_t)> random = [](uint16_t)->int32_t {throw format_error{"surface random source is not connected"};};
  std::function<void(actor_event const &)> notify = [](actor_event const &){throw format_error{"surface events are not connected"};};
  contact_recorder record_contact = [](int16_t, uint8_t){throw format_error{"surface contact recording is not connected"};};

  void initialise_search(uint32_t state, uint32_t definition, uint32_t owner);
  bool search(uint32_t state, uint32_t output, uint32_t count);
  void channel(uint32_t state, uint32_t target, int32_t active = 0, int32_t mount = -1, int32_t timer = 0, int32_t phase = 0);
  void initialise_tracker(uint32_t state, uint32_t definition, uint32_t owner);
  int free_channel(uint32_t state) const;
  int first_channel(uint32_t state) const;
  std::optional<vector3s> tracking_direction(uint32_t state) const;
  bool tracking_tick(uint32_t state);
  bool acquire(uint32_t state, uint32_t target);
  bool detect(uint32_t definition, uint32_t owner, uint32_t target, vector3s &direction,
    int32_t &distance, bool acquisition = true, bool height_gate = true, bool ignore_ecm = false) const;
private:
  world_state &e;
  angle_table const &angles;
  int channels(uint32_t state) const;
  void visibility_cache(uint32_t state);
  void event(uint32_t owner, uint32_t target, int16_t code, int16_t value);
  int32_t radar(uint32_t target, vector3s const &direction, int32_t range, bool ignore_ecm) const;
};

} // namespace flanker::simulation::detail
