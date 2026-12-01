#include "flight_view.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <set>
#include "math/attitude.h"
#include "render/actor_animation.h"
#include "render/detail/cockpit_views.h"
#include "render/detail/map_palette.h"
#include "render/detail/tactical_map.h"
#include "render/instruments/overlays.h"
#include "simulation/detail/presentation.h"

namespace flanker {

flight_view::flight_view(game_data const &data, palette_source const source)
  : data{data},
    world{data},
    map{data},
    clock{data},
    animation{data},
    cameras{data},
    catalogue{data.editor_image},
    status_font{data.cockpit_resources.at(data.selected_demo() == demo_edition::none ? "fint8x16.fnt" : "font8x16.fnt")},
    time_of_day{data, source},
    cockpit{data, time_of_day.uses_demo_inks()},
    lighting{data},
    colours{data.palette} {
  world.sun_enabled = true;
  cameras.inspect_crash = true;
  auto &c{cameras};
  c.blocks.emplace(0x462000, data.image.read(0x462000, 0x4000));
  for(auto const &[address, size] : std::array<std::pair<uint32_t, size_t>, 8>{{
    {0x47e200, 0x800}, {0x47e900, 0x2600}, {subject_address, 0x340}, {0x482300, 0x200}, {0x484d80, 0x100},
    {0x4cfe40, 0x40}, {0x51ae00, 0x220}, {0x30040000, 24}}}) {
    c.blocks.emplace(address, bytes(size));
  }
  for(uint32_t i{0}; i < data.metadata.size(); ++i) {
    c.put<int16_t>(0x47e9ac + i * 18, data.metadata[i].radius);
  }
  c.put<uint32_t>(0x51ae7c, subject_address);
  c.put<uint32_t>(0x482450, subject_address);
  c.put(subject_address + 4, 1);
  for(auto const &row : std::array<std::array<uint32_t, 4>, 6>{{
    {0x484dc0, 0x45eb30, 0x1010, 0x100}, {0x51ae80, 0x45eb30, 0x810, 0x200}, {0x484df0, 0x45eb30, 0x1110, 0},
    {0x484da8, 0x45eb30, 0xa10, 0}, {0x51ae68, 0x45eb60, 0x1010, 0x100}, {0x484e08, 0x45eb60, 0x1110, 0}}}) {
    auto const address{row[0]};
    bool const chase{row[1] == 0x45eb60};
    c.put<uint32_t>(address, row[1]);
    c.put<uint16_t>(address + 4, row[2]);
    c.put<uint16_t>(address + 6, data.uses_dos_demo_assets() && row[3] == 0x100 ? 0 : row[3]);
    c.put<int16_t>(address + 12, 64);
    c.put<int16_t>(address + 14, chase ? 0 : -1365);
    c.put<int16_t>(address + 16, chase ? 0 : 455);
  }
  c.put<uint32_t>(0x484dd8, 0x45e5e0);
  c.put<int16_t>(0x484dd8 + 20, -1);
  c.actor_class = [](uint32_t){return 0x3006U;};
  c.lookup = [](int16_t){return subject_address;};
  auto const parameters{data.image.read(0x462c88, 256)};
  for(size_t i{0}; i < world.parameters.size(); ++i) {
    world.parameters[i] = binary_view{parameters}.read<int16_t>(i * 2);
  }
}

std::array<rgb, 256> const &flight_view::palette() const {
  return colours;
}

void flight_view::click(simulation::mission_runtime &mission, int const x, int const y) {
  if(camera_mode == flight_camera::tactical_map) {
    detail::tactical_map_state{mission.presentation_state()}.click(x, y);
  }
}

void flight_view::look(int const x_steps, int const y_steps) {
  head_x = std::clamp(head_x + x_steps * 320, -1280, 1280);
  head_y = std::clamp(head_y + y_steps * 160, -240, 780);
  head_y = head_y < 0 ? (head_y < -159 ? -240 : 0) : head_y / 160 * 160;
  if(std::abs(head_x) > 959 && head_y < -219) {
    head_y = -220;
  }
}

void flight_view::centre(bool const down) {
  head_x = 0;
  head_y = down ? -240 : 0;
}

void flight_view::select(flight_camera const camera) {
  if(camera_mode == camera) {
    cycle_subject = true;
  } else {
    if(data.selected_demo() != demo_edition::none) {
      // DOS 0x2a2a7 and October 0x405360 release temporary tracking
      // references. The controller keeps its own subject for the next visit.
      cameras.reference(0x51afd8, 0);
      cameras.reference(0x51afdc, 0);
    } else if(outside_camera()) {
      cameras.outside_key(controller(), 1);
    } else if(chase_camera()) {
      cameras.chase_key(controller(), 1);
    }
    camera_mode = camera;
    camera_changed = true;
    cycle_subject = false;
  }
}

flight_camera flight_view::selected() const {
  return camera_mode;
}

uint32_t flight_view::controller() const {
  switch(camera_mode) {
  case flight_camera::outside:
    return 0x484dc0;
  case flight_camera::tower:
    return 0x484dd8;
  case flight_camera::ground:
    return 0x51ae80;
  case flight_camera::stores:
    return 0x484df0;
  case flight_camera::stores_chase:
    return 0x484e08;
  case flight_camera::ships:
    return 0x484da8;
  case flight_camera::chase:
    return 0x51ae68;
  default:
    return 0;
  }
}

bool flight_view::outside_camera() const {
  return camera_mode == flight_camera::outside || camera_mode == flight_camera::ground || camera_mode == flight_camera::stores || camera_mode == flight_camera::ships;
}
bool flight_view::chase_camera() const {
  return camera_mode == flight_camera::chase || camera_mode == flight_camera::stores_chase;
}

void flight_view::event(simulation::runtime_event const &event) {
  if(event.type == simulation::runtime_event::kind::feedback) {
    select(flight_camera::outside);
    crash_camera = true;
    return;
  }
  if(event.type != simulation::runtime_event::kind::camera_input) {
    return;
  }
  auto const &v{event.values};
  selection_modifiers = static_cast<uint32_t>(v[3]);
  if(v[0] == 3) {
    if(camera_mode == flight_camera::cockpit) {
      centre(v[2] == 0x52);
    }
    return;
  }
  if(v[0] == 2) {
    key(v[2], selection_modifiers);
    return;
  }
  switch(v[1]) {
  case 0x51ae94:
    select(flight_camera::cockpit);
    break;
  case 0x484dc0:
    select(flight_camera::outside);
    break;
  case 0x484dd8:
    select(flight_camera::tower);
    break;
  case 0x51ae80:
    select(flight_camera::ground);
    break;
  case 0x484df0:
    select(flight_camera::stores);
    break;
  case 0x51ae68:
    select(flight_camera::chase);
    break;
  case 0x484e08:
    select(flight_camera::stores_chase);
    break;
  case 0x484da8:
    select(flight_camera::ships);
    break;
  case 0x484e20:
    select(flight_camera::tactical_map);
    break;
  case 0x4cfe60:
    select(flight_camera::launch_clock);
    break;
  default:
    break;
  }
}

void flight_view::key(int const code, uint32_t const modifiers) {
  if(camera_mode != flight_camera::cockpit) {
    camera_keys.emplace_back(code, modifiers);
    return;
  }
  switch(code) {
  case 0x47:
    look(-1, 1);
    break;
  case 0x48:
    look(0, 1);
    break;
  case 0x49:
    look(1, 1);
    break;
  case 0x4b:
    look(-1, 0);
    break;
  case 0x4c:
    centre();
    break;
  case 0x4d:
    look(1, 0);
    break;
  case 0x4f:
    look(-1, -1);
    break;
  case 0x50:
    look(0, -1);
    break;
  case 0x51:
    look(1, -1);
    break;
  case 0x52:
  case 0x53:
    centre(true);
    break;
  default:
    break;
  }
}

void flight_view::camera_world(simulation::detail::world_state const &e) {
  auto &c{cameras};
  // Retain retired camera subjects until the original camera releases them.
  std::set<uint32_t> held;
  for(auto p : {0x484dc8U, 0x51ae88U, 0x484df8U, 0x484db0U, 0x484e10U, 0x51ae70U, 0x51afd8U, 0x51afdcU, 0x482344U}) {
    held.insert(c.get<uint32_t>(p));
  }
  for(auto it{c.blocks.lower_bound(0x20000000)}; it != c.blocks.end() && it->first < 0x30000000;) {
    if(held.contains(it->first)) {
      c.put<uint32_t>(it->first + 0x87, c.get<uint32_t>(it->first + 0x87) & ~0x8000U);
      ++it;
    } else {
      it = c.blocks.erase(it);
    }
  }
  for(auto it{e.blocks.lower_bound(0x20000000)}; it != e.blocks.end() && it->first < 0x2fe00000; ++it) {
    c.blocks.insert_or_assign(it->first, it->second);
  }
  c.copy_from(e, subject_address, 0x340);
  c.copy_from(e, 0x47e9a8, 0x2400);
  c.copy_from(e, 0x482450, 4);
  c.copy_from(e, 0x4cfe4b, 19);
  c.actor_class = [&c](uint32_t a){return flanker::actor_class(c, a);};
  c.lookup = [&e](int16_t id){return id ? e.find(id) : e.get<uint32_t>(0x51ae7c);};
  auto const followed{e.get<uint32_t>(0x51ae7c)};
  if(followed != followed_actor) {
    // The opening Outside view keeps its subject as scheduled aircraft join.
    if(camera_mode == flight_camera::outside && followed_actor == subject_address &&
       !e.get<uint32_t>(0x462428) && followed) {
      c.reference(0x484dc8, followed);
    }
    followed_actor = followed;
    c.put<uint32_t>(0x51ae7c, followed);
    if(camera_mode == flight_camera::cockpit && followed != subject_address) {
      select(flight_camera::outside);
    } else {
      camera_changed = true;
    }
  }
  if(camera_mode == flight_camera::cockpit && (e.get<uint32_t>(subject_address + 0x87) & 0x8000) == 0) {
    select(flight_camera::outside);
  }
}

void flight_view::update_camera(flight::player_telemetry const &p, int32_t const tick, unsigned const sub_tick, simulation::detail::world_state *world) {
  auto &c{cameras};
  if(world) {
    camera_world(*world);
  }
  if(!world) {
    c.set_basis(subject_address + 0x13, p.basis);
    c.set_basis(subject_address + 0x31, p.basis);
    c.set_vector(subject_address + 0x25, p.position);
    c.set_vector(subject_address + 0x43, p.position);
    c.set_vector(subject_address + 0x95, p.velocity);
    c.put(subject_address + 0x7f, p.model);
    c.put<uint32_t>(subject_address + 0x87, p.visuals.actor_flags | 0x8000);
    c.put<uint8_t>(subject_address + 18, p.visuals.side);
  }
  c.put<uint8_t>(0x4643fc, world ? world->get<uint8_t>(0x4643fc) : p.visuals.side);
  c.put(0x462b70, tick);
  bool const compatibility{world && world->get<uint8_t>(0x462b9c)};
  c.put(0x462b90, compatibility || sub_tick ? tick - 1 : tick);
  c.put(0x462b94, compatibility ? 0 : sub_tick);
  if(world) {
    c.put(0x462b98, world->get(0x462b98));
    c.put<int16_t>(0x462ba8, world->get<int16_t>(0x462ba8));
  }
  auto const address{controller()};
  c.put<uint32_t>(0x462da0, selection_modifiers);
  auto const command{[&](int code){
    if(chase_camera()) {
      c.chase_key(address, code);
    } else if(outside_camera()) {
      c.outside_key(address, code);
    } else if(camera_mode == flight_camera::tower) {
      c.tower_key(address, code);
    }
  }};
  if(camera_mode == flight_camera::tower) {
    bool const first_location{c.get<int16_t>(address + 20) < 0};
    if(cycle_subject || (camera_changed && first_location)) {
      if(first_location) {
        c.put<int16_t>(address + 20, 0);
      }
      c.tower_location(address);
    }
  } else if(address) {
    if(crash_camera) {
      // 0x44be17 sends command 3 while the player is still live, before the
      // actor sweep retires it. Retain that subject instead of cycling away.
      auto const followed{c.get<uint32_t>(0x51ae7c)};
      auto const flags{c.get<uint32_t>(followed + 0x87)};
      c.put<uint32_t>(followed + 0x87, flags | 0x8000);
      command(3);
      c.put<uint32_t>(followed + 0x87, flags);
      crash_camera = false;
    } else if(camera_changed || opening_follow.controller == address) {
      auto const subject{world && opening_follow.controller == address ? world->find(opening_follow.subject_id) : 0U};
      c.initialise(address, command, subject && (world->get<uint32_t>(subject + 0x87) & 0x8010) == 0x8010 ? subject : 0U);
    } else if(cycle_subject) {
      c.next(address, command);
    }
  }
  for(auto const &[code, modifiers] : camera_keys) {
    c.put<uint32_t>(0x462da0, modifiers);
    command(code);
  }
  camera_keys.clear();
  if(world) {
    // The simulation holds a release for the camera watching its parent.
    // Consume it once, after this frame's view selections have been applied.
    auto const watching{(outside_camera() || chase_camera()) && (c.get<uint16_t>(address + 4) & 0x100)
      ? c.get<uint32_t>(0x51afdc) : 0};
    auto const previous{world->get<uint32_t>(0x51afdc)};
    if(auto const released = world->get<uint32_t>(0x51afd8)) {
      if(watching && watching == previous) c.reference(0x51afd8, released);
      world->reference(0x51afd8, 0);
    }
    if(watching != previous) world->reference(0x51afdc, watching);
  }
  c.put(0x462da0, 0);
  opening_follow = {};
  camera_changed = false;
  cycle_subject = false;
  if(outside_camera()) {
    c.outside_frame(address);
  } else if(chase_camera()) {
    c.chase_frame(address);
  } else if(camera_mode == flight_camera::tower) {
    c.tower_frame(address);
  }
}

void flight_view::draw(framebuffer &target, flight::player_telemetry const &p, int32_t const tick, unsigned const sub_tick) {
  draw_scene(target, p, tick, sub_tick, nullptr);
}

void flight_view::draw(framebuffer &target, simulation::mission_runtime &mission) {
  mission.prepare_frame();
  auto const requested{mission.world().get<uint32_t>(0x465970)};
  if(requested == 0x484dc0 && camera_mode == flight_camera::cockpit) {
    select(flight_camera::outside);
  }
  if(camera_mode == flight_camera::tactical_map) {
    overlay.resize(640, 480);
    overlay.inherit_backend(target);
    overlay.coverage.clear();
    map.draw(overlay, mission);
    target.clear(0);
    target.fit(overlay);
    colours = detail::map_palette(data);
    light_initialised = false;
    return;
  }
  if(camera_mode == flight_camera::launch_clock || (!mission.player_present() && !mission.world().get<uint32_t>(0x51ae7c))) {
    target.clear(0);
    colours = detail::map_palette(data);
    overlay.resize(640, 480);
    overlay.coverage.clear();
    overlay.clear(0);
    clock.draw(overlay, static_cast<uint32_t>(mission.telemetry().mission_time), true);
    target.fit(overlay);
    light_initialised = false;
    return;
  }
  if(camera_mode == flight_camera::cockpit) {
    mission.prepare_cockpit();
    head_x = mission.world().get<int16_t>(0x4631a0);
    head_y = mission.world().get<int16_t>(0x4631a4);
  }
  draw_scene(target, mission.telemetry(), mission.world().get(0x462b70), mission.substep(), &mission);
}

view_context flight_view::projection(point2s const size) const {
  view_context view;
  // 0x425402: 60-degree flight view, with square pixels in the 640x480 mode.
  // Sky bands and terrain must use this same frustum and derived scale.
  perspective(view, size, horizontal_fov);
  view.detail_distance = detail_distance;
  view.flags = static_cast<uint16_t>(0x3200 | lighting.view_flags);
  view.ambient = lighting.ambient;
  view.diffuse = lighting.diffuse;
  return view;
}

void flight_view::status_strip(framebuffer &target, int32_t const tick, simulation::detail::world_state const *state) const {
  // FSIM 0x44b744: one 8x16 line below the external view, in palette 7/0.
  bool const demo{state && state->dos_demo()};
  auto const mode{camera_mode};
  if(mode == flight_camera::cockpit || mode == flight_camera::tactical_map || mode == flight_camera::launch_clock) {
    return;
  }
  std::string_view label;
  switch(mode) {
  case flight_camera::outside:
    label = "Outside";
    break;
  case flight_camera::tower:
    label = "Tower";
    break;
  case flight_camera::ground:
    label = "Ground";
    break;
  case flight_camera::stores:
    label = "Outside+";
    break;
  case flight_camera::chase:
    label = "Chase";
    break;
  case flight_camera::stores_chase:
    label = "Chase+";
    break;
  case flight_camera::ships:
    label = "Ship";
    break;
  default:
    break;
  }
  auto const &c{cameras};
  auto const subject{c.get<uint32_t>(mode == flight_camera::tower ? 0x51ae7c : controller() + 8)};
  std::string name;
  std::string side;
  int speed{0};
  int heading{0};
  int altitude{0};
  int climb{0};
  if(subject && (c.get<uint32_t>(subject + 0x87) & 0x8000)) {
    auto const model{c.get<uint16_t>(subject + 0x7f)};
    if(!state && model < catalogue.objects.size()) {
      name = catalogue.objects[model].name;
    }
    if(state) {
      // DOS 0x16066, October 0x403be5 and retail 0x44bc3f ask the actor
      // for its display name. The base actor (including a pilot) returns a space.
      auto const type{c.actor_class(subject)};
      auto const definition_text{[&](uint32_t field, uint32_t offset) {
        auto const record{c.get<uint32_t>(subject + field)};
        return record ? record + offset : 0U;
      }};
      uint32_t address{};
      if(type == 0x3002 || type == 0x3005 || type == 0x3006) {
        if(state->showcase == demo_edition::none) address = c.get<uint32_t>(subject + 0x17d);
        if(!address) address = definition_text(0xfb, 8);
      } else if(type == 0x3007 || type == 0x3008 || type == 0x300f) {
        auto const field{type == 0x3007 ? 0xc6U : type == 0x3008 ? 0xb2U : 0xb6U};
        address = definition_text(field, demo ? 5U : 17U);
      } else if(type == 0x3003 || (type >= 0x3009 && type <= 0x300b) || (type >= 0x3011 && type <= 0x3015)) {
        address = definition_text(0xbf, 2);
      }
      if(address) {
        for(unsigned i{0}; i < (demo ? 8U : 10U); ++i) {
          auto const ch{state->get<uint8_t>(address + i)};
          if(!ch) break;
          name += static_cast<char>(ch);
        }
      }
    }
    if(subject == subject_address) {
      side = demo ? "YOU" : "Me";
    } else if(c.get<uint8_t>(subject + 18) == c.get<uint8_t>(0x4643fc)) {
      side = "Friend";
    } else {
      side = "Enemy";
    }
    auto const motion{c.get(subject + 0x91)};
    angle_table atans;
    for(uint32_t j{0}; j < atans.size(); ++j) {
      atans[j] = c.get<uint16_t>(0x462658 + j * 2);
    }
    auto const vector{c.vector(subject + (motion ? 0x95 : 0x13))};
    heading = ((-angle_atan2(-vector[2], vector[0], atans) & 16383) * 45) / 2048;
    speed = static_cast<int>((static_cast<uint32_t>(motion * 9) & 65535) / 50) * 10;
    altitude = c.get(subject + 0x29) / 320 * 10;
    auto const velocity{c.vector(subject + 0x95)};
    if(demo) {
      // The "Clm" column in the demo shows the flight-path angle in degrees (0x15fe1).
      auto const horizontal{integer_sqrt(static_cast<uint32_t>(velocity[0] * velocity[0]) +
                                         static_cast<uint32_t>(velocity[2] * velocity[2]))};
      climb = angle_atan2(velocity[1], horizontal, atans) * 45 / 2048;
    } else {
      climb = velocity[1] >> 1;
    }
  }
  int const seconds{(tick >> 4) % 60};
  int const minutes{(tick >> 4) / 60 % 60};
  int const hours{(tick >> 4) / 3600 % 24};
  auto const caption{demo ? std::format("{:<8.8}  {:<8.8}", label, name) : std::format("{:<8.8} {:<10.10}", label, name)};
  auto const text{std::format("{} {:<6.6}  Spd: {:<5} Hdg: {:<4} Alt: {:<5} Clm: {:<{}} {:02}:{:02}:{:02}",
    caption, side, speed, heading, altitude, climb, demo ? 5 : 4, hours, minutes, seconds)};
  framebuffer strip{640, demo ? 18 : 17};
  strip.clear(7);
  strip.fill(0, 640, 0);
  status_font.draw(strip, 10, 1, text, 0);
  double const scale{std::min(target.width / 640., target.height / 480.)};
  int const height{std::max(1, static_cast<int>(std::round(strip.height * scale)))};
  int const width{std::min(target.width, static_cast<int>(std::round(640 * scale)))};
  int const left{(target.width - width) / 2};
  int const top{target.height - height};
  target.fill(static_cast<size_t>(top * target.width), static_cast<size_t>(height * target.width), 7);
  for(int y{0}; y < height; ++y) {
    for(int x{0}; x < width; ++x) {
      target.write(static_cast<size_t>((top + y) * target.width + left + x), strip.pixels[static_cast<size_t>(y * strip.height / height * 640 + std::min(639, x * 640 / width))]);
    }
  }
}

void flight_view::draw_scene(framebuffer &target, flight::player_telemetry const &p, int32_t const tick, unsigned const sub_tick, simulation::mission_runtime *mission) {
  cameras.tower_position = mission ? std::function<std::optional<vector3i>(vector3i const &)>{[mission](vector3i const &p){return mission->tower_position(p);}} : nullptr;
  update_camera(p, tick, sub_tick, mission ? &mission->presentation_state() : nullptr);
  auto scene{mission ? mission->scene() : world_scene{}};
  // The main tick increments on the first of eight 128 Hz steps.
  scene.animation_substep = static_cast<uint32_t>(tick) * 8U - ((8U - sub_tick) & 7U);
  // The DOS showcase uses elapsed time from zero and fixed daylight.
  bool const demo{mission ? mission->world().dos_demo() : data.uses_dos_demo_assets()};
  int32_t const lighting_time{demo ? day_ticks / 2 : p.mission_time};
  auto const update_light{[&]{
    bool const changed{time_of_day.update(lighting, lighting_time, [&]{cockpit.brightness(time_of_day.panel_brightness(static_cast<uint32_t>(lighting_time)));}) != 0};
    if(demo) {
      // DOS 0x12305 installs the fixed daylight vector and material gains.
      lighting.direction = {0, 11585, -11585};
      lighting.diffuse = 13107;
      lighting.ambient = 10649;
      lighting.sun_strength = 0;
    }
    return changed;
  }};
  if(!light_initialised) {
    update_light();
    colours = display_palette(lighting.palette);
    light_initialised = true;
  }
  world.clouds.create(p.cloud_type, p.cloud_base, p.weather_seed);
  world.sun_strength = lighting.sun_strength;
  simulation::detail::animate_parameters(world.parameters, static_cast<uint32_t>(tick));
  world.parameters[0] = lighting.night_colour;
  world.parameters[5] = lighting.first_glow;
  world.parameters[6] = lighting.second_glow;
  if(mission) {
    for(uint32_t i : {0U, 5U, 6U}) {
      mission->presentation_state().put<int16_t>(0x462c88 + i * 2, world.parameters[i]);
    }
    for(uint32_t i{0}; i < world.parameters.size(); ++i) {
      world.parameters[i] = mission->world().get<int16_t>(0x462c88 + i * 2);
    }
  }
  auto const aircraft_basis{mission ? mission->world().basis(subject_address + 0x31) : p.basis};
  vector3i position{mission ? mission->world().vector<int32_t>(subject_address + 0x43) : p.position};
  auto const eye{data.image.read(0x4638b0, 6)};
  bool const unobstructed{mission && (mission->world().get<uint16_t>(0x463820) & 32768)};
  for(size_t k{0}; !unobstructed && k < 3; ++k) {
    int64_t sum{0};
    for(size_t j{0}; j < 3; ++j) {
      sum += aircraft_basis[j][k] * binary_view{eye}.read<int16_t>(j * 2);
    }
    position[k] = narrow32(int64_t{position[k]} + narrow16(narrow32(sum) >> 14));
  }
  auto basis{detail::cockpit_view_basis(aircraft_basis,
    mission ? mission->world().get<int16_t>(0x4631a8) : divide(head_x * 5461, 1280),
    mission ? mission->world().get<int16_t>(0x4631ac) : divide((head_y - 64) * 3727, 780), data.trigonometry)};
  if(mission && camera_mode == flight_camera::cockpit) {
    mission->presentation_state().set_basis(0x51af71, basis);
    mission->presentation_state().set_vector(0x51af83, position);
  }
  auto view{projection({narrow16(target.width), narrow16(target.height)})};
  std::vector<actor_view> actors;
  if(camera_mode != flight_camera::cockpit) {
    position = cameras.vector<int32_t>(0x51aed0 + 0xb3);
    basis = cameras.basis(0x51aed0 + 0xa1);
    if(!mission) {
      actor_view actor;
      actor.model = p.model;
      actor.flags = p.visuals.actor_flags | 0x8000;
      actor.type = 0x3006;
      actor.pose.basis = p.basis;
      actor.pose.position = p.position;
      actor.compose = [&](model_transform &transform, std::vector<int16_t> &parameters){
        aircraft_appearance appearance;
        appearance.flags = p.visuals.model_flags;
        appearance.side = p.visuals.side;
        appearance.exhaust = p.visuals.exhaust;
        appearance.actuators.desired = p.visuals.actuator_demand;
        appearance.actuators.values = p.actuators;
        appearance.speed = p.speed;
        appearance.alpha = p.angle_of_attack;
        appearance.mach = p.mach;
        appearance.airborne = p.regime != 0;
        appearance.stores = p.visuals.stores;
        player_appearance input;
        input.damaged = p.visuals.damaged;
        input.controls = p.visuals.controls;
        input.nozzle = p.visuals.nozzle;
        input.rpm = p.rpm[0];
        input.indicated_alpha = p.angle_of_attack;
        shape_pose pose;
        pose.transform = transform;
        animation.player(appearance, pose, input);
        transform = pose.transform;
        parameters.assign(pose.parameters.begin(), pose.parameters.begin() + pose.count);
      };
      actors.push_back(std::move(actor));
    }
  }
  auto const camera{camera_transform(view, position, basis, lighting.direction)};
  target.scene_palette = display_palette(lighting.palette);
  target.clear(8);
  world.draw(view, camera, target, true, actors, {}, &scene, camera_mode == flight_camera::cockpit ? subject_address : 0);
  if(camera_mode == flight_camera::cockpit && !unobstructed) {
    if(target.width == 640 && target.height == 480 && !horizontal_fov) {
      cockpit.draw(target, p, tick, head_x, head_y, mission ? &mission->presentation_state() : nullptr, &scene, view, lighting.direction, &target);
    } else {
      // The panoramic artwork and its HUD share the original projection. Scale
      // both by focal length, so changing FOV also keeps the sight aligned.
      double const native_focal{321. * 12288. / 7094.};
      double const scale{(double(view.centre[0]) * view.scales[0] / view.scales[2]) / native_focal};
      auto const extent{[&](int n){return std::clamp(static_cast<int>(std::ceil(n / scale / 2)) * 2, 2, 8192);}};
      overlay.resize(extent(target.width), extent(target.height));
      overlay.inherit_backend(target);
      overlay.coverage.resize(overlay.pixels.size());
      overlay.clear(0);
      cockpit.draw(overlay, p, tick, head_x, head_y, mission ? &mission->presentation_state() : nullptr, &scene, view, lighting.direction, &target, scale);
      target.composite(overlay, scale);
    }
  }
  if(mission) {
    auto const commands{instruments::control_position(mission->world())};
    if(!commands.empty()) {
      overlay.resize(640, 480);
      overlay.coverage.resize(overlay.pixels.size());
      overlay.clear(0);
      cockpit.commands(overlay, commands, {320, 240});
      target.fit(overlay);
    }
  }
  // DOS 0x15972 calculates the tint in a scratch palette without uploading it.
  int16_t const g_load{camera_mode == flight_camera::cockpit ? (p.g_load ? p.g_load : int16_t{1}) : int16_t{2}};
  if(mission) effects.filtered_g = mission->world().get(0x463d08);
  bool const advance_load{!mission || mission->world().showcase != demo_edition::windows};
  effects.frame(lighting, demo ? 0 : g_load, world.glare, update_light, [&](game_palette const &palette){colours = display_palette(palette);}, []{}, advance_load);
  if(mission && advance_load) mission->presentation_state().put(0x463d08, effects.filtered_g);
  target.tint_colours(std::max(0, int{effects.previous_glare}), {255, 255, 0});
  if(effects.previous_g) {
    target.tint_colours(std::abs(int{effects.previous_g}), effects.previous_g > 0 ? std::array<int32_t, 3>{0, 0, 0} : std::array<int32_t, 3>{255, 0, 0});
  }
  status_strip(target, p.mission_time, mission ? &mission->world() : nullptr);
}

} // namespace flanker
