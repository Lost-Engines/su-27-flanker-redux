#pragma once
#include "render/world.h"

namespace flanker {

class mirror_geometry {
public:
  mirror_geometry(std::span<uint8_t const> resource, sine_table const &sines, std::array<int, 2> aspect = {100, 100});
  model_transform camera(model_transform const &aircraft, view_context &view, vector3s light) const;
  void blit(framebuffer &target, framebuffer const &source, std::array<int, 2> origin) const;
  void blit(framebuffer &target, framebuffer const &source, std::array<int, 2> origin, std::array<int, 4> clip) const;
  bool visible(framebuffer const &target, std::array<int, 2> origin) const;
  int width{0};
  int height{0};
  int stride{0};
  bool show_aircraft{false};
private:
  std::array<int, 2> position{};
  model_transform local;
  vector3s scales{};
  vector3s frustum{};
  std::vector<std::array<int16_t, 3>> spans;
};
} // namespace flanker
