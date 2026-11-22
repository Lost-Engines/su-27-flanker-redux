#pragma once
#include <utility>
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

/// A native local reference; keeps lazily created scenery alive until its caller
/// transfers ownership or finishes using it. Borrowed values serve test callbacks.
class actor_reference {
public:
  actor_reference(uint32_t value = 0) : value{value} {}
  actor_reference(world_state &world, uint32_t slot)
    : world{&world},
      slot{slot} {}
  actor_reference(actor_reference const &) = delete;
  actor_reference &operator=(actor_reference const &) = delete;
  actor_reference(actor_reference &&other) noexcept
    : value{other.value},
      world{std::exchange(other.world, nullptr)},
      slot{other.slot} {}
  actor_reference &operator=(actor_reference &&other) {
    if(this != &other) {
      release();
      value = other.value;
      world = std::exchange(other.world, nullptr);
      slot = other.slot;
    }
    return *this;
  }
  ~actor_reference() {
    release();
  }
  void reset(uint32_t actor) {
    if(world) {
      world->reference(slot, actor);
    } else {
      value = actor;
    }
  }
  operator uint32_t() const {
    return world ? world->get<uint32_t>(slot) : value;
  }
private:
  uint32_t value{0};
  world_state *world{nullptr};
  uint32_t slot{0};
  void release() {
    if(world) {
      world->reference(slot, 0);
      world->blocks.erase(slot);
      world = nullptr;
    }
  }
};

} // namespace flanker::simulation::detail
