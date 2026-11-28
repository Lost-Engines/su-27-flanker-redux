#include "damage.h"
#include "simulation/detail/actor_reference.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/temporary_state.h"

namespace flanker::simulation::detail {

void remember_area_damage(world_state &e, vector3i const &position, int16_t const radius, int16_t const power, int16_t const kind, uint16_t const source) {
  auto const p{e.allocate(24)};
  e.set_vector(p, position);
  e.put<int16_t>(p + 12, radius);
  e.put<int16_t>(p + 14, power);
  e.put<int16_t>(p + 16, kind);
  e.put<uint16_t>(p + 18, source);
  e.put<uint32_t>(p + 20, e.get<uint32_t>(0x46285c));
  e.put<uint32_t>(0x46285c, p);
}

void damage_system::direct(uint32_t const actor, int16_t const power, uint16_t const source) {
  auto const identifier{e.get<uint16_t>(actor + 0x10)};
  uint32_t code{0x10};
  if(e.get(actor + 0x83) > 0) {
    e.put(actor + 0x83, int64_t{e.get(actor + 0x83)} - power);
    if(e.get(actor + 0x83) < 1) {
      code = 0x25;
      if(e.get<uint32_t>(actor + 0x87) & 0x10000) {
        aircraft_destroy(identifier, 2);
      }
      if((identifier & 0xf000) != e.get<uint16_t>(0x4645e8)) {
        e.put<uint32_t>(actor + 0x87, e.get<uint32_t>(actor + 0x87) & ~15U);
      } else {
        notify({0, narrow16(identifier), 5, 0});
      }
    } else {
      code = 0x0d;
      notify({0, narrow16(identifier), 6, power});
    }
  }
  e.log(code, actor, source);
}

void damage_system::area(vector3i const &position, int16_t const power, int16_t const radius, int16_t const kind, uint16_t const source) {
  temporary_state storage{e, 40};
  auto const iterator{storage.address()};
  bool changed{false};
  actor_reference held{e, e.allocate_temporary(4)};
  {
    scenery.begin(iterator, position, (radius + 200) * 32, 0);
    for(;;) {
      auto const actor{scenery.next(iterator)};
      held.reset(actor);
      if(!actor) {
        break;
      }
      auto const model{e.get<uint32_t>(actor + 0x7f)};
      auto const metadata{0x47e9a8 + (model & 511) * 18};
      auto delta{ai_difference(e.vector<int32_t>(actor + 0x25), position)};
      delta[1] = 0;
      auto const length{approximate_distance(delta)};
      if((e.get<uint8_t>(actor + 0xaa) & 128) || length >= (e.get<int16_t>(metadata + 4) + radius) * 32 || e.get(actor + 0x83) < 1) {
        continue;
      }
      e.put(actor + 0x83, int64_t{e.get(actor + 0x83)} - power);
      uint32_t code{0x0a};
      if(model == 328) {
        auto const &airport{airports.nearest(e.vector<int32_t>(actor + 0x25))};
        auto const state{e.get<uint32_t>(airport.identifier + 34)};
        e.put(state + 6, int64_t{e.get(0x462b70)} + (e.get<uint32_t>(0x4643f8) == 0x30314d46 ? 3840 : 9600));
      }
      if(e.get(actor + 0x83) < 1) {
        code = 0x22;
        if(e.get<uint32_t>(actor + 0x87) & 0x6000) {
          code = 0x26;
          if(e.dos_demo()) {
            // 0x149f4 queues this unit for removal in the same main tick.
            e.put<uint32_t>(actor + 0x87, e.get<uint32_t>(actor + 0x87) & ~0x8000U);
            e.put(0x4645f8, int64_t{e.get(0x4645f8)} + 1);
          }
          notify({0, e.get<int16_t>(actor + 0x10), 5, 0});
        }
        uint8_t const phase{kind == 8 ? uint8_t{0} : (e.get<uint16_t>(0x47e9b2 + model * 18) & 0x400) ? uint8_t{1} : uint8_t{3}};
        e.put(actor + 4, int64_t{e.get(actor + 4)} + 1);
        scenery_destroy(actor, phase, 2);
      } else if(e.get<uint32_t>(actor + 0x87) & 0x2000) {
        code = 0x0e;
        notify({0, e.get<int16_t>(actor + 0x10), 6, power});
      }
      if(e.get<uint32_t>(actor + 0x87) & 0x40000) {
        code |= 0x200;
      } else if(e.get<uint16_t>(0x47e9b2 + model * 18) & 8) {
        code |= 0x400;
      }
      e.log(code, actor, source);
      changed = true;
    }
  }
  if(changed && (e.get<uint32_t>(0x482860) & 2)) {
    record_area(position, radius, power, kind, source);
  }
}

} // namespace flanker::simulation::detail
