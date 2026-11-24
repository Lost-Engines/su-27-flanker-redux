#pragma once
#include "math/attitude.h"
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

/// Original 0x3007 actor. Callback addresses remain data keys, not host pointers.
class missile_actor {
public:
  missile_actor(world_state &world, uint32_t actor)
    : e{world},
      a{actor} {}
  std::function<int32_t()> collision = []()->int32_t {throw format_error{"missile collision is not connected"};};
  std::function<void(vector3i &, uint32_t, uint32_t)> explosion = [](auto const &, uint32_t, uint32_t){throw format_error{"missile explosion is not connected"};};
  /// Shared-world path preserves the position reference passed by the original.
  std::function<void(uint32_t, uint32_t, uint32_t)> actor_explosion;
  std::function<void()> residual_effect = []{throw format_error{"missile residual effect is not connected"};};
  std::function<void(actor_event const &)> notify = [](auto const &){throw format_error{"missile events are not connected"};};
  std::function<bool(uint32_t)> illuminated = [](uint32_t)->bool {throw format_error{"missile illumination is not connected"};};
  std::function<std::pair<int32_t, int32_t>()> terrain_probe = []()->std::pair<int32_t, int32_t> {throw format_error{"missile terrain probe is not connected"};};

  void launch(uint32_t parent, vector3s const &offset, vector3s const &direction, uint32_t target, uint32_t definition, uint32_t owner = 0);
  int32_t tick();
  void event(int16_t code);
private:
  world_state &e;
  uint32_t a;
  template<typename type = int32_t> type get(uint32_t offset) const {
    return e.get<type>(a + offset);
  }
  template<typename type = int32_t> void put(uint32_t offset, int64_t value) {
    e.put<type>(a + offset, value);
  }
  void set_mode(uint16_t mode);
  void mark_changed();
  void request_explosion(uint32_t position_actor, uint32_t victim);
  int32_t expire();
  void propel(vector3s direction);
};

uint32_t select_seeker_candidate(world_state const &world, uint32_t mask, int32_t threshold, int32_t range, uint32_t observer, uint32_t current, vector3s const &direction);

} // namespace flanker::simulation::detail
