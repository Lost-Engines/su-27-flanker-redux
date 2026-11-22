#include "render/detail/tactical_map.h"
#include "tactical_map.h"
#include <algorithm>
#include <format>
#include "render/actor_animation.h"

namespace flanker {
namespace {
std::string text(address_space const &e, uint32_t const p) {
  std::string result;
  for(uint32_t j{0}; j < 80; ++j) {
    auto const ch{e.get<uint8_t>(p + j)};
    if(!ch) {
      break;
    }
    result.push_back(static_cast<char>(ch));
  }
  return result;
}
}

tactical_map_renderer::tactical_map_renderer(game_data const &data)
  : data{data},
    terrain{data},
    clock{data},
    font{data.cockpit_resources.at("font8x8.fnt")} {
  for(uint32_t j{0}; j < atans.size(); ++j) {
    atans[j] = binary_view{data.image.read(0x462658 + j * 2, 2)}.read<uint16_t>(0);
  }
  auto const raw{data.image.read(0x462c88, 256)};
  for(size_t j{0}; j < terrain.parameters.size(); ++j) {
    terrain.parameters[j] = binary_view{raw}.read<int16_t>(j * 2);
  }
}
void tactical_map_renderer::label(framebuffer &target, address_space const &e, uint32_t const a) {
  auto constexpr c{detail::tactical_map_state::controller};
  auto const flags{e.get<uint32_t>(a + 0x87)};
  bool const aircraft{(flags & 0x10000) != 0};
  bool const missile{actor_class(e, a) == 0x3007};
  auto const model{e.get<uint16_t>(a + 0x7f)};
  std::string name{data.registry.contains(model) ? data.registry.at(model) : "Object"};
  if(aircraft) {
    auto const custom{e.get<uint32_t>(a + 0x17d)};
    name = text(e, custom ? custom : e.get<uint32_t>(a + 0xfb) + 8);
  }
  std::vector<std::string> lines{" " + name, " " + std::string{a == 0x481d50 ? "Player" : e.get<uint8_t>(a + 18) == e.get<int16_t>(0x4643fc) ? "Friend" : "Enemy"}};
  int const heading{e.get(a + 0x91) ? angle_atan2(-e.get<int16_t>(a + 0x99), e.get<int16_t>(a + 0x95), atans) : angle_atan2(-e.get<int16_t>(a + 0x17), e.get<int16_t>(a + 0x13), atans)};
  lines.push_back(std::format(" Hdg: {}", ((-heading) & 16383) * 45 / 2048));
  if(aircraft || missile) {
    lines.push_back(std::format(" Spd: {}", (static_cast<uint32_t>(e.get(a + 0x91) * 9) & 65535U) / 50 * 10));
    lines.push_back(std::format(" Alt: {}", e.get(a + 0x29) / 320 * 10));
    lines.push_back(std::format(" Clm: {}", e.get<int16_t>(a + 0x97) >> 1));
  }
  int width{0};
  for(auto const &line : lines) {
    width = std::max(width, static_cast<int>(line.size()) * 8);
  }
  int const x{e.get(c + 0x4b034)};
  int const y{e.get(c + 0x4b038)};
  int const tx{x <= 600 - width ? x + 20 : x - 28 - width};
  int const ty{y > 80 ? y - 50 : y + 10};
  uint8_t const colour{e.get<uint8_t>(c + 0x26 + e.get<uint8_t>(a + 18))};
  target.line({narrow16(x - 320), narrow16(y - 240)}, {narrow16((x <= 600 - width ? tx : x - 20) - 320), narrow16(ty - 240)}, colour);
  target.line({narrow16(tx - 320), narrow16(ty - 240)}, {narrow16(tx + width + 8 - 320), narrow16(ty - 240)}, colour);
  for(size_t j{0}; j < lines.size(); ++j) {
    font.draw(target, tx, ty + (j == 0 ? -10 : static_cast<int>(j) * 10 - 8), lines[j], colour);
  }
}

void tactical_map_renderer::draw(framebuffer &target, simulation::mission_runtime &mission) {
  auto &e{mission.presentation_state()};
  detail::tactical_map_state state{e};
  auto constexpr c{state.controller};
  auto constexpr f{state.flags_address};
  uint8_t flags{static_cast<uint8_t>((e.get<uint8_t>(f) | 1) & ~16U)};
  flags = static_cast<uint8_t>((flags & ~32U) | ((e.get<uint8_t>(0x48236e) & 8) ? 32U : 0U));
  e.put<uint8_t>(f, flags);
  view_context view;
  view.flags = 0xb21b;
  view.scales = {12288, 16384, 12288};
  view.centre = {321, 241};
  vector3i const eye{e.vector<int32_t>(c + 0x16)};
  basis3s const basis{{{0, 0, 16384}, {-16384, 0, 0}, {0, -16384, 0}}};
  auto const camera{camera_transform(view, eye, basis, {0, 12000, -10000})};
  e.set_basis(0x51aef8, camera.basis);
  e.set_vector(0x51af0a, camera.position);
  e.set_vector(0x51aeea, view.scales);
  e.put<int16_t>(0x51aef0, 321);
  e.put<int16_t>(0x51aef2, 241);
  // Native F10 keeps a cached terrain image above 200,000 world units. At lower
  // heights the visible scenery is drawn again, including mission mutations.
  if(!cached || eye != previous || eye[1] <= 200000 || (flags & 2)) {
    background.clear(8);
    auto scene{mission.scene()};
    terrain.draw(view, camera, background, true, {}, {}, &scene);
    previous = eye;
    cached = true;
  }
  target.copy_span(0, background, 0, background.pixels.size());
  e.put<uint8_t>(f, flags & ~2U);
  for(auto a : state.visible([&](int16_t id){return e.find(id);})) {
    if(auto const marker = state.marker(a, actor_class(e, a))) {
      target.bitmap(data.image.read(static_cast<uint32_t>((*marker)[0]), 1024), {narrow16((*marker)[1] - 320), narrow16((*marker)[2] - 240)}, static_cast<uint8_t>((*marker)[3]));
    }
  }
  e.put<uint8_t>(f, e.get<uint8_t>(f) & ~8U);
  if((e.get<uint8_t>(f) & 16) != 0) {
    if(auto const actor = e.find(e.get<int16_t>(c + 0x4b03c))) {
      label(target, e, actor);
    }
  }
  clock.draw(target, static_cast<uint32_t>(mission.telemetry().mission_time), false);
}
} // namespace flanker
