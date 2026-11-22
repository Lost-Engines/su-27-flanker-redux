#pragma once
#include "math/fixed.h"
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

/// Cannon rounds and unguided rockets, including surface-mount launches.
class ballistic_actor {
public:
  ballistic_actor(world_state &world, uint32_t actor)
    : e{world},
      a{actor} {}
  std::function<int32_t()> collision = []()->int32_t {throw format_error{"ballistic contact is not connected"};};
  std::function<void(uint32_t, uint32_t)> explosion = [](uint32_t, uint32_t){throw format_error{"ballistic explosion is not connected"};};
  void aircraft_launch(uint32_t parent, vector3s const &offset, uint32_t definition);
  void surface_launch(vector3s const &direction, vector3i const &position, uint32_t definition, uint32_t parent, int32_t lifetime);
  int32_t tick();
private:
  world_state &e;
  uint32_t a;
  void prepare(uint32_t definition, uint8_t flags, uint16_t interval);
  void finish_pose();
};

} // namespace flanker::simulation::detail
