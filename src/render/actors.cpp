#include "actors.h"
#include <algorithm>
#include "render/world.h"

namespace flanker {

std::optional<actor_projection> project_actor(actor_view const &actor,
  game_data::model_metadata const &metadata, view_context const &view,
  model_transform const &camera, uint8_t const detail_shift, uint8_t const palette_base) {
  vector3i difference;
  for(size_t i{0}; i < 3; ++i) {
    difference[i] = narrow32(int64_t{view.camera_position[i]} - actor.pose.position[i]);
  }
  double const physical_distance{static_cast<double>(approximate_distance(difference)) / static_cast<double>(uint64_t{1} << (view.detail_shift & 31))};
  int32_t const depth{static_cast<int32_t>(std::min(32767.0, physical_distance / view.detail_distance))};
  int32_t const maximum{metadata.maximum_distance};
  // The September actor drawer (0x2cc07 and 0x2cc56) tests the same half-depth
  // twice. Every actor inside that limit reaches the model drawing path.
  if((view.dos_demo ? depth >> 1 : depth) > maximum) {
    return {};
  }
  auto p{transform_position(camera, actor.pose.position)};
  for(size_t i{0}; i < 3; ++i) {
    p[i] = narrow32(int64_t{p[i]} * view.scales[i] >> 14);
  }
  int32_t const radius{metadata.radius * 32};
  int32_t const extent{narrow32(int64_t{radius} * view.scales[2] >> 14)};
  int32_t const limit{narrow32(int64_t{radius} * 3 + p[2])};
  if(narrow32(int64_t{p[2]} + extent) < 1 || limit <= p[1] || p[1] <= -int64_t{limit} || limit <= p[0] || p[0] <= -int64_t{limit}) {
    return {};
  }
  actor_projection result;
  result.depth = narrow16(depth);
  if(!view.dos_demo && maximum < 20000 && (maximum >> 1) < depth) {
    if(!(actor.flags & 0x10000) && actor.type != 0x3007) {
      return {};
    }
    for(size_t i{0}; i < 2; ++i) {
      result.point[i] = narrow16(divide(narrow32(int64_t{view.centre[i]} * (p[i] >> 5)), p[2] >> 5));
    }
    result.kind = (maximum >> 2) * 3 < depth ? actor_drawing::point : actor_drawing::sprite;
    result.colour = result.kind == actor_drawing::point ? static_cast<uint8_t>(palette_base + 8) : 8;
    return result;
  }
  result.distance = narrow16(shift_left(depth - (depth >> 2), detail_shift));
  result.transform.position = transform_position(camera, actor.pose.position);
  result.transform.projection_mode = narrow32(int64_t{extent >> 2} + extent + 1) < p[2] ? 0 : 31;
  for(size_t column{0}; column < 3; ++column) {
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += int32_t{camera.basis[j][i]} * actor.pose.basis[column][j];
      }
      result.transform.basis[column][i] = narrow16(narrow32(sum) >> 14);
    }
  }
  return result;
}

cloud_layer::cloud_layer(game_data const &data) {
  auto const raw{data.image.read(0x47ba80, 32)};
  for(size_t i{0}; i < models.size(); ++i) {
    models[i] = static_cast<uint16_t>(binary_view{raw}.read<uint32_t>(i * 4));
  }
}

void cloud_layer::create(int32_t const weather, int32_t const height, uint32_t const initial_seed) {
  if(present || weather != 1) {
    return;
  }
  present = true;
  level = std::clamp(height, 64000, 128000);
  seed = initial_seed;
  auto const random{[&]{
    seed = seed * 0x15a4e35U + 1;
    return seed;
  }};
  for(auto &a : objects) {
    a.model = models[random() & 7];
    a.pose.position = {static_cast<int32_t>(random() & 0xfffff), level, static_cast<int32_t>(random() & 0xfffff)};
  }
}

void cloud_layer::draw(vector3i const &camera, std::function<void(actor_view const &)> const &emit) {
  if(present) {
    repeat_clouds(objects, camera, emit);
  }
}

void repeat_clouds(std::span<actor_view> objects, vector3i const &camera, std::function<void(actor_view const &)> const &emit) {
  int32_t const x{narrow32((static_cast<uint32_t>(camera[0]) & 0xfff00000U) - 0x100000U)};
  int32_t const z{narrow32((static_cast<uint32_t>(camera[2]) & 0xfff00000U) - 0x100000U)};
  for(int east{0}; east < 3; ++east) {
    for(int north{0}; north < 3; ++north) {
      for(auto &a : objects) {
        a.pose.position[0] = narrow32(int64_t{a.pose.position[0] & 0xfffff} + x + east * 0x100000);
        a.pose.position[2] = narrow32(int64_t{a.pose.position[2] & 0xfffff} + z + north * 0x100000);
        emit(a);
      }
    }
  }
}

bool cloud_layer::active() const {
  return present;
}
int32_t cloud_layer::height() const {
  return level;
}
uint32_t cloud_layer::random_state() const {
  return seed;
}
std::span<actor_view const> cloud_layer::actors() const {
  return present ? std::span<actor_view const>{objects} : std::span<actor_view const>{};
}

sun_projection project_sun(view_context const &view, bool const clouds, int32_t const cloud_height, int32_t const strength, bool const dos_demo) {
  sun_projection result;
  int32_t z{view.light[2]};
  if(!(view.flags & 2) || (clouds && int64_t{cloud_height} + 12800 > view.camera_position[1])) {
    return result;
  }
  if(dos_demo) {
    // The DOS routine at 0x20a2c tests the horizontal and vertical angles independently.
    int const half_depth{z >> 1};
    if(half_depth <= 0 || std::abs(view.light[0]) > half_depth || std::abs(view.light[1]) > half_depth) {
      return result;
    }
    z = 2 * half_depth;
  } else if(z <= 13419) {
    return result;
  }
  if(z > 15395) {
    result.glare = narrow32(int64_t{divide(narrow16(z - 15395) * 16384, 1194)} * strength) >> 14;
  }
  z = view.scales[2] * z >> 14;
  point2s point;
  for(size_t i{0}; i < 2; ++i) {
    point[i] = narrow16(divide(view.centre[i] * (view.scales[i] * view.light[i] >> 14), z));
  }
  result.point = point;
  return result;
}

} // namespace flanker
