#include "task_queue.h"

namespace flanker::simulation::detail {

task_queue::task_queue(world_state &world) : e{world} {
  run = [](uint32_t)->uint32_t { throw format_error{"timed task is not connected"}; };
  release = [this](uint32_t task){ e.blocks.erase(task); };
}

void task_queue::schedule(uint32_t const task, uint32_t const delay) {
  auto const now{e.get<uint32_t>(0x462b70)};
  e.put<uint32_t>(task + 8, now + delay);
  uint32_t previous{0};
  auto p{e.get<uint32_t>(0x47e270)};
  for(size_t count{0}; p && e.get<uint32_t>(p + 8) - now < delay; ++count) {
    if(count > 65536) {
      throw format_error{"cyclic timed task queue"};
    }
    previous = p;
    p = e.get<uint32_t>(p + 4);
  }
  e.put<uint32_t>(task + 4, p);
  e.put<uint32_t>(previous ? previous + 4 : 0x47e270, task);
}

void task_queue::advance() {
  auto p{e.get<uint32_t>(0x47e270)};
  for(size_t count{0}; p && e.get<uint32_t>(p + 8) <= e.get<uint32_t>(0x462b70); ++count) {
    if(count > 1000000) {
      throw format_error{"timed task callbacks did not settle"};
    }
    e.put<uint32_t>(0x47e270, e.get<uint32_t>(p + 4));
    if(auto const delay{run(p)}) {
      schedule(p, delay);
    } else {
      release(p);
    }
    p = e.get<uint32_t>(0x47e270);
  }
}

uint32_t task_queue::next_deadline() const {
  auto const p{e.get<uint32_t>(0x47e270)};
  return p ? e.get<uint32_t>(p + 8) : 0;
}

} // namespace flanker::simulation::detail
