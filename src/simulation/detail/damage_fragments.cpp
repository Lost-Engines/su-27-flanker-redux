#include "damage_fragments.h"
#include <algorithm>
#include "render/video.h"
#include "simulation/detail/effects.h"

namespace flanker::simulation::detail {
namespace {
bool touched_ground(flight::terrain_queries const &terrain, vector3i const &from, vector3i const &to) {
  return to[1] <= terrain.height(to) || (from != to && terrain.segment(from, to).position.has_value());
}
}

damage_fragments::damage_fragments(int const multiplier) : multiplier{multiplier} {
  if(multiplier < 0 || multiplier > maximum_damage_fragment_multiplier) {
    throw std::invalid_argument{"damage fragment multiplier out of range"};
  }
}

void damage_fragments::load_wreckage_models(world_state const &world) {
  for(uint32_t type{0}; type < 14; ++type) {
    auto const parts{world.get<uint32_t>(0x4663e0 + type * 99 + 0x5f)};
    for(uint32_t slot{0}; slot < 4; ++slot) {
      wreckage_models.set(world.get<uint16_t>(parts + slot * 2) & 511);
    }
  }
}

void damage_fragments::scatter(vector3i const &position, vector3s const &inherited, int32_t const drag, uint32_t const seed,
    bool const keep_first_velocity, flight::terrain_queries const &terrain) {
  if(!multiplier) return;
  random_sequence random{seed};
  int const ground{terrain.height(position)};
  for(int i{0}; i < multiplier; ++i) {
    piece chip;
    chip.model = damage_chip_model;
    chip.position = position;
    // The terrain mesh tests whole metres. Launch surface chips one metre clear.
    chip.position[1] = std::max(position[1], ground + 32);
    chip.previous = chip.position;
    chip.drag = drag;
    for(size_t axis{0}; axis < 3; ++axis) {
      int const kick{keep_first_velocity && !i ? 0 : random.next(200) - 100};
      int speed{inherited[axis] + kick};
      if(axis == 1 && position[1] <= ground + 32) speed = std::max(16, std::abs(speed));
      chip.velocity_q14[axis] = speed * 16384;
    }
    chip.spin = {static_cast<int16_t>(96 + random.next(320)), static_cast<int16_t>(random.next(640) - 320)};
    chip.seed = random.state();
    airborne.push_back(chip);
  }
}

void damage_fragments::scenery(vector3i const &position, uint32_t const seed, flight::terrain_queries const &terrain) {
  scatter(position, {}, 3276 >> 4, seed, false, terrain);
}

void damage_fragments::track(world_state const &world, uint32_t const actor, bool const retiring, flight::terrain_queries const &terrain) {
  auto const model{static_cast<uint16_t>(world.get<uint32_t>(actor + 0x7f) & 511)};
  if(model != damage_chip_model && !wreckage_models.test(model)) return;
  auto const position{world.vector<int32_t>(actor + 0x25)};
  bool const chip{model == damage_chip_model};
  auto const [it, fresh]{sources.try_emplace(actor, position, chip)};
  auto &original{it->second};
  uint32_t const seed{world.get<uint16_t>(actor + 16) * 0x9e3779b9U + world.get<uint32_t>(0x462b70)};
  if(fresh && !retiring) {
    scatter(position, world.vector(actor + 0x95), world.get(actor + 0xb2), seed, chip, terrain);
  }
  if(original.hidden) return;
  if(touched_ground(terrain, original.previous, position)) {
    original.hidden = true;
  } else if(retiring || !world.get(actor + 0x91)) {
    // Continue the authored piece at its exact pose and velocity when the
    // original actor's 480-tick timer releases it from the simulation.
    piece wreckage;
    wreckage.model = model;
    wreckage.previous = wreckage.position = position;
    wreckage.velocity_q14 = world.vector<int32_t>(actor + 0xb6);
    wreckage.basis = world.basis(actor + 0x13);
    wreckage.drag = world.get(actor + 0xb2);
    wreckage.age = world.get(actor + 0xa6);
    wreckage.seed = seed;
    airborne.push_back(wreckage);
    original.hidden = true;
  }
  original.previous = position;
}

void damage_fragments::forget(uint32_t const actor) {
  sources.erase(actor);
}

bool damage_fragments::hidden(uint32_t const actor) const {
  auto const it{sources.find(actor)};
  return it != sources.end() && it->second.hidden;
}

void damage_fragments::advance(flight::terrain_queries const &terrain) {
  for(auto &p : airborne) {
    ++p.age;
    p.previous = p.position;
    advance_fragment_velocity(p.velocity_q14, p.drag);
    for(size_t axis{0}; axis < 3; ++axis) {
      p.position[axis] = narrow32(int64_t{p.position[axis]} + (p.velocity_q14[axis] >> 14));
    }
  }
  std::erase_if(airborne, [&](piece const &p){
    return touched_ground(terrain, p.previous, p.position);
  });
}

void damage_fragments::append(world_scene &scene, sine_table const &sines, int const eighths) const {
  for(auto const &p : airborne) {
    actor_view a;
    a.type = 0x3010;
    a.model = p.model;
    a.random_seed = p.seed;
    a.pose.basis = p.basis;
    for(size_t axis{0}; axis < 3; ++axis) {
      a.pose.position[axis] = narrow32(p.previous[axis] + (int64_t{p.position[axis]} - p.previous[axis]) * eighths / 8);
    }
    if(p.model == damage_chip_model) {
      // PATCHS grows for four ticks, then its native curve closes at tick 33.
      // Hold its open shape and turn its three authored random rotations into
      // a fixed starting orientation for a continuous tumble.
      a.parameters = {0, static_cast<int16_t>(std::min(p.age, 4))};
      for(size_t axis{0}; axis < p.spin.size(); ++axis) {
        auto const angle{int64_t{p.spin[axis]} * ((int64_t{p.age} - 1) * 8 + eighths) / 8};
        rotate(a.pose.basis, axis, narrow16(angle), sines);
      }
    } else {
      a.parameters = {0, narrow16(p.age)};
    }
    scene.late.emplace_back(std::move(a));
  }
}

} // namespace flanker::simulation::detail
