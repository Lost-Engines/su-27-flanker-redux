#include "cockpit.h"
#include <algorithm>
#include <cstdlib>
#include <format>
#include <optional>
#include "render/instruments/gauges.h"
#include "render/instruments/hdd.h"
#include "render/instruments/overlays.h"

namespace flanker {
namespace {
using flanker::instruments::attitude;
using flanker::instruments::bar;
using flanker::instruments::bar_definition;
using flanker::instruments::command;
using flanker::instruments::command_kind;
using flanker::instruments::compass;
using flanker::instruments::dial;
using flanker::instruments::dial_definition;
using flanker::instruments::hdd;
using flanker::instruments::helmet_cue;
using flanker::instruments::hud;
using flanker::instruments::indicators;
using flanker::instruments::mini_hud;
using flanker::instruments::needle;
using flanker::instruments::point;
using flanker::instruments::rectangle;
using flanker::instruments::text_definition;
using flanker::instruments::text_field;
using flanker::instruments::turn_slip;
using flanker::instruments::view_direction;
point2s short_point(point const p) {
  return {narrow16(p[0]), narrow16(p[1])};
}

// SCE reserves these seven colours for instruments and backlit panel artwork.
// Both 1995 showcases use the same slots for hillside shading.
uint8_t cockpit_ink(uint8_t index, bool demo_palette) {
  constexpr std::array<uint8_t, 7> demo_inks{10, 10, 15, 14, 28, 22, 7};
  return demo_palette && index >= 213 && index <= 219 ? demo_inks[index - 213] : index;
}

indexed_image panel(bytes const &raw, game_data const &data, int32_t brightness, size_t protected_count, bool demo_palette) {
  auto const raw_markers{data.image.read(0x4632a0, 112)};
  binary_view const table{raw_markers};
  std::array<palette_marker, 7> markers;
  for(size_t i{0}; i < markers.size(); ++i) {
    markers[i] = {{table.read<uint8_t>(i * 16), table.read<uint8_t>(i * 16 + 4), table.read<uint8_t>(i * 16 + 8)}, cockpit_ink(table.read<uint8_t>(i * 16 + 12), demo_palette)};
  }
  return remap_image(raw, data.palette, std::span{markers}.first(protected_count), brightness);
}

// 0x42c920 binds the mirror's saved transform while drawing its world view.
// The player pose writer reuses that transform and updates the model parameters
// on every draw, including the control surfaces and attached stores.
class mirror_aircraft_cache {
public:
  mirror_aircraft_cache(address_space &state, uint32_t const widget) : state{state}, valid_flag{widget + 0x143} {
    state.put(0x4645cc, state.get(valid_flag));
    state.put<uint32_t>(0x4645c8, widget + 0x147);
  }
  mirror_aircraft_cache(mirror_aircraft_cache const &) = delete;
  mirror_aircraft_cache &operator=(mirror_aircraft_cache const &) = delete;
  ~mirror_aircraft_cache() {
    state.put(valid_flag, state.get(0x4645cc));
    state.put<uint32_t>(0x4645c8, 0);
  }
private:
  address_space &state;
  uint32_t const valid_flag;
};
} // anonymous namespace

cockpit_renderer::cockpit_renderer(game_data const &data, bool const demo_palette)
  : mirrors{{
      {0x481078, {data.cockpit_resources.at("mirror1.bin"), data.trigonometry}},
      {0x480f10, {data.cockpit_resources.at("mirror2.bin"), data.trigonometry}},
      {0x4811e0, {data.cockpit_resources.at("mirror3.bin"), data.trigonometry}},
    }},
    data{data},
    demo_palette{demo_palette},
    values{data.image},
    scenery{data},
    small_font{data.cockpit_resources.at("font8x8.fnt")},
    large_font{data.cockpit_resources.at("font8x16.fnt")} {
  auto const raw{data.image.read(0x462658, 514)};
  for(size_t i{0}; i < atans.size(); ++i) {
    atans[i] = binary_view{raw}.read<uint16_t>(i * 2);
  }
  for(int i{0}; i < 5; ++i) {
    auto const name{std::format("sw{:02}.img", i)};
    original_images.emplace(name, data.cockpit_resources.at(name));
  }
  original_images.emplace("htan.img", data.cockpit_resources.at("htan.img"));
  brightness(16384);
  values.blocks.emplace(0x30010000, bytes(32 * 18));
  values.blocks.emplace(0x30020000, bytes(40));
  values.blocks.emplace(0x48149e, bytes{176, 0});                              // HUD origin set by the original widget constructor.
  // Pixel aspect, not the 4:3 dimensions of the screen (native 640x480: 100/100).
  values.put<int16_t>(0x47e29a, 100);
  values.put<int16_t>(0x47e29c, 100);
  values.put<uint32_t>(0x47e354, 1);
  values.put<uint32_t>(0x47e350, 2);
  // Original TV view constructor and 0x43ca16 lighting setup.
  values.set_basis(0x483091, identity_basis());
  values.set_basis(0x483018, identity_basis());
  values.put<int16_t>(0x483004, 0x4000);
  values.put<int16_t>(0x4830db, 0x2333);
  values.put<int16_t>(0x4830dd, 0x2999);
  values.set_vector(0x4830e5, normalise14(vector3s{0, 16384, -16384}).first);
  values.put<int16_t>(0x463818, 128);
  values.put<int16_t>(0x46381c, 128);
}

void cockpit_renderer::brightness(int32_t value) {
  if(value == panel_brightness) {
    return;
  }
  for(auto const &[name, raw] : original_images) {
    images.insert_or_assign(name, panel(raw, data, value, name == "htan.img" ? 1 : 7, demo_palette));
  }
  panel_brightness = value;
}

void cockpit_renderer::image(framebuffer &target, indexed_image const &source, point const position) const {
  target.image(source, {position[0] - target.origin[0], position[1] - target.origin[1]});
}

void cockpit_renderer::commands(framebuffer &target, std::span<command const> const list, point const origin) {
  /// Commands carry inclusive clips. A cropped surface keeps the world
  /// renderer's established clipping and rasterisation unchanged.
  size_t begin{0};
  while(begin < list.size()) {
    auto const clip{list[begin].clip};
    size_t end{begin + 1};
    while(end < list.size() && list[end].clip == clip) {
      ++end;
    }
    int const x0{std::max(0, origin[0] + clip[0])};
    int const y0{std::max(0, origin[1] + clip[1])};
    int const x1{std::min(target.width - 1, origin[0] + clip[2])};
    int const y1{std::min(target.height - 1, origin[1] + clip[3])};
    if(x0 <= x1 && y0 <= y1) {
      // Unbounded gauges need no clipped copy of the entire cockpit layer.
      // Wide-FOV layers can be several times larger than the native cockpit.
      std::optional<framebuffer> cropped;
      auto const saved_origin{target.origin};
      if(x0 != 0 || y0 != 0 || x1 != target.width - 1 || y1 != target.height - 1) {
        cropped.emplace(x1 - x0 + 1, y1 - y0 + 1);
        cropped->inherit_backend(target);
        cropped->origin = short_point({origin[0] - x0, origin[1] - y0});
        for(int y{0}; y < cropped->height; ++y) {
          cropped->copy_span(static_cast<size_t>(y * cropped->width), target, static_cast<size_t>((y0 + y) * target.width + x0), static_cast<size_t>(cropped->width));
        }
      } else {
        target.origin = short_point(origin);
      }
      auto &scratch{cropped ? *cropped : target};
      for(auto const &c : list.subspan(begin, end - begin)) {
        auto const ink{cockpit_ink(c.colour, demo_palette)};
        switch(c.kind) {
        case command_kind::line:
          {
          auto a{c.points.at(0)};
          auto b{c.points.at(1)};
          scratch.line(short_point(a), short_point(b), ink);
          if(c.style > 1) {
            point const step{std::abs(b[1] - a[1]) < std::abs(b[0] - a[0]) ? point{0, 1} : point{1, 0}};
            scratch.line(short_point({a[0] + step[0], a[1] + step[1]}), short_point({b[0] + step[0], b[1] + step[1]}), ink);
            if(c.style > 2) {
              scratch.line(short_point({a[0] - step[0], a[1] - step[1]}), short_point({b[0] - step[0], b[1] - step[1]}), ink);
            }
          }
          break;
        }
        case command_kind::bitmap:
          if(c.asset.empty()) {
            scratch.bitmap(data.image.read(c.offset, 1024), short_point(c.points.at(0)), ink);
          } else {
            scratch.bitmap(std::span{data.cockpit_resources.at(c.asset)}.subspan(c.offset), short_point(c.points.at(0)), ink);
          }
          break;
        case command_kind::text:
          (c.font == 2 ? large_font : small_font).draw(scratch, c.points.at(0)[0] + scratch.origin[0], c.points.at(0)[1] + scratch.origin[1], c.text, ink);
          break;
        case command_kind::polygon:
          {
          draw_command polygon;
          polygon.colour = ink;
          polygon.background = cockpit_ink(c.background, demo_palette);
          polygon.mode = c.mode;
          for(auto const &p : c.points) {
            polygon.points.push_back(short_point(p));
          }
          scratch.polygon(polygon);
          break;
        }
        case command_kind::polyline:
          for(size_t i{1}; i < c.points.size(); ++i) {
            scratch.line(short_point(c.points[i - 1]), short_point(c.points[i]), ink);
          }
          if(c.closed && !c.points.empty()) {
            scratch.line(short_point(c.points.back()), short_point(c.points.front()), ink);
          }
          break;
        case command_kind::world:
          {
          binary_view const record{c.world_record};
          view_context view;
          view.detail_distance = detail_distance;
          view.flags = record.read<uint16_t>(0x14);
          view.detail_shift = record.read<int16_t>(0x18);
          view.ambient = record.read<int16_t>(0xed);
          view.diffuse = record.read<int16_t>(0xeb);
          basis3s basis;
          vector3i position;
          vector3s light;
          for(size_t i{0}; i < 3; ++i) {
            view.scales[i] = record.read<int16_t>(0x1a + i * 2);
            position[i] = record.read<int32_t>(0xb3 + i * 4);
            light[i] = record.read<int16_t>(0xf5 + i * 2);
            for(size_t j{0}; j < 3; ++j) {
              basis[i][j] = record.read<int16_t>(0xa1 + (i * 3 + j) * 2);
            }
          }
          view.centre = {record.read<int16_t>(0x20), record.read<int16_t>(0x22)};
          view.terrain_focus = c.world_target;
          view.viewport_size = {record.read<int16_t>(8), record.read<int16_t>(10)};
          view.frustum = {record.read<int16_t>(0xe5), record.read<int16_t>(0xe7), record.read<int16_t>(0xe9)};
          auto const camera{camera_transform(view, position, basis, light)};
          int const width{record.read<int16_t>(8)};
          int const height{record.read<int16_t>(10)};
          framebuffer scene{width, height};
          scene.inherit_backend(target);
          scene.origin = {narrow16(width / 2), narrow16(height / 2)};
          scene.clear(69);
          scenery.material_selector(c.selector);
          scenery.terrain_only = true;
          scenery.draw(view, camera, scene, false, {}, {}, live_scene, 0x481d50);
          for(int y{0}; y < height; ++y) {
            for(int x{0}; x < width; ++x) {
              int const tx{x + scratch.origin[0] - width / 2};
              int const ty{y + scratch.origin[1] - height / 2};
              if(tx >= 0 && tx < scratch.width && ty >= 0 && ty < scratch.height) {
                scratch.copy_span(static_cast<size_t>(ty * scratch.width + tx), scene, static_cast<size_t>(y * width + x), 1);
              }
            }
          }
          break;
        }
        case command_kind::image:
          image(scratch, images.at(c.asset), {c.points.at(0)[0] + scratch.origin[0], c.points.at(0)[1] + scratch.origin[1]});
          break;
        }
      }
      if(cropped) {
        for(int y{0}; y < scratch.height; ++y) {
          target.copy_span(static_cast<size_t>((y0 + y) * target.width + x0), scratch, static_cast<size_t>(y * scratch.width), static_cast<size_t>(scratch.width));
        }
      }
      target.origin = saved_origin;
    }
    begin = end;
  }
}

void cockpit_renderer::draw(framebuffer &target, flight::player_telemetry const &p, int32_t const tick, int const head_x, int const head_y, address_space *mission, world_scene *scene, view_context const &view, vector3s const light, framebuffer *display, double const scale) {
  live_scene = scene;
  detail_distance = view.detail_distance;
  values.put(0x462b70, tick);
  values.put(0x481de1, p.speed);
  values.put(0x481ddd, p.heading);
  values.put(0x481f02, p.bank);
  values.put(0x481f06, p.pitch);
  values.put(0x481f0a, p.altitude_above_ground);
  values.put(0x481f12, p.filtered_altitude);
  values.put(0x481f28, p.regime);
  values.put(0x482054, p.air_density);
  values.put<int16_t>(0x481e3f, p.indicated_speed);
  values.put<int16_t>(0x481e3b, p.angle_of_attack);
  values.put<int16_t>(0x481e41, p.mach);
  values.put<int16_t>(0x481e3d, p.sideslip);
  values.put<int16_t>(0x482046, p.g_load);
  values.put(0x463c80, p.fuel);
  values.put(0x481d34, p.system_flags);
  values.put<uint16_t>(0x481d10, p.actuator_lights);
  values.put(0x48208a, p.slip_angle);
  values.put<int16_t>(0x482048, p.lateral_load);
  values.put<int16_t>(0x463818, std::min(values.get<int16_t>(0x463818), p.g_load));
  values.put<int16_t>(0x46381c, std::max(values.get<int16_t>(0x46381c), p.g_load));
  for(uint32_t i{0}; i < 2; ++i) {
    values.put(0x463c84 + i * 4, p.rpm[i]);
    values.put(0x463c8c + i * 4, p.engine_temperature[i]);
  }
  for(uint32_t i{0}; i < 3; ++i) {
    values.put(0x481d75 + i * 4, p.position[i]);
    values.put<int16_t>(0x481de5 + i * 2, p.velocity[i]);
    values.put<int16_t>(0x48202c + i * 2, p.relative_up[i]);
    values.put<int16_t>(0x481e43 + i * 2, p.angular_rates[i]);
    values.put<int16_t>(0x48204a + i * 2, p.body_acceleration[i]);
    for(uint32_t j{0}; j < 3; ++j) {
      values.put<int16_t>(0x481d63 + (i * 3 + j) * 2, p.basis[i][j]);
      values.put<int16_t>(0x481d81 + (i * 3 + j) * 2, p.basis[i][j]);
      values.put<int16_t>(0x481f8a + (i * 3 + j) * 2, p.roll_basis[i][j]);
      values.put<int16_t>(0x481f6c + (i * 3 + j) * 2, p.flight_path_basis[i][j]);
    }
  }
  auto const &nav{p.navigation};
  values.put(0x481d28, nav.mode);
  values.put(0x481d30, nav.display_flags);
  values.put<uint16_t>(0x482090, nav.course);
  values.put<int8_t>(0x48209c, nav.landing_phase);
  values.put<int16_t>(0x48209d, nav.steering_yaw);
  values.put<int16_t>(0x48209f, nav.steering_pitch);
  values.put<int16_t>(0x4820a1, nav.requested_speed);
  values.put<int16_t>(0x4820a3, nav.requested_height);
  values.put<uint16_t>(0x4820a5, nav.bearing);
  values.put(0x4820a7, nav.desired_altitude);
  values.put(0x4820af, nav.range);
  values.put<int16_t>(0x4820b3, nav.heading_error);
  values.put<int16_t>(0x4820b7, nav.localiser);
  values.put<int16_t>(0x4820b9, nav.glideslope);
  values.put<int16_t>(0x481b62, nav.target_bank);
  values.put(0x481b78, nav.hold_altitude);
  values.put<int16_t>(0x481e4f, nav.waypoint_index);
  values.put<int16_t>(0x481e51, static_cast<int64_t>(nav.route.size()));
  values.put<uint32_t>(0x481e53, 0x30010000);
  for(size_t i{0}; i < nav.route.size(); ++i) {
    uint32_t const at{0x30010000 + static_cast<uint32_t>(i) * 18};
    auto const &w{nav.route[i]};
    values.set_vector(at, w.position);
    values.put<int16_t>(at + 12, w.speed);
    values.put<uint16_t>(at + 14, w.command);
    values.put<uint16_t>(at + 16, w.argument);
  }
  values.put<uint32_t>(0x482094, 0x30020000);
  values.set_vector(0x30020000, nav.airport_centre);
  values.set_vector(0x3002001c, nav.approach_point);
  std::array<bytes, 2> shared_before;
  if(mission) {
    for(auto it{values.blocks.lower_bound(0x20000000)}; it != values.blocks.end() && it->first < 0x30000000;) {
      it = values.blocks.erase(it);
    }
    for(auto it{mission->blocks.lower_bound(0x20000000)}; it != mission->blocks.end() && it->first < 0x2fe00000; ++it) {
      values.blocks.emplace(it->first, it->second);
    }
    values.copy_from(*mission, 0x462000, 0x4000);
    values.copy_from(*mission, 0x481b60, 0x7d0);
    values.put(0x483108, mission->get(0x483108));
    shared_before = {values.read_bytes(0x462000, 0x4000), values.read_bytes(0x481b60, 0x7d0)};
    // Country contact tables are global pointers, not part of the cockpit buffer.
    values.blocks.insert_or_assign(0x468fd0, mission->read_bytes(0x468fd0, 32));
  }
  for(uint32_t i{0}; i < scenery.parameters.size(); ++i) {
    scenery.parameters[i] = values.get<int16_t>(0x462c88 + i * 2);
  }
  point const offset{target.width / 2 - 320, target.height / 2 - 240};
  point const origin{-head_x + offset[0], head_y + offset[1]};
  for(int i{0}; i < 5; ++i) {
    image(target, images.at(std::format("sw{:02}.img", i)), origin);
  }
  // The lamps recolour matching pixels in the indexed panel artwork.
  if(!(values.get<uint8_t>(0x4631b4) & 7)) {
    std::array<std::array<uint32_t, 3>, 8> const lamps{{{0x481d38, 0x7fff, 0x462e00}, {0x481c52, 0x7ff, 0x462f38}, {0x481c50, 0x7ff, 0x462fa8}, {0x481d10, 15, 0x462dc0}, {0x481d10, 3, 0x462de8}, {0x481cc8, 0xffff, 0x462e98}, {0x463820, 15, 0x463018}, {0x463820, 1, 0x463040}}};
    for(auto const &lamp : lamps) {
      commands(target, indicators(lamp[0], static_cast<uint16_t>(lamp[1]), lamp[2], values), origin);
    }
  }
  auto const widget{[&](std::vector<command> list, point const position, rectangle const bounds, bool const clipped = false){
    point const at{origin[0] + position[0], origin[1] + position[1]};
    if(at[0] + bounds[2] < 0 || at[1] + bounds[3] < 0 || at[0] + bounds[0] >= target.width || at[1] + bounds[1] >= target.height) {
      return;
    }
    // Most widget rectangles are visibility bounds, not drawing clips. The
    // turn needle, for example, deliberately extends below its own bounds.
    if(clipped) {
      for(auto &c : list) {
        for(size_t i{0}; i < 2; ++i) {
          c.clip[i] = std::max(c.clip[i], bounds[i]);
          c.clip[i + 2] = std::min(c.clip[i + 2], bounds[i + 2]);
        }
      }
    }
    commands(target, list, at);
  }};
  auto const calibrated{[&](point position, rectangle clip, dial_definition definition){widget(dial(definition, values, data.trigonometry), position, clip);}};
  auto const flush_panel{[&]{
    if(display && display != &target) {
      display->composite(target, scale);
      target.clear(0);
    }
  }};
  auto const sight{[&](std::vector<command> list, point at){
    if(!display) {
      commands(target, list, at);
      return;
    }
    for(auto &c : list) c.colour = cockpit_ink(c.colour, demo_palette);
    hud_commands(*display, scale, {at[0] - target.width / 2, at[1] - target.height / 2}, list);
  }};
  flush_panel();
  sight(hud(data.cockpit_resources.at("hsu27hud.dat"), data.cockpit_resources.at("hrdist.dat"), values, data.trigonometry, atans, {1, 2}), {319 + origin[0], 176 + origin[1]});
  values.put<int16_t>(0x47e2a2, -head_x);
  values.put<int16_t>(0x47e2a4, head_y);
  sight(mini_hud(values, data.trigonometry), offset);
  scenery.terrain_only = false;
  scenery.material_selector(0x47bac8);
  if(values.get<uint8_t>(0x4645d0) & 2) {
    scenery.clouds.create(p.cloud_type, p.cloud_base, p.weather_seed);
    model_transform aircraft;
    aircraft.basis = mission ? mission->basis(0x481d81) : p.basis;
    aircraft.position = mission ? mission->vector<int32_t>(0x481d93) : p.position;
    auto &output{display ? *display : target};
    std::array<double, 2> const panel_origin{output.width * .5 + (origin[0] - target.width * .5) * scale,
                                            output.height * .5 + (origin[1] - target.height * .5) * scale};
    for(auto const &[widget, mirror] : mirrors) {
      auto const viewport{mirror.layout(panel_origin, scale, {0, 0, output.width, output.height})};
      if(viewport.glass.empty()) continue;
      auto reflected{view};
      auto const camera{mirror.camera(aircraft, reflected, light, viewport.projection_size)};
      framebuffer source{viewport.surface_size[0], viewport.surface_size[1]};
      source.inherit_backend(output);
      source.origin = viewport.origin;
      if(scale != 1.) source.full_viewport = viewport.projection_size;
      source.clear(8);
      std::optional<mirror_aircraft_cache> cache;
      if(mission && scene && mirror.show_aircraft) {
        cache.emplace(*mission, widget);
      }
      scenery.draw(reflected, camera, source, true, {}, {}, scene, mirror.show_aircraft ? 0 : 0x481d50);
      viewport.blit(output, source);
    }
  }
  widget(view_direction(values), {575, 68}, {-18, -6, 18, 6}, true);
  if(!(values.get<uint8_t>(0x4631b4) & 7)) {
    rectangle constexpr round{-33, -33, 33, 33};
    calibrated({165, 427}, round, {{{0, 0}, 33, 5, 2, 0}, 0x481e3f, 0x463140, 14});
    calibrated({71, 427}, round, {{{0, 0}, 33, 17, 2, 0}, 0x481e3b, 0x463058, 10});
    calibrated({71, 427}, round, {{{0, 0}, 36, 29, 2, 1}, 0x463818, 0x463080, 13});
    calibrated({71, 427}, round, {{{0, 0}, 36, 29, 2, 1}, 0x46381c, 0x463080, 13});
    calibrated({71, 427}, round, {{{0, 0}, 33, 17, 2, 0}, 0x482046, 0x463080, 13});
    calibrated({428, 438}, round, {{{0, 0}, 33, 5, 2, 0}, 0x463c84, 0x4630f8, 2});
    calibrated({428, 438}, round, {{{0, 0}, 33, 5, 2, 0}, 0x463c88, 0x4630f8, 2});
    calibrated({71, 528}, round, {{{0, 0}, 33, 16, 2, 0}, 0x481f0a, 0x463110, 12});
    for(uint32_t i{0}; i < 2; ++i) {
      point const position{376 + static_cast<int32_t>(i) * 68, 530};
      rectangle constexpr clip{-25, -25, 25, 18};
      calibrated(position, clip, {{{0, 0}, 25, 3, 1, 0}, 0x463c8c + i * 4, 0x4630d0, 2});
      calibrated(position, clip, {{{0, 17}, 8, 0, 1, 0}, 0x463c8c + i * 4, 0, 0, 100});
    }
    widget(needle({{0, 0}, 33, 5, 1, 0}, narrow16(divide(shift_left(p.filtered_altitude % 1000, 14), 1000) - 4096), values, data.trigonometry), {165, 527}, {-33, -34, 33, 34});
    widget(needle({{0, 0}, 18, 5, 2, 0}, narrow16(divide(shift_left(p.filtered_altitude, 14), 30000) - 4096), values, data.trigonometry), {165, 527}, {-33, -34, 33, 34});
    widget(compass(data.cockpit_resources.at("hkurs.dat"), values, data.trigonometry, atans), {273, 541}, {-50, -52, 42, 42});
    widget(attitude(values, data.trigonometry), {262, 420}, {-39, -39, 30, 58});
    widget(turn_slip(values, data.trigonometry), {349, 418}, {-24, -17, 24, 17});
    for(auto const &field : std::array<text_definition, 3>{{{{151, 434}, 0x41bd50, 3}, {{557, 497}, 0x41bcf0, 2}, {{508, 516}, 0x41be90, 5}}}) {
      commands(target, text_field(values, field).first, origin);
    }
    for(auto const &definition : std::array<bar_definition, 3>{{
    {{518, 613}, {2, 0}, 0x463c80, -82, 0, 5800, 2, 10, 4},
    {{525, 597}, {2, 0}, 0x463c80, -66, 5000, 4600, 2, 10, 4},
    {{-1, 535}, {7, 35}, 0x463824, 35, 0, 546, 0, 0, 4}}}) {
      commands(target, bar(values, definition), origin);
    }
    point const screen{547 + origin[0], 403 + origin[1]};
    if(screen[0] + 66 >= 0 && screen[1] + 64 >= 0 && screen[0] - 66 < target.width && screen[1] - 64 < target.height) {
      uint32_t constexpr v{0x482ff0};
      values.put<int16_t>(v + 8, 132);
      values.put<int16_t>(v + 10, 128);
      values.put<int16_t>(v + 12, screen[0] - 66);
      values.put<int16_t>(v + 14, screen[1] - 64);
      values.put<int16_t>(v + 16, screen[0] + 65);
      values.put<int16_t>(v + 18, screen[1] + 63);
      commands(target, hdd(data.cockpit_resources.at("tv.dat"), values, data.trigonometry, atans, 1), screen);
      if(mission) {
        mission->put(0x483108, values.get(0x483108));
      }
    }
  }
  auto helmet{helmet_cue(values, display != nullptr)};
  if(!helmet.empty()) {
    flush_panel();
    sight(std::move(helmet), origin);
  }
  if(mission) {
    // Preserve feedback from native instrument routines without overwriting actor
    // changes made while the TV view was rendered.
    for(size_t k{0}; k < shared_before.size(); ++k) {
      uint32_t const base{k == 0 ? 0x462000U : 0x481b60U};
      auto const &before{shared_before[k]};
      auto const after{values.read_bytes(base, before.size())};
      for(uint32_t j{0}; j < before.size(); ++j) {
        if(before[j] != after[j]) {
          mission->put<uint8_t>(base + j, after[j]);
        }
      }
    }
  }
}

} // namespace flanker
