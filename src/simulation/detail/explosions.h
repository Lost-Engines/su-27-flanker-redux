#pragma once
#include "math/attitude.h"
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

enum class effect_motion {
  stationary,
  moving,
  directed
};
struct effect_request {
  effect_motion motion{effect_motion::stationary};
  int32_t model{0};
  vector3i position{};
  vector3s velocity{};
  int32_t duration{0};
  int32_t drag{0};
  int32_t scale{0};
  int32_t speed{0};
  bool dropped_store{false};
};

class explosion_system {
public:
  explicit explosion_system(world_state &world) : e{world} {}
  std::function<void(effect_request const &)> effect = [](auto const &){ throw format_error{"explosion effects are not connected"}; };
  std::function<int32_t(uint16_t)> random = [](uint16_t)->int32_t { throw format_error{"explosion random source is not connected"}; };
  std::function<void(int32_t, int32_t)> sound = [](int32_t, int32_t){ throw format_error{"explosion sound is not connected"}; };
  std::function<void(int16_t, vector3i const &, int16_t)> crater = [](int16_t, auto const &, int16_t){ throw format_error{"explosion crater is not connected"}; };
  std::function<void(int16_t, vector3i const &, int16_t, int32_t)> record_crater = [](int16_t, auto const &, int16_t, int32_t){ throw format_error{"crater recording is not connected"}; };
  std::function<void(vector3i const &, int16_t, int16_t, int32_t)> record_blast = [](auto const &, int16_t, int16_t, int32_t){ throw format_error{"blast recording is not connected"}; };
  std::function<void(uint32_t, int16_t, int16_t)> direct_damage = [](uint32_t, int16_t, int16_t){ throw format_error{"explosion direct damage is not connected"}; };
  std::function<void(vector3i const &, int16_t, int16_t, int16_t, int16_t)> area_damage = [](auto const &, int16_t, int16_t, int16_t, int16_t){ throw format_error{"explosion area damage is not connected"}; };
  std::function<void(uint16_t)> network_retire = [](uint16_t){ throw format_error{"explosion retirement transport is not connected"}; };
  std::function<void(uint16_t,int16_t,uint16_t)> network_direct_damage = [](uint16_t,int16_t,uint16_t){ throw format_error{"explosion direct damage transport is not connected"}; };
  std::function<void(vector3i const &,int16_t,int16_t,int16_t,uint16_t)> network_area_damage = [](auto const &,int16_t,int16_t,int16_t,uint16_t){ throw format_error{"explosion area damage transport is not connected"}; };
  void explode(uint32_t source, vector3i &position, uint32_t definition, uint32_t contact = 0, uint32_t position_address = 0);
private:
  world_state &e;
};

} // namespace flanker::simulation::detail
