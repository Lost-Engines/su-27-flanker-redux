#pragma once
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

/// Storage for native stack records used by address-based interfaces.
class temporary_state {
public:
  temporary_state(world_state &world, size_t size)
    : world{world},
      pointer{world.allocate_temporary(size)} {}
  ~temporary_state() {
    world.blocks.erase(pointer);
  }
  temporary_state(temporary_state const &) = delete;
  temporary_state &operator=(temporary_state const &) = delete;
  uint32_t address() const {
    return pointer;
  }
private:
  world_state &world;
  uint32_t pointer;
};

} // namespace flanker::simulation::detail
