#include "collision_schedule.h"
#include <algorithm>
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/object_contact.h"

namespace flanker::simulation::detail {

collision_schedule::collision_schedule(world_state &world, flight::terrain_queries const &terrain)
  : e{world},
    terrain{terrain} {
  scenery = [](uint32_t, int32_t, bool)->int32_t {throw format_error{"scenery contact search is not connected"};};
}

int32_t collision_schedule::step(uint32_t const actor, uint32_t const state) {
  auto const radius{actor == 0x481d50 ? e.get<int16_t>(0x47e9ac + (e.get<uint32_t>(actor + 0x7f) & 511) * 18) : 0};
  e.put(0x462a68, radius);
  if(!e.get<uint8_t>(state + 4)) {
    e.put<uint8_t>(state + 4, 35);
    auto const speed{e.get(actor + 0x91)};
    if(speed > 0) {
      auto const altitude{e.get(actor + 0x29)};
      if(altitude < 6400) {
        auto const interval{scenery(actor, shift_left(narrow32(int64_t{speed} + radius * 4 + 600), 3), (e.get<uint8_t>(state + 2) & 8) != 0)};
        if(interval == 0) {
          return 2;
        }
        if(interval < 1 || interval > 8) {
          throw format_error{"invalid scenery collision interval"};
        }
        e.put<uint8_t>(state + 4, interval);
      } else {
        auto const approach{narrow16((speed >> 1) - e.get<int16_t>(actor + 0x97))};
        if(approach > 0 && ((altitude - 6400) >> 5) < approach) {
          auto const interval{divide(altitude - 6400, approach)};
          if(interval < 35) {
            e.put<uint8_t>(state + 4, interval);
          }
        }
      }
      auto const interval{e.get<uint8_t>(state + 4)};
      e.put<uint8_t>(state + 4, interval < 3 ? 1 : interval - 2);
    }
  }
  if(!e.get<uint8_t>(state + 5)) {
    e.put<uint8_t>(state + 5, 112);
    auto cursor{e.get<uint32_t>(0x482450)};
    for(size_t count{0}; ; ++count) {
      if(count > 65536) {
        throw format_error{"cyclic collision actor list"};
      }
      auto const other{e.next_actor(cursor, 0x1000)};
      if(!other) {
        break;
      }
      if(!(e.get<uint8_t>(other + 0x87) & 8) || other == actor) {
        continue;
      }
      auto const position{e.vector<int32_t>(actor + 0x25)};
      auto const target{e.vector<int32_t>(other + 0x25)};
      auto distance{approximate_distance(ai_difference(position, target))};
      auto const combined{(e.get<int16_t>(0x47e9ac + (e.get<uint32_t>(other + 0x7f) & 511) * 18) + radius) * 32};
      int32_t interval;
      if(narrow32(int64_t{distance} - combined) < 0) {
        interval = oriented_contact(e, actor, other);
        if(!interval) {
          e.put<uint32_t>(0x47e988, other);
          return 4;
        }
      } else if(distance < 30000) {
        auto const velocity{e.vector<int16_t>(actor + 0x95)};
        auto const other_velocity{e.vector<int16_t>(other + 0x95)};
        vector3s relative;
        vector3s delta;
        vector3i velocity_delta;
        for(size_t j{0}; j < 3; ++j) {
          relative[j] = narrow16(velocity[j] - other_velocity[j]);
          velocity_delta[j] = relative[j];
          delta[j] = narrow16(int64_t{target[j]} - position[j]);
        }
        auto const magnitude{narrow16(approximate_distance(velocity_delta))};
        relative = normalise14(relative).first;
        auto const along{dot14(delta, relative)};
        distance -= narrow32(int64_t{distance} + combined) >> 4;
        interval = along > 0 && narrow32(int64_t{distance} - along) < 0 && magnitude > 0 ? divide(distance, magnitude) : 24;
      } else {
        interval = distance >> 11;
      }
      if(interval < e.get<uint8_t>(state + 5)) {
        e.put<uint8_t>(state + 5, interval);
      }
    }
    auto const interval{e.get<uint8_t>(state + 5)};
    e.put<uint8_t>(state + 5, interval < 3 ? 1 : interval - 2);
  }
  return ground_collision_step(e, actor, terrain, state) ? 1 : 0;
}

} // namespace flanker::simulation::detail
