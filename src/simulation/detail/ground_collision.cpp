#include "ground_collision.h"
#include <algorithm>
#include "math/fixed.h"

namespace flanker::simulation::detail {

bool ground_collision_step(world_state &e, uint32_t const actor, flight::terrain_queries const &terrain, uint32_t const counters_address) {
  auto const state{counters_address ? counters_address : actor + 0x182};
  uint16_t next{e.get<uint16_t>(state)};
  std::array<uint8_t, 4> counters;
  for(uint32_t i{0}; i < 4; ++i) {
    counters[i] = e.get<uint8_t>(state + 2 + i);
  }
  if(!counters[2] || !counters[3]) {
    throw format_error{"object collision checks require the full scheduler"};
  }
  auto const finish{[&](bool hit){
    e.put<uint16_t>(state, next);
    for(uint32_t i{0}; i < 4; ++i) {
      e.put<uint8_t>(state + 2 + i, counters[i]);
    }
    return hit;
  }};
  auto const place{[&](vector3i const &position){
    e.set_vector(actor + 0x25, position);
    auto fine{position};
    for(auto &x : fine) {
      x = shift_left(x, 3);
    }
    e.set_vector(actor + 0x73, fine);
  }};
  if(!counters[1]) {
    counters[1] = 35;
    auto position{e.vector<int32_t>(actor + 0x25)};
    auto const velocity{e.vector(actor + 0x95)};
    if(counters[0] & 1) {
      auto end{position};
      for(size_t i{0}; i < 3; ++i) {
        end[i] = narrow32(int64_t{end[i]} + velocity[i] * 32);
      }
      auto const contact{terrain.segment(position, end)};
      if(contact.fraction >= 0) {
        counters[1] = static_cast<uint8_t>(contact.fraction >> 9);
        if(!counters[1]) {
          if(!contact.position) {
            throw format_error{"terrain collision has no point"};
          }
          place(*contact.position);
          return finish(true);
        }
      }
    } else {
      int16_t const approach{narrow16((e.get(actor + 0x91) >> 2) - velocity[1])};
      if(approach > 0 && (position[1] >> 5) < approach) {
        counters[1] = static_cast<uint8_t>(divide(position[1], approach));
        if(!counters[1]) {
          if(int64_t{position[1]} + velocity[1] < 0) {
            int16_t const height{narrow16(position[1])};
            for(size_t i : {0U, 2U}) {
              position[i] = narrow32(int64_t{position[i]} - divide(velocity[i] * height, velocity[1]));
            }
            position[1] = 0;
            place(position);
            return finish(true);
          }
          counters[1] = 1;
        }
      }
    }
    counters[1] = static_cast<uint8_t>(counters[1] < 3 ? 1 : counters[1] - 2);
  }
  next = counters[1];
  if(counters[0] & 2) {
    next = std::min<uint16_t>(next, counters[2]);
  }
  if(counters[0] & 4) {
    next = std::min<uint16_t>(next, counters[3]);
  }
  counters[1] = static_cast<uint8_t>(counters[1] - next);
  if(counters[0] & 2) {
    counters[2] = static_cast<uint8_t>(counters[2] - next);
  }
  if(counters[0] & 4) {
    counters[3] = static_cast<uint8_t>(counters[3] - next);
  }
  return finish(false);
}

} // namespace flanker::simulation::detail
