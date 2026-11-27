#pragma once
#include <bitset>
#include <unordered_map>
#include "flight/terrain_queries.h"
#include "render/scene.h"
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

/// Presentation debris has its own motion and random stream. The original actors
/// keep their mission identifiers, retirement ticks and network updates.
class damage_fragments {
public:
  explicit damage_fragments(int multiplier);
  void load_wreckage_models(world_state const &world);
  void track(world_state const &world, uint32_t actor, bool retiring, flight::terrain_queries const &terrain);
  void scenery(vector3i const &position, uint32_t seed, flight::terrain_queries const &terrain);
  void forget(uint32_t actor);
  bool hidden(uint32_t actor) const;
  void advance(flight::terrain_queries const &terrain);
  void append(world_scene &scene, sine_table const &sines, int eighths) const;

private:
  struct source {
    vector3i previous;
    bool hidden;
  };
  struct piece {
    uint16_t model{};
    vector3i previous{}, position{}, velocity_q14{};
    basis3s basis{identity_basis()};
    int32_t drag{}, age{};
    uint32_t seed{};
    std::array<int16_t, 2> spin{};
  };
  int multiplier;
  std::bitset<512> wreckage_models;
  std::unordered_map<uint32_t, source> sources;
  std::vector<piece> airborne;
  void scatter(vector3i const &position, vector3s const &inherited, int32_t drag, uint32_t seed,
    bool keep_first_velocity, flight::terrain_queries const &terrain);
};

} // namespace flanker::simulation::detail
