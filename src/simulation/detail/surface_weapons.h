#pragma once
#include "math/fixed.h"
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

struct surface_shot {
  bool missile{false};
  uint32_t owner{0};
  uint32_t target{0};
  uint32_t weapon{0};
  uint32_t option{0};
  vector3s offset{};
  vector3s direction{};
  vector3i position{};
  int32_t lifetime{0};
};
struct surface_aim {
  int32_t ticks{0};
  vector3s direction{};
  vector3i position{};
};

/// The game's 56-byte weapon mounts and their gun/missile firing routines.
class surface_weapons {
public:
  explicit surface_weapons(world_state &world) : e{world} {}
  /// Factories construct actors; registration follows separately in native order.
  std::function<uint32_t(surface_shot const &)> projectile = [](auto const &)->uint32_t { throw format_error{"surface projectile factory is not connected"}; };
  std::function<uint32_t(uint32_t, uint8_t, uint8_t, int32_t, uint8_t)> trail = [](uint32_t, uint8_t, uint8_t, int32_t, uint8_t)->uint32_t { throw format_error{"surface trail factory is not connected"}; };
  std::function<void(uint32_t)> register_actor = [](uint32_t){ throw format_error{"surface actor registration is not connected"}; };
  std::function<void(int16_t, uint32_t, int32_t)> schedule_reload = [](int16_t, uint32_t, int32_t){ throw format_error{"surface reload scheduling is not connected"}; };

  void initialise(uint32_t state, uint32_t layout, uint32_t owner);
  void assign(uint32_t state, uint32_t target);
  bool available(uint32_t state) const;
  surface_aim gun_aim(uint32_t state) const;
  surface_aim missile_aim(uint32_t state) const;
  void reload(uint32_t state, bool owner_exists);
  int32_t gun_fire(uint32_t state, uint32_t result);
  int32_t missile_fire(uint32_t state, uint32_t result, uint32_t cooldown, uint32_t option);
  int32_t update(uint32_t state, uint32_t result, uint32_t cooldown, uint32_t option);
private:
  world_state &e;
};

vector3s mount_transform(basis3s const &basis, vector3s const &vector);
vector3s mount_inverse(basis3s const &basis, vector3s const &vector);

} // namespace flanker::simulation::detail
