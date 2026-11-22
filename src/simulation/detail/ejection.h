#pragma once
#include "math/attitude.h"
#include "simulation/detail/aircraft.h"

namespace flanker::simulation::detail {

class ejection_actor {
public:
  ejection_actor(world_state &world, uint32_t actor, sine_table const &sine, angle_table const &angles)
    : e{world},
      a{actor},
      sine{sine},
      angles{angles} {}
  std::function<void(uint32_t, int32_t)> eject = [](uint32_t, int32_t){throw format_error{"parachute creation is not connected"};};
  void initialise(uint32_t parent, vector3i const &offset, int32_t model);
  int32_t tick();
  void render_state(uint32_t state) const;
private:
  world_state &e;
  uint32_t a;
  sine_table const &sine;
  angle_table const &angles;
};

class ejection_system {
public:
  ejection_system(world_state &world, sine_table const &sine, angle_table const &angles);
  std::function<uint32_t(size_t)> allocate_actor;
  std::function<void(uint32_t)> register_actor;
  std::function<void(uint32_t, bool)> reset_camera;
  uint32_t eject(uint32_t parent, int32_t mode);
  uint32_t detach_brake_chute(uint32_t parent);
private:
  world_state &e;
  sine_table const &sine;
  angle_table const &angles;
};

} // namespace flanker::simulation::detail
