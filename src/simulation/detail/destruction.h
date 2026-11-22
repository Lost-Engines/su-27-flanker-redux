#pragma once
#include "simulation/detail/explosions.h"

namespace flanker::simulation::detail {

class destruction_system {
public:
  explicit destruction_system(world_state &world) : e{world} {}
  std::vector<std::array<uint8_t, 21>> persisted;
  std::function<void(std::array<uint8_t,21> const &)> persist = [](auto const &){};
  std::function<uint32_t(effect_request const &)> effect = [](auto const &)->uint32_t { throw format_error{"destruction effects are not connected"}; };
  std::function<void(vector3i const &, int16_t, int32_t)> blast = [](auto const &, int16_t, int32_t){ throw format_error{"destruction blast is not connected"}; };
  std::function<void(uint32_t, int16_t)> attached_blast = [](uint32_t, int16_t){ throw format_error{"attached blast is not connected"}; };
  std::function<void(uint32_t, uint8_t, uint8_t, int32_t, uint8_t)> trail = [](uint32_t, uint8_t, uint8_t, int32_t, uint8_t){ throw format_error{"destruction trail is not connected"}; };
  std::function<void(uint32_t, vector3s const &, uint8_t, uint8_t, int32_t, uint8_t)> offset_trail = [](uint32_t, auto const &, uint8_t, uint8_t, int32_t, uint8_t){ throw format_error{"debris trail is not connected"}; };
  std::function<void(uint32_t, uint32_t)> explosion = [](uint32_t, uint32_t){ throw format_error{"destruction explosion is not connected"}; };
  std::function<void(uint32_t)> detach = [](uint32_t){ throw format_error{"placement detach is not connected"}; };
  std::function<void(uint32_t)> update = [](uint32_t){ throw format_error{"placement update is not connected"}; };
  std::function<void(uint32_t)> remove = [](uint32_t){ throw format_error{"placement removal is not connected"}; };
  std::function<int32_t(uint16_t)> random = [](uint16_t)->int32_t { throw format_error{"destruction random source is not connected"}; };
  int32_t scenery_step(uint32_t task);
  int32_t aircraft_step(uint32_t task);
private:
  world_state &e;
};

} // namespace flanker::simulation::detail
