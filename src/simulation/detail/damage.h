#pragma once
#include "flight/airports.h"
#include "simulation/detail/scenery.h"

namespace flanker::simulation::detail {

void remember_area_damage(world_state &world, vector3i const &position, int16_t radius, int16_t power, int16_t kind, uint16_t source);

class damage_system {
public:
  damage_system(world_state &world, scenery_store &scenery, flight::airports const &airports)
    : e{world},
      scenery{scenery},
      airports{airports} {}
  std::function<void(actor_event const &)> notify = [](auto const &){throw format_error{"damage events are not connected"};};
  std::function<void(uint16_t, uint32_t)> aircraft_destroy = [](uint16_t, uint32_t){throw format_error{"aircraft destruction is not connected"};};
  std::function<void(uint32_t, uint8_t, uint32_t)> scenery_destroy = [](uint32_t, uint8_t, uint32_t){throw format_error{"scenery destruction is not connected"};};
  std::function<void(vector3i const &, int16_t, int16_t, int16_t, uint16_t)> record_area = [](auto const &, int16_t, int16_t, int16_t, uint16_t){throw format_error{"blast recording is not connected"};};
  void direct(uint32_t actor, int16_t power, uint16_t source);
  void area(vector3i const &position, int16_t power, int16_t radius, int16_t kind, uint16_t source);
private:
  world_state &e;
  scenery_store &scenery;
  flight::airports const &airports;
};

} // namespace flanker::simulation::detail
