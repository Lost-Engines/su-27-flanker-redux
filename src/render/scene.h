#pragma once
#include <map>
#include <optional>
#include <variant>
#include "render/actors.h"
#include "render/plumes.h"
#include "render/trails.h"

namespace flanker {

struct trail_view {
  smoke_trail value;
  std::function<void(smoke_trail const &)> commit;
};
using scene_item = std::variant<actor_view, trail_view, smoke_plume>;

/// One presentation pass. Callbacks retain the original render-time state updates.
/// A scene is valid only until the simulation advances again.
struct world_scene {
  uint8_t detail_level{3};
  std::optional<uint32_t> animation_substep; // Eighths of a mission tick, shared by all views.
  uint32_t random_state{0};
  std::function<void(uint32_t)> commit_random;
  std::vector<actor_view> actors;
  std::vector<scene_item> late;
  std::map<std::array<uint16_t, 2>, terrain_node> placements;
  std::function<void(uint32_t, model_transform &, std::vector<int16_t> &)> compose;
};

} // namespace flanker
