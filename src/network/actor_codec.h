#pragma once
#include "math/attitude.h"
#include "simulation/detail/world_state.h"

namespace flanker::network {

enum class actor_layout {
  base,
  moving,
  aircraft,
  remote_aircraft,
  surface,
  bomb,
  ballistic,
  effect,
  ejection,
  missile
};

/// Original actor update fields. The caller owns message framing and actor life.
class actor_codec {
public:
  actor_codec(simulation::detail::world_state &world, sine_table const &sines, angle_table const &angles)
    : e{world},
      sines{sines},
      angles{angles} {}
  std::function<void(uint32_t)> attach_effect_trail = [](uint32_t){throw format_error{"network effect trail creation is not connected"};};
  std::function<void(uint32_t, int32_t, int32_t)> select_ground_target;
  bytes encode(uint32_t actor, actor_layout layout);
  uint32_t decode(uint32_t actor, actor_layout layout, binary_reader &input);
private:
  simulation::detail::world_state &e;
  sine_table const &sines;
  angle_table const &angles;
  vector3s orientation(uint32_t actor) const;
  basis3s basis(vector3s const &angles) const;
  void write_base(uint32_t actor, bytes &output, bool moving);
  uint32_t read_base(uint32_t actor, binary_reader &input, bool moving);
  void write_aircraft(uint32_t actor, bytes &output);
  uint32_t read_aircraft(uint32_t actor, binary_reader &input);
  void write_special(uint32_t actor, actor_layout layout, bytes &output);
  uint32_t read_special(uint32_t actor, actor_layout layout, binary_reader &input);
  uint32_t read_remote_aircraft(uint32_t actor, binary_reader &input);
};

} // namespace flanker::network
