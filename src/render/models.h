#pragma once
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "render/geometry.h"
#include "resources/game_data.h"

namespace flanker {

class model_renderer {
public:
  model_renderer(game_data const &data, view_context view);
  void draw_preview(std::string const &name, model_transform const &transform, uint32_t tick);
  void draw(std::string const &name, model_transform transform, std::span<int16_t const> parameters = {}, size_t node_offset = 0, bool force = false, size_t depth = 0, uint32_t instance = 0);
  void reset();
  void random_state(uint32_t state) {
    random = random_sequence{state};
  }
  uint32_t random_state() const {
    return random.state();
  }
  void material_mapping(std::array<uint8_t, 32> const &mapping, std::optional<std::array<uint8_t, 32>> const &gains = {}) {
    colours.mapping = mapping;
    colours.shade_gains = gains;
  }
  view_context view;
  std::array<int16_t, 128> globals{};
  std::optional<uint32_t> animation_substep;
  std::vector<draw_command> commands;
  int32_t distance_key{0};
  int32_t light_distance{0};
  uint16_t flags{0};

private:
  void child(std::string const &name, model_transform const &transform, std::span<int16_t const> parameters, shape_node const &node, size_t surface_index, size_t depth, uint32_t instance);
  void shadow(std::string const &name, model_transform const &transform, std::span<int16_t const> parameters, shape_node const &node, size_t depth, uint32_t instance);
  uint16_t resolve(uint16_t material, std::span<int16_t const> parameters) const;
  void command(drawing_kind kind, std::vector<point2s> points, uint8_t colour, uint8_t mode = 0, uint32_t pattern_address = 0, bool closed = false);
  game_data const &data;
  materials colours;
  random_sequence random;
  uint8_t background{0};
};

} // namespace flanker
