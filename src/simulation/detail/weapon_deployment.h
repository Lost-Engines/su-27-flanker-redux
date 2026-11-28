#pragma once
#include "simulation/detail/explosions.h"

namespace flanker::simulation::detail {

enum class projectile_kind {
  missile,
  bomb,
  ballistic
};
struct projectile_request {
  projectile_kind kind{projectile_kind::ballistic};
  uint32_t parent{0};
  uint32_t target{0};
  uint32_t definition{0};
  vector3s offset{};
  vector3s direction{};
};

class weapon_deployment {
public:
  explicit weapon_deployment(world_state &world) : e{world} {}
  /// Factories insert their newly constructed actors into the world immediately.
  std::function<uint32_t(projectile_request const &)> projectile = [](auto const &)->uint32_t {throw format_error{"projectile factory is not connected"};};
  std::function<uint32_t(effect_request const &)> effect = [](auto const &)->uint32_t {throw format_error{"countermeasure factory is not connected"};};
  std::function<void(uint32_t, uint8_t, uint8_t, int32_t, uint8_t)> trail = [](uint32_t, uint8_t, uint8_t, int32_t, uint8_t){throw format_error{"weapon trail factory is not connected"};};
  void launch(uint32_t payload, uint32_t parent, uint32_t target, int32_t slot, uint32_t selected_store = 0);
  void release(uint32_t payload, uint32_t parent, int32_t slot, uint32_t target = 0);
  void countermeasures(uint32_t parent);
  std::pair<uint16_t, int16_t> jettison(uint32_t payload, uint32_t parent);
private:
  world_state &e;
  uint32_t slot_address(uint32_t payload, int32_t slot) const;
  void remove_mass(uint32_t actor, uint32_t definition);
  void changed(uint32_t payload, int32_t slot);
};

} // namespace flanker::simulation::detail
