#pragma once
#include <optional>
#include "simulation/detail/explosions.h"

namespace flanker::simulation::detail {

void advance_fragment_velocity(vector3i &velocity_q14, int32_t drag);

class shape_effect {
public:
  shape_effect(world_state &world, uint32_t actor)
    : e{world},
      a{actor} {}
  std::function<int32_t(uint16_t)> random = [](uint16_t)->int32_t {throw format_error{"effect random source is not connected"};};
  void initialise(effect_request const &request);
  int32_t tick();
  void render_state(uint32_t state) const;
private:
  world_state &e;
  uint32_t a;
};

class blast_actor {
public:
  blast_actor(world_state &world, uint32_t actor)
    : e{world},
      a{actor} {}
  void initialise(uint32_t parent, int16_t radius);
  void initialise(vector3i const &position, int16_t radius, int32_t age);
  int32_t tick();
private:
  world_state &e;
  uint32_t a;
};

class trail_actor {
public:
  trail_actor(world_state &world, uint32_t actor)
    : e{world},
      a{actor} {}
  void initialise(uint32_t parent, uint8_t colour, uint8_t width, int32_t extent, uint8_t flags, std::optional<vector3s> offset = {});
  void rebase();
  int32_t tick();
private:
  world_state &e;
  uint32_t a;
  template<typename type = int32_t> type get(uint32_t offset) const {
    return e.get<type>(a + offset);
  }
  template<typename type = int32_t> void put(uint32_t offset, int64_t value) {
    e.put<type>(a + offset, value);
  }
};

} // namespace flanker::simulation::detail
