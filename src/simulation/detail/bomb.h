#pragma once
#include "math/fixed.h"
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

class bomb_actor {
public:
  bomb_actor(world_state &world, uint32_t actor)
    : e{world},
      a{actor} {}
  std::function<bool()> collision = []()->bool {throw format_error{"bomb collision is not connected"};};
  std::function<void(uint32_t)> explosion = [](uint32_t){throw format_error{"bomb explosion is not connected"};};
  void release(uint32_t parent, vector3s const &offset, uint32_t definition, uint32_t target = 0);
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

void move_projectile(world_state &world, uint32_t actor, bool fine = true);

} // namespace flanker::simulation::detail
