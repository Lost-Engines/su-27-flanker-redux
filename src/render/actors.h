#pragma once
#include <functional>
#include <optional>
#include "render/types.h"
#include "resources/game_data.h"

namespace flanker {

inline constexpr uint16_t damage_chip_model{0x10b}; // PATCHS

struct actor_view {
  uint16_t model{0};
  uint32_t flags{0};
  uint32_t type{0x3000};
  model_transform pose;
  std::vector<int16_t> parameters;
  std::function<void(model_transform &, std::vector<int16_t> &)> compose;
  uint32_t address{0};
  std::optional<uint32_t> random_seed{}; // Private SSH rotations for a cosmetic fragment.
};

enum class actor_drawing {
  model,
  point,
  sprite
};

struct actor_projection {
  actor_drawing kind{actor_drawing::model};
  double depth{0};
  int16_t distance{0};
  model_transform transform;
  point2s point{};
  uint8_t colour{8};
};

double scene_sort_depth(vector3i const &position, view_context const &view);
std::optional<actor_projection> project_actor(actor_view const &actor,
  game_data::model_metadata const &metadata, view_context const &view,
  model_transform const &camera, uint8_t detail_shift = 0, uint8_t palette_base = 0);

void repeat_clouds(std::span<actor_view> actors, vector3i const &camera, std::function<void(actor_view const &)> const &emit, double detail_distance = 1.0);

class cloud_layer {
public:
  explicit cloud_layer(game_data const &data);
  void create(int32_t weather, int32_t height, uint32_t seed);
  void draw(vector3i const &camera, std::function<void(actor_view const &)> const &emit, double detail_distance = 1.0);
  bool active() const;
  int32_t height() const;
  uint32_t random_state() const;
  std::span<actor_view const> actors() const;

private:
  std::array<uint16_t, 8> models;
  std::array<actor_view, 7> objects;
  bool present{false};
  int32_t level{0};
  uint32_t seed{0};
};

struct sun_projection {
  int32_t glare{0};
  std::optional<point2s> point;
};

sun_projection project_sun(view_context const &view, bool clouds, int32_t cloud_height, int32_t strength, bool dos_demo = false);

} // namespace flanker
