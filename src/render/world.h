#pragma once
#include <array>
#include <functional>
#include <vector>
#include "render/actors.h"
#include "render/models.h"
#include "render/raster.h"
#include "render/scene.h"
#include "render/trails.h"

namespace flanker {

model_transform camera_transform(view_context &view, vector3i position, basis3s basis, vector3s light);
vector3i transform_position(model_transform const &transform, vector3i const &position);

class world_renderer {
public:
  explicit world_renderer(game_data const &data);
  void draw(view_context view, model_transform const &camera, framebuffer &target, bool sky = true, std::span<actor_view const> actors = {}, std::span<smoke_trail> trails = {}, world_scene *scene = nullptr, uint32_t hidden_actor = 0);
  void material_selector(uint32_t address);
  bool terrain_only{false};
  bool editor_map{false};
  cloud_layer clouds;
  bool sun_enabled{false};
  int32_t sun_strength{0};
  int32_t glare{0};
  uint8_t actor_detail_shift{0};
  uint8_t palette_base{0};
  std::array<int16_t, 128> parameters{1};
  size_t queued_count{0};
  size_t command_count{0};

private:
  friend struct world_renderer_probe;
  struct queued_item {
    double depth{0};
    std::vector<draw_command> commands;
    uint16_t model{0};
    model_transform transform;
    int16_t distance{0};
    bool effect{false};
    std::vector<int16_t> parameters;
    uint32_t animation_id{};
    std::optional<uint32_t> random_seed{};
  };
  void actor(actor_view const &actor, view_context const &view, model_transform const &camera);
  void sky(view_context const &view);
  void ground_detail(prepared_model context, view_context const &view);
  void node(terrain_node const &node, prepared_model const &context, model_renderer &renderer);
  void flat(terrain_node const &node, prepared_model const &context, view_context const &view);
  void mesh(terrain_node const &node, prepared_model context, view_context const &view);
  void scenery(terrain_node const &node, prepared_model const &context, view_context const &view);
  void marks(std::vector<point2s> points, double depth, uint8_t colour, uint32_t bitmap);
  void polygon(std::vector<point2s> points, double depth, uint8_t mode, uint8_t colour, uint8_t background, uint8_t edge, uint16_t pattern);
  world_scene *live_scene{nullptr};
  game_data const &data;
  std::vector<queued_item> queue;
  indexed_image sun_image;
  indexed_image scaled_sun;
  indexed_image const &sun_sprite(view_context const &view);
  std::array<std::array<uint8_t, 7>, 10> flat_styles;
  std::array<std::array<uint8_t, 4>, 17> mesh_styles;
  std::array<uint16_t, 7> radii;
  std::array<uint8_t, 32> mapping;
  std::optional<std::array<uint8_t, 32>> shade_gains;
  uint32_t selected_materials{0};
  uint32_t random_state{1};
};

} // namespace flanker
