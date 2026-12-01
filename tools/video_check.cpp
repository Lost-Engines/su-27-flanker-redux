#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <ranges>
#include <set>
#include "render/flight_view.h"
#include "render/geometry.h"
#include "render/video.h"
#include "simulation/detail/damage_fragments.h"

namespace flanker {
struct world_renderer_probe {
  static std::vector<draw_command> sky(world_renderer &world, view_context const &view) {
    world.queue.clear();
    world.sky(view);
    std::vector<draw_command> commands;
    for(auto const &item : world.queue) {
      commands.insert(commands.end(), item.commands.begin(), item.commands.end());
    }
    return commands;
  }
};
}

namespace {
void check(bool v, char const *message) {
  if(!v) {
    throw std::runtime_error{message};
  }
}
template<class F> void rejects(F f) {
  try {
    f();
  } catch(std::invalid_argument const &) {
    return;
  }
  throw std::runtime_error{"invalid video option accepted"};
}
void check_damage_fragments(flanker::game_data const &data) {
  using namespace flanker;
  using simulation::detail::damage_fragments;
  simulation::detail::world_state w{data.image};
  flight::terrain_queries const terrain{data.terrain};
  auto const actor{w.allocate(194)};
  w.put(actor + 0x7f, damage_chip_model);
  w.set_vector(actor + 0x25, vector3i{0, 96000, 0});
  w.set_vector(actor + 0x95, vector3s{24, 16, 12});
  w.put(actor + 0xb2, 3276 >> 4);
  auto const draw{[&](damage_fragments const &fragments){
    world_scene scene;
    fragments.append(scene, data.trigonometry, 8);
    return scene.late;
  }};
  for(int const multiplier : {0, 1, 4}) {
    damage_fragments fragments{multiplier};
    fragments.load_wreckage_models(w);
    fragments.track(w, actor, false, terrain);
    fragments.track(w, actor, false, terrain);
    fragments.forget(actor);
    for(int t{0}; t < 481; ++t) fragments.advance(terrain);
    auto const flying{draw(fragments)};
    check(flying.size() == static_cast<size_t>(multiplier), "wrong chip count after the native expiry");
    std::set<vector3i> positions;
    for(auto const &item : flying) {
      auto const &chip{std::get<actor_view>(item)};
      positions.insert(chip.pose.position);
      check(chip.parameters.at(1) == 4 && chip.pose.position[1] > 0, "chip vanished during the fall");
    }
    check(positions.size() == flying.size(), "chip trajectories overlap");
    fragments.advance(terrain);
    if(multiplier) {
      auto const next{draw(fragments)};
      check(std::get<actor_view>(next.front()).pose.basis != std::get<actor_view>(flying.front()).pose.basis, "chip stopped tumbling");
    }
    for(int t{0}; t < 1400; ++t) fragments.advance(terrain);
    check(draw(fragments).empty(), "chips survived ground contact");
  }

  damage_fragments wreckage{0};
  wreckage.load_wreckage_models(w);
  auto const model{w.get<uint16_t>(w.get<uint32_t>(0x4663e0 + 0x5f))};
  w.put(actor + 0x7f, model);
  w.put(actor + 0x91, 128);
  w.set_basis(actor + 0x13, identity_basis());
  w.set_vector(actor + 0xb6, vector3i{0, -128 * 16384, 0});
  vector3i hill{-1620000, 0, -1260000};
  hill[1] = terrain.height(hill);
  check(hill[1] > 3200, "missing hillside for wreckage test");
  damage_fragments scenery{4};
  scenery.scenery(hill, 123, terrain);
  scenery.advance(terrain);
  check(draw(scenery).size() == 4, "scenery chips disappeared at launch");
  for(int t{0}; t < 400; ++t) scenery.advance(terrain);
  check(draw(scenery).empty(), "scenery chips survived landing on a hillside");
  auto above{hill};
  above[1] += 1600;
  w.set_vector(actor + 0x25, above);
  wreckage.track(w, actor, false, terrain);
  check(!wreckage.hidden(actor) && draw(wreckage).empty(), "duplicated the authored piece");
  wreckage.track(w, actor, true, terrain);
  auto const continued{draw(wreckage)};
  check(wreckage.hidden(actor) && continued.size() == 1 && std::get<actor_view>(continued.front()).model == model
    && std::get<actor_view>(continued.front()).pose.position == above, "lost wreckage at its native timeout");
  wreckage.forget(actor);
  for(int t{0}; t < 24; ++t) wreckage.advance(terrain);
  check(draw(wreckage).empty(), "wreckage fell through a hillside above sea level");
}

void check_brake_chute_flutter(flanker::game_data const &data) {
  using namespace flanker;
  auto const &nodes{data.models.at("su27").nodes};
  auto const chutes{std::ranges::find_if(nodes, [](auto const &entry){return entry.second.name == "SubParO";})};
  check(chutes != nodes.end(), "Su-27 brake chutes missing from the model");
  view_context view;
  perspective(view, {1920, 1440});
  model_renderer renderer{data, view};
  model_transform camera{identity_basis(), {0, 0, 2000}, 0};
  rotate(camera.basis, 1, 1400, data.trigonometry);
  auto const pose{[&](uint32_t substep, uint32_t aircraft) {
    renderer.commands.clear();
    renderer.animation_substep = substep;
    renderer.draw("su27", camera, {}, chutes->first, true, 0, aircraft);
    std::vector<std::vector<point2s>> geometry;
    for(auto const &c : renderer.commands) geometry.push_back(c.points);
    return geometry;
  }};
  auto const start{pose(80, 1)}, middle{pose(84, 1)}, end{pose(88, 1)};
  check(!start.empty() && start != middle && middle != end && start != end,
    "chutes skipped the intermediate pose between mission ticks");
  check(pose(84, 2) != middle, "two aircraft share a brake-chute pose");
  renderer.random_state(863);
  for(uint32_t at{80}; at <= 88; ++at) {
    pose(at, 2);
    if(at == 84) check(pose(at, 1) == middle, "a second view or a faster refresh changed chute geometry");
  }
  check(pose(88, 1) == end && renderer.random_state() == 863, "draw count affected the flutter or the visual random stream");
}

void check_effect_ranges(flanker::game_data const &data) {
  using namespace flanker;
  view_context view;
  set_projection(view, {3840, 2160}, {16384, 16384, 16384});
  model_transform const camera;
  materials const colours{data.image};
  auto const puff_model{std::ranges::find_if(data.registry, [](auto const &entry){return entry.second == "expl_05";})};
  check(puff_model != data.registry.end(), "missing smoke puff model");
  actor_view puff_actor;
  puff_actor.model = puff_model->first;
  puff_actor.type = 0x3010;
  auto const &metadata{data.metadata[puff_actor.model]};
  for(int metres : {5522, 6901}) {
    puff_actor.pose.position[2] = metres * 32;
    view.detail_distance = 1;
    view.showcase = demo_edition::none;
    check(!project_actor(puff_actor, metadata, view, camera), "retail 1x breakup puff range changed");
    view.detail_distance = default_detail_distance;
    auto const retail{project_actor(puff_actor, metadata, view, camera)};
    view.detail_distance = 1;
    view.showcase = demo_edition::dos;
    auto const demo{project_actor(puff_actor, metadata, view, camera)};
    check(retail && demo && retail->kind == actor_drawing::model && demo->kind == actor_drawing::model,
      "a puff from the 3:36 breakup missed its model draw at gameplay range or at September 1x");
  }
  view.showcase = demo_edition::none;
  smoke_trail trail;
  trail.active = 1;
  trail.age = 96;
  trail.last = 1;
  trail.history[0][0] = -2000;
  trail.history[1][0] = 2000;
  auto const strip{[&](int z){
    trail.position[2] = z;
    return render_trail(trail, view, camera, colours, {0, 1, 3, 2}).polygons;
  }};
  smoke_plume plume;
  plume.age = 64;
  auto const discs{[&](int z, int16_t radius){
    plume.position[2] = z;
    plume.radius = radius;
    return project_plume(plume, view, camera);
  }};
  auto const near_strip{strip(32000)};
  auto const near_plume{discs(16000, 128)};
  check(!near_strip.empty() && !near_plume.empty(), "empty near smoke fixture");
  for(int scale : {1, 3}) {
    auto sight{view};
    perspective(sight, {narrow16(640 * scale), narrow16(480 * scale)});
    sight.detail_distance = default_detail_distance;
    actor_view chip;
    chip.type = 0x3010;
    chip.model = damage_chip_model;
    chip.pose.position[2] = 120 * 32;
    auto const near_chip{project_actor(chip, data.metadata[chip.model], sight, camera)};
    chip.pose.position[2] = 5500 * 32;
    auto const far_chip{project_actor(chip, data.metadata[chip.model], sight, camera)};
    check(near_chip && near_chip->kind == actor_drawing::model && far_chip && far_chip->kind == actor_drawing::point,
      "chip lost its near mesh or distant pixel");
    auto thin{trail};
    thin.age = 0;
    thin.width_shift = 4;
    thin.position[2] = 160000;
    auto const strip_at_width{[&](double width){
      return render_trail(thin, sight, camera, colours, {0, 1, 3, 2}, width).polygons.at(0);
    }};
    auto raw{strip_at_width(0)}, stroke{strip_at_width(scale)};
    auto const height{[](auto const &p){
      auto const [lo, hi]{std::ranges::minmax(p.points | std::views::transform([](point2s q){return q[1];}))};
      return hi - lo;
    }};
    check(height(raw) == 0 && height(stroke) == scale && stroke.pattern == raw.pattern && stroke.depth == raw.depth,
      "a distant smoke strip lost its reference-pixel footprint or fade");
    thin.position[2] = 32000;
    thin.age = 112;
    thin.width_shift = 0;
    check(strip_at_width(0).points == strip_at_width(scale).points, "nearby smoke was inflated by the distant width floor");

    // A collapsed strip crosses the side and near planes in the October chase.
    set_projection(sight, sight.viewport_size, {16384, 16384, 16384});
    thin.position = {};
    thin.age = 0;
    thin.width_shift = 4;
    for(int side : {-1, 1}) {
      thin.history[0] = {narrow16(side * 37), 1, 73};
      thin.history[1] = {narrow16(side * 37), -8, -3};
      auto const clipped{strip_at_width(scale)};
      check(std::ranges::any_of(clipped.points, [&](point2s p){return side * p[0] >= sight.centre[0] - scale;})
        && std::ranges::all_of(clipped.points, [&](point2s p){return std::abs(p[1]) < sight.centre[1] / 5;}),
        "widening a clipped trail painted the screen corner");
    }
  }
  for(double range : {0.25, 1., 2.5, 6., 16.}) {
    view.detail_distance = range;
    int const trail_edge{static_cast<int>(262144 * range)};
    auto const visible{strip(trail_edge - 8)};
    check(visible.size() == 1 && strip(trail_edge).empty(), "smoke ribbon range boundary");
    double const expected_depth{(trail_edge - 8) / (32 * range)};
    check(std::abs(visible.front().depth - expected_depth) <= 1 + 1 / range, "distant ribbon wrapped its sorting depth");
    check(strip(32000).front().points == near_strip.front().points, "detail distance enlarged a smoke ribbon");

    for(int16_t radius : std::array<int16_t, 2>{128, 5000}) {
      int const original_edge{std::min((radius + 1) * 256, (1 << 20) - radius * 32)};
      int const edge{static_cast<int>(original_edge * range)};
      auto const puff{discs(edge - 1, radius)};
      check(!puff.empty() && discs(edge, radius).empty(), "blast plume range boundary");
      double const expected{(edge - 1 - 4 * radius) / (32 * range)};
      check(std::abs(puff.front().depth - expected) < 5, "distant plume wrapped its sorting depth");
    }
    if(range >= 1) {
      auto const near{discs(16000, 128)};
      check(near.size() == near_plume.size() && near.front().radius == near_plume.front().radius,
        "detail distance enlarged a nearby plume");
    }
  }
}

void check_hud_geometry(flanker::game_data const &data, flanker::simulation::mission_runtime &run) {
  flanker::cockpit_renderer cockpit{data};
  flanker::framebuffer panel{640, 480}, display{1024, 1152};
  panel.coverage.resize(panel.pixels.size());
  auto state{run.presentation_state()};
  state.put<uint8_t>(0x46318c, 200); // Distinguish the sight and helmet inks from the panel.
  state.put<uint8_t>(0x4631b4, 7);
  state.put<uint8_t>(0x4645d0, 0);
  state.put<uint16_t>(0x4820e0, 0);
  state.put<uint16_t>(0x481b80, 0);
  state.put(0x481d28, 0);
  state.put(0x481d30, 0);
  int constexpr scale{6};
  int const left{display.width / 2 - scale}, top{display.height / 2};
  auto const draw{[&](int mode, double zoom = 6.) {
    panel.clear(0);
    display.clear(0);
    state.put(0x481d2c, mode);
    cockpit.draw(panel, run.telemetry(), 0, 0, 64, &state, nullptr, {}, {}, &display, zoom);
    check(display.colour_coverage.empty(), "HUD generated blended edge colours over the flat scene");
  }};
  auto const pixel{[&](int x, int y) { return display.pixels.at(static_cast<size_t>(y * display.width + x)); }};
  draw(0);
  // Compare each scanline with the line through the endpoints of the steepest bank mark.
  for(int y{top + 40 * scale}; y < top + 51 * scale; ++y) {
    double const native_y{(y + .5 - top) / scale - .5};
    double const x_centre{left + (.5 - 22 - (native_y - 38) * 8 / 14) * scale};
    int first{static_cast<int>(x_centre) - 7}, last{first + 14};
    while(first < last && pixel(first, y) != 200) ++first;
    while(last > first && pixel(last, y) != 200) --last;
    check(last > first && std::abs((first + last + 1) * .5 - x_centre) <= .55, "HUD bank mark stepped away from its straight centreline");
  }
  int previous_width{0};
  for(int y{top - 87 * scale + 1}; y < top - 81 * scale; ++y) {
    int width{0};
    for(int x{left - 3 * scale}; x < left + 4 * scale; ++x) width += pixel(x, y) == 200;
    check(width >= previous_width && width <= previous_width + 2, "HUD heading triangle has stepped sides");
    previous_width = width;
  }
  check(previous_width >= 5 * scale - 2, "HUD heading triangle lost its filled base");

  // A selected search contact has an outer rectangle and a small hollow centre mark.
  state.put<uint16_t>(0x481b80, 16);
  state.put<uint16_t>(0x462a30, 0);
  state.put<int16_t>(0x481b82, 1);
  state.put<int16_t>(0x481b84, 0);
  state.put<int16_t>(0x481b8a, 9375);
  state.put<int16_t>(0x481b8c, 0);
  draw(1);
  for(int y{0}; y < 32 * scale; ++y) {
    for(int x{0}; x < 22 * scale; ++x) {
      bool const outer{x < scale || x >= 21 * scale || y < scale || y >= 31 * scale};
      int const col{x / scale}, row{y / scale};
      bool const centre{col >= 9 && col <= 11 && row >= 14 && row <= 17 && (col != 10 || row == 14 || row == 17)};
      check((pixel(left - 10 * scale + x, top - 16 * scale + y) == 200) == (outer || centre), "HUD contact box has uneven edges or a filled centre");
    }
  }

  state.put<uint16_t>(0x481b80, 0);
  state.put<int16_t>(0x481c04, 0);
  state.put<int16_t>(0x481c06, 0);
  draw(5);
  double const cx{display.width / 2. + .5 * scale}, cy{top + .5 * scale};
  for(int y{top - 52 * scale}; y < top + 53 * scale; ++y) {
    for(int x{display.width / 2 - 52 * scale}; x < display.width / 2 + 53 * scale; ++x) {
      double const distance{std::abs(std::hypot(x + .5 - cx, y + .5 - cy) - 49.5 * scale)};
      if(distance < 1.5 * scale - .6 || distance > 1.5 * scale + .6) {
        check((pixel(x, y) == 201) == (distance < 1.5 * scale), "HUD helmet ring varies in radius or thickness");
      }
    }
  }

  state.put(0x481d30, 4096);
  state.put<uint16_t>(0x481b80, 0x20);
  state.put<int16_t>(0x481c06, -5); // Offset one native row to put the join in the middle of a display pixel.
  draw(5, 5.5);
  auto const seam{static_cast<size_t>((top + 5) * display.width + display.width / 2 + 198)};
  check(display.pixels[seam] == 201, "helmet crossbar has a gap at fractional display scale");

  state.put<uint16_t>(0x481b80, 0x28);
  state.put<int16_t>(0x481c08, 0);
  state.put<int16_t>(0x481c0a, 0);
  // Sample midway through each sector for every frame, including the empty and full sweep.
  for(int frame{0}; frame <= 12; ++frame) {
    state.put(0x481be8, (200 + (2 * frame + 1) * 1200 / 26) * 32);
    draw(1);
    for(int sector{0}; sector < 12; ++sector) {
      double const angle{(sector + .5) * std::numbers::pi / 6};
      int const x{static_cast<int>(left + (.5 + 13.5 * std::sin(angle)) * scale)};
      int const y{static_cast<int>(top + (.5 - 13.5 * std::cos(angle)) * scale)};
      check((pixel(x, y) == 200) == (sector < frame), "HUD range arc has the wrong sweep or centre");
    }
  }
}

void check_mirror_aircraft(flanker::game_data const &data, std::filesystem::path const &assets) {
  using namespace flanker;
  simulation::mission_runtime run{data, decode_mission(read_file(assets / "mission/t_a2a.mis"))};
  run.prepare_frame();
  auto &state{run.presentation_state()};
  state.put<uint8_t>(0x4645d0, 3);
  auto scene{run.scene()};
  auto player{std::ranges::find(scene.actors, 0x481d50U, &actor_view::address)};
  check(player != scene.actors.end(), "missing player for mirror check");

  std::vector<model_transform> poses;
  std::vector<int16_t> stores;
  int16_t aileron{0};
  auto const compose{player->compose};
  player->compose = [&](model_transform &pose, std::vector<int16_t> &parameters){
    compose(pose, parameters);
    poses.push_back(pose);
    stores.push_back(parameters.at(25));
    check(parameters.at(1) == aileron * 4, "mirror froze the control surfaces");
  };
  cockpit_renderer cockpit{data};
  framebuffer frame{1000, 680}; // Expose all three mirrors together.
  auto const draw{[&]{
    state.put<int16_t>(0x481b72, aileron);
    cockpit.draw(frame, run.telemetry(), run.ticks(), 0, 0, &state, &scene);
  }};
  draw();
  aileron = 81;
  state.put<uint32_t>(player->address + 0x12b + 8 * 6, 0); // Empty station eight (model parameter 25).
  rotate(player->pose.basis, 0, 1873, data.trigonometry);
  player->pose.position[0] += 12345;
  state.set_basis(0x481d81, player->pose.basis);
  state.set_vector(0x481d93, player->pose.position);
  draw();
  check(poses.size() == 4, "only the two side mirrors should draw the player");
  check(stores[0] != 0 && stores[1] == stores[0] && stores[2] == 0 && stores[3] == 0, "mirror ignored the pylon loadout change");
  check(poses[0].basis != poses[1].basis, "side mirrors shared the same aircraft pose");
  for(size_t side{0}; side < 2; ++side) {
    check(poses[side].basis == poses[side + 2].basis && poses[side].position == poses[side + 2].position,
      "reflected airframe moved when the aircraft rolled and translated");
  }
  auto outside{player->pose};
  std::vector<int16_t> parameters;
  compose(outside, parameters);
  check(outside.basis == player->pose.basis && outside.position == player->pose.position, "mirror pose leaked into the outside view");
}

void check_display_mirrors(flanker::game_data const &data, flanker::simulation::mission_runtime &run) {
  using flanker::framebuffer;
  using flanker::narrow16;
  using flanker::point2s;
  struct checkerboard final : flanker::scene_backend {
    std::vector<point2s> viewports;
    void draw(framebuffer &frame, std::span<flanker::draw_command const>) override {
      if(!frame.full_viewport) return;
      viewports.push_back(frame.scene_size());
      auto const [left, top]{frame.scene_offset()};
      frame.colour_pixels.resize(frame.pixels.size());
      frame.colour_coverage.assign(frame.pixels.size(), 1);
      for(int y{0}; y < frame.height; ++y) {
        for(int x{0}; x < frame.width; ++x) {
          frame.colour_pixels[static_cast<size_t>(y * frame.width + x)] = 0xff123450U + ((left + x + top + y) & 1);
        }
      }
    }
  } backend;
  struct sample { double scale; point2s display, head; };
  flanker::cockpit_renderer cockpit{data};
  for(auto const &[scale, size, head] : std::array<sample, 4>{{
        {3., {1920, 1440}, {-320, 80}}, {1.375, {881, 659}, {320, 80}},
        {.625, {400, 300}, {0, 160}}, {3., {1920, 1440}, {0, 0}}}}) {
    framebuffer panel{640, 480}, output{size[0], size[1]}, native_mask{640, 480}, expected{size[0], size[1]};
    panel.coverage.resize(panel.pixels.size());
    auto state{run.presentation_state()};
    state.put<uint8_t>(0x4645d0, 3);
    output.backend = &backend;
    backend.viewports.clear();
    cockpit.draw(panel, run.telemetry(), run.ticks(), head[0], head[1], &state, nullptr, {}, {0, 12000, -10000}, &output, scale);
    output.composite(panel, scale);

    std::array<point2s, 3> corners{}, projected{};
    uint8_t index{0};
    for(auto name : {"mirror1.bin", "mirror2.bin", "mirror3.bin"}) {
      auto const &raw{data.cockpit_resources.at(name)};
      flanker::binary_view record{raw};
      flanker::mirror_geometry mirror{raw, data.trigonometry};
      framebuffer solid{mirror.stride, mirror.height};
      solid.clear(index + 1);
      mirror.blit(native_mask, solid, {-head[0], head[1]});
      double const x{size[0] * .5 + (record.read<int16_t>(0) - head[0] - 320) * scale};
      double const y{size[1] * .5 + (record.read<int16_t>(2) + head[1] - 240) * scale};
      auto const edge{[](double v){return static_cast<int>(std::ceil(v - .5));}};
      corners[index] = {narrow16(edge(x)), narrow16(edge(y))};
      projected[index] = {narrow16(edge(x + mirror.width * scale) - edge(x)), narrow16(edge(y + mirror.height * scale) - edge(y))};
      ++index;
    }
    expected.composite(native_mask, scale);
    std::set<point2s> visible;
    for(size_t i{0}; i < expected.pixels.size(); ++i) {
      uint8_t const id{expected.pixels[i]};
      bool const reflected{!output.colour_coverage.empty() && output.colour_coverage[i]};
      check(reflected == (id != 0), "scaled mirror escaped the glass or left a hole");
      if(!id) continue;
      visible.insert(projected[id - 1]);
      auto const [left, top]{corners[id - 1]};
      int const x{static_cast<int>(i) % size[0]}, y{static_cast<int>(i) / size[0]};
      check(output.colour_pixels[i] == 0xff123450U + ((x - left + y - top) & 1), "reflection repeated or shifted a display pixel");
    }
    check(visible.size() == backend.viewports.size() && std::ranges::all_of(backend.viewports, [&](auto s){return visible.contains(s);}),
      "mirror redraws or projection sizes disagree with the visible glass");
  }
  flanker::mirror_geometry centre{data.cockpit_resources.at("mirror1.bin"), data.trigonometry};
  auto const zoom{centre.layout({-4700., 2010.}, 27.5, {0, 0, 8192, 768})};
  check(!zoom.glass.empty() && zoom.projection_size[0] > 8192 && zoom.surface_size == point2s{8192, 768},
    "zoomed mirror exceeded framebuffer limits or narrowed its field of view");
}

void check_tile_ranges(flanker::game_data const &data) {
  using namespace flanker;
  int constexpr tile{0x100000};
  view_context view;
  perspective(view, {640, 480});
  auto const camera{camera_transform(view, {-1, 64000, -tile + 1}, identity_basis(), {0, 16384, 0})};
  cloud_layer clouds{data};
  clouds.create(1, 64000, 17);
  std::set<vector3i> native;
  clouds.draw(view.camera_position, [&](actor_view const &a){native.insert(a.pose.position);});
  check(native.size() == 63, "native weather field lost one of its seven clouds per tile");
  view.detail_distance = default_detail_distance;
  std::set<vector3i> extended;
  bool distant_cloud{false};
  clouds.draw(view.camera_position, [&](actor_view const &a){
    extended.insert(a.pose.position);
    if(a.pose.position[2] - view.camera_position[2] >= 3 * tile
      && project_actor(a, data.metadata[a.model], view, camera)) {
      distant_cloud = true;
    }
  }, view.detail_distance);
  check(std::ranges::includes(extended, native) && distant_cloud, "extended weather field lost nearby or distant clouds");
  auto const original_clouds{native};
  native.clear();
  view.detail_distance = 1;
  clouds.draw(view.camera_position, [&](actor_view const &a){native.insert(a.pose.position);});
  check(native == original_clouds, "changing cloud range moved the weather");

  // Look east from eighteen coarse tiles off the western edge of the map.
  // At 100 km altitude, the extended view reaches the coast over the old 16-tile cap.
  auto const coast{camera_transform(view, {-8 * 2 * tile, 3200000, -28 * 2 * tile}, identity_basis(), {0, 16384, 0})};
  framebuffer frame;
  world_renderer terrain{data};
  terrain.draw(view, coast, frame, false);
  check(terrain.command_count == 0, "coast fixture is inside native terrain range");
  view.detail_distance = default_detail_distance;
  terrain.draw(view, coast, frame, false);
  check(terrain.command_count > 0 && std::ranges::any_of(frame.pixels, [](uint8_t p){return p != 0;}), "coast past sixteen tiles did not reach the framebuffer");

  view.flags |= 0x4000;
  view.detail_distance = 1;
  view.terrain_focus = {-8 * 2 * tile, 0, -9 * 2 * tile};
  auto const focused{camera_transform(view, {-8 * 2 * tile, 320000, -28 * 2 * tile}, identity_basis(), {0, 16384, 0})};
  terrain.draw(view, focused, frame, false);
  check(terrain.command_count > 0, "a distant terrain focus wrapped before traversal");
}
}
int main(int argc, char **argv) {
  using flanker::actor_view;
  using flanker::basis3s;
  using flanker::binary_view;
  using flanker::camera_transform;
  using flanker::cockpit_renderer;
  using flanker::decode_mission;
  using flanker::default_detail_distance;
  using flanker::draw_command;
  using flanker::drawing_kind;
  using flanker::flight_camera;
  using flanker::flight_view;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::identity_basis;
  using flanker::mirror_geometry;
  using flanker::model_distance;
  using flanker::model_renderer;
  using flanker::parse_detail_distance;
  using flanker::parse_fov;
  using flanker::parse_resolution;
  using flanker::perspective;
  using flanker::point2s;
  using flanker::prepare;
  using flanker::project_actor;
  using flanker::read_file;
  using flanker::rotate;
  using flanker::scene_backend;
  using flanker::screen_lod_distance;
  using flanker::vector3i;
  using flanker::vector3s;
  using flanker::view_context;
  using flanker::world_renderer;
  using flanker::world_renderer_probe;
  check(argc == 2 || argc == 3, "usage: video_check ASSETS [CAPTURES]");
  check(!parse_resolution("auto") && !parse_resolution("window"), "automatic resolution");
  check(parse_resolution("3840x2160") == point2s{3840, 2160}, "fixed 4K resolution");
  for(auto text : {"", "1920", "1920x", "1920x1080junk", "0x480", "9000x480", "640x-480"}) {
    rejects([&]{parse_resolution(text);});
  }
  for(auto text : {"", "nan", "inf", "29", "151", "90deg"}) {
    rejects([&]{parse_fov(text);});
  }
  check(parse_fov("90.5") == 90.5, "fractional FOV");
  check(default_detail_distance == 12.0 && parse_detail_distance("6.25") == 6.25, "detail distance default and fractional option");
  check(flanker::default_damage_fragment_multiplier == 4 && flanker::parse_damage_fragment_multiplier("0") == 0
    && flanker::parse_damage_fragment_multiplier("64") == 64, "damage fragment default or range");
  for(auto text : {"", "-1", "2.5", "4x", "65", "9999999999999"}) {
    rejects([&]{flanker::parse_damage_fragment_multiplier(text);});
  }
  for(auto text : {"", "nan", "inf", "0", "-1", "0.24", "16.01", "6x", "6junk"}) {
    rejects([&]{parse_detail_distance(text);});
  }
  view_context view;
  perspective(view, {640, 480});
  check(view.frustum == vector3s{10000, 7500, 17320} && view.scales == vector3s{12288, 16384, 7094}, "default 4:3 projection changed");
  for(point2s size : {point2s{640, 480}, point2s{1193, 677}, point2s{3840, 2160}, point2s{768, 1024}, point2s{8192, 320}}) {
    for(double fov : {30., 60., 90., 120., 150.}) {
      perspective(view, size, fov);
      double const fx{double(size[0]) * view.scales[0] / view.scales[2] / 2};
      double const fy{double(size[1]) * view.scales[1] / view.scales[2] / 2};
      double const expected{size[0] / (2 * std::tan(fov * std::numbers::pi / 360.))};
      check(std::abs(fx / expected - 1) < .006 && std::abs(fx / fy - 1) < .006, "FOV/aspect projection mismatch");
      check(*std::min_element(view.scales.begin(), view.scales.end()) > 0 && *std::max_element(view.scales.begin(), view.scales.end()) <= 16384, "projection scale overflow");
    }
    perspective(view, size);
    check(std::abs(double(view.frustum[1]) / view.frustum[2] - 7500. / 17320.) < .0002, "resizing changed default vertical FOV");
  }
  framebuffer layer{4, 4};
  framebuffer output{8, 8};
  layer.coverage.resize(16);
  layer.clear(0);
  output.clear(7);
  layer.point({-1, -1}, 0);
  layer.line({0, -1}, {1, -1}, 2);
  output.composite(layer, 2);
  check(output.pixels[0] == 7 && output.pixels[2 * 8 + 2] == 0 && output.pixels[2 * 8 + 4] == 2, "transparent layer lost opaque black or horizontal lines");
  game_data data{argv[1]};
  check_damage_fragments(data);
  check_brake_chute_flutter(data);
  check_effect_ranges(data);
  check_tile_ranges(data);
  // Moving the same actor N times farther away at multiplier N must preserve
  // every visibility/LOD decision, including distances past the old 16-bit cap.
  auto id{std::ranges::find_if(data.registry, [](auto const &entry){return entry.second == "su27";})->first};
  auto const &metadata{data.metadata[id]};
  actor_view actor;
  actor.model = id;
  actor.flags = 0x10000;
  view_context original;
  perspective(original, {640, 480});
  auto const camera{camera_transform(original, {0, 0, 0}, identity_basis(), {0, 12000, -10000})};
  for(double multiplier : {0.25, 1.0, 2.5, 6.0, 16.0}) {
    auto enhanced{original};
    enhanced.detail_distance = multiplier;
    for(int metres : {100, 400, 530, 731, 2000, 4750, 4752, 7124, 7128, 9500, 9504, 16000, 40000}) {
      actor.pose.position = {0, 0, metres * 32};
      auto const reference{project_actor(actor, metadata, original, camera)};
      actor.pose.position[2] = static_cast<int32_t>(metres * 32 * multiplier);
      auto const scaled{project_actor(actor, metadata, enhanced, camera)};
      check(bool(reference) == bool(scaled), "detail multiplier did not scale actor visibility");
      if(reference) {
        check(reference->kind == scaled->kind && reference->distance == scaled->distance && reference->depth == scaled->depth, "detail multiplier changed corresponding actor LOD/ordering");
      }
    }
  }
  // Static scenery must scale before saturation too. The old clamp otherwise
  // makes a distant model stay visible indefinitely at larger multipliers.
  auto const far{prepare({identity_basis(), {0, 0, 60000 * 32}, 31}, original, 3)};
  check(model_distance(far, {0, 0, 0}, 5) == 32767, "native distance saturation fixture");
  check(std::abs(model_distance(far, {0, 0, 0}, 5, 6.0) - 10000) <= 2, "scenery distance scaled after saturation");
  check(model_distance(far, {0, 0, 0}, 5, 6.0) > metadata.maximum_distance, "out-of-range scenery survives scaled cutoff");

  // Model complexity follows pixel density without changing actor visibility,
  // light size or sorting keys. Compare a small aircraft and a close-up of it.
  view_context lod_view;
  perspective(lod_view, {3840, 2160}, 120.0);
  lod_view.detail_distance = 12;
  auto const centre_lod{screen_lod_distance(lod_view, {0, 0, 128000}, 250)};
  check(centre_lod > 250, "wide FOV did not reduce excessive model detail");
  check(screen_lod_distance(lod_view, {128000, 0, 128000}, 333) <= centre_lod + 2, "wide-FOV edges simplified before equivalent central objects");
  auto const low_resolution{lod_view};
  perspective(lod_view, {7680, 4320}, 120.0);
  check(screen_lod_distance(lod_view, {0, 0, 128000}, 250) < centre_lod, "higher resolution did not earn more model detail");
  perspective(lod_view, {3840, 2160}, 30.0);
  check(screen_lod_distance(lod_view, {0, 0, 128000}, 250) == 250, "zoomed models lost requested detail");
  lod_view = low_resolution;
  lod_view.detail_distance = 1;
  check(screen_lod_distance(lod_view, {0, 0, 128000}, 250) == 250, "original-distance model LOD changed");
  auto const model_commands{[&](view_context const &context, int32_t z, int32_t distance, bool force = true){
    model_renderer renderer{data, context};
    renderer.distance_key = distance;
    renderer.draw("su27", {identity_basis(), {0, 0, z}, 0}, {}, 0, force);
    return renderer.commands.size();
  }};
  auto const full{model_commands(lod_view, 128000, 250)};
  auto const reduced{model_commands(low_resolution, 128000, 250)};
  check(reduced > 0 && reduced < full, "small aircraft was not retained with a simpler authored model");
  check(model_commands(low_resolution, 128000, 2000, false) > 0, "pixel LOD discarded an otherwise visible model");
  check(model_commands(lod_view, 3200, 6) == model_commands(low_resolution, 3200, 6), "nearby aircraft lost detail");

  // Extending terrain/model visibility must not extend the close-up ground
  // marks. Compare emitted marks so both Flat and Smooth receive the same set.
  struct ground_capture final : scene_backend {
    std::vector<vector3s> marks;
    size_t scenery{0};
    void draw(framebuffer &frame, std::span<draw_command const> commands) override {
      marks.clear();
      scenery = 0;
      for(auto const &c : commands) {
        if(c.kind == drawing_kind::ground_detail) {
          marks.insert(marks.end(), c.ground_marks.begin(), c.ground_marks.end());
        } else {
          ++scenery;
        }
      }
      std::ranges::sort(marks);
      frame.draw(commands);
    }
  } ground_backend;
  bool ground_unchanged{true};
  bool scenery_extended{false};
  for(int height : {1024, 32000}) {
    view_context ground_view;
    perspective(ground_view, {1193, 677}, 90.);
    ground_view.flags |= 0x200;
    basis3s basis{{{0, 0, 16384}, {0, -16384, 0}, {16384, 0, 0}}};
    rotate(basis, 0, 512, data.trigonometry);
    rotate(basis, 2, height == 1024 ? 0 : 1800, data.trigonometry);
    auto const transform{camera_transform(ground_view, {-78400, height, -38400}, basis, {4000, 14000, -6000})};
    std::vector<vector3s> close_marks;
    size_t near_scenery{0};
    for(double multiplier : {1., 6., 12., 16.}) {
      ground_view.detail_distance = multiplier;
      framebuffer scene{1193, 677};
      scene.backend = &ground_backend;
      world_renderer terrain{data};
      terrain.draw(ground_view, transform, scene);
      check(!ground_backend.marks.empty(), "ground-detail fixture contains no close marks");
      if(multiplier == 1) {
        close_marks = ground_backend.marks;
        near_scenery = ground_backend.scenery;
      } else {
        ground_unchanged &= ground_backend.marks == close_marks;
        scenery_extended |= ground_backend.scenery > near_scenery;
      }
      std::cout << "Ground marks at " << height / 32 << " m, detail " << multiplier << "x: " << ground_backend.marks.size() << '\n';
      if(argc == 3 && (multiplier == 1 || multiplier == 12)) {
        std::filesystem::create_directories(argv[2]);
        scene.save_ppm(std::filesystem::path{argv[2]} / ("ground-" + std::to_string(height / 32) + "m-" + std::to_string(int(multiplier)) + "x.ppm"), data.palette);
      }
    }
  }
  check(ground_unchanged, "detail distance extends the ground-dot field");
  check(scenery_extended, "ground-dot cutoff prevented distant scenery extending");

  // Sweep 1 crosses a coarse terrain-cell boundary at runway height. A fixed
  // 1.5r frustum bound wrongly rejected the runway's parent tile at wide FOVs.
  {
    game_data legacy{argv[1], true};
    world_renderer airfield{legacy};
    airfield.terrain_only = true;
    struct runway_pose {
      vector3i position;
      basis3s basis;
    };
    std::array<runway_pose, 4> const poses{{
      {{184, 72, -39755}, {{{-13899, -1, -8675}, {-487, -16358, 782}, {-8661, 922, 13877}}}},
      {{-79, 72, -39831}, {{{-14682, -1, -7271}, {-408, -16358, 826}, {-7259, 922, 14658}}}},
      {{-213, 72, -39864}, {{{-15021, -1, -6542}, {-367, -16358, 845}, {-6531, 922, 14997}}}},
      {{-485, 72, -39919}, {{{-15590, -1, -5038}, {-283, -16358, 877}, {-5030, 922, 15565}}}}
    }};
    framebuffer runway{3840, 2160};
    for(auto const &pose : poses) {
      for(double fov : {60., 120., 150.}) {
        view_context view;
        perspective(view, {3840, 2160}, fov);
        view.detail_distance = 12;
        view.flags = 0x301b;
        auto const camera{camera_transform(view, pose.position, pose.basis, {4000, 14000, -6000})};
        airfield.draw(view, camera, runway);
        for(int x : {640, 1920, 3200}) {
          check(runway.pixels[static_cast<size_t>(1800 * 3840 + x)] == 194, "wide-FOV culling discarded the Sweep 1 runway");
        }
      }
    }
  }

  check_mirror_aircraft(data, argv[1]);
  auto scenario{decode_mission(read_file(std::filesystem::path{argv[1]} / "mission/t_freef.mis"))};
  flanker::simulation::mission_runtime run{data, scenario};
  for(int i{0}; i < 8; ++i) {
    run.step();
  }
  check_hud_geometry(data, run);
  check_display_mirrors(data, run);
  // Keep visual fixtures for the two reported situations: tower-height coastal
  // scenery and a banked aircraft high above it, at Redux's longer draw range.
  if(argc == 3) {
    std::filesystem::create_directories(argv[2]);
    flanker::simulation::mission_runtime takeoff{data, decode_mission(read_file(std::filesystem::path{argv[1]} / "mission/t_ftoff.mis"))};
    flight_view tower{data};
    tower.select(flight_camera::tower);
    tower.detail_distance = 6;
    framebuffer capture{1280, 720};
    tower.draw(capture, takeoff);
    capture.save_ppm(std::filesystem::path{argv[2]} / "horizon-tower.ppm", tower.palette());
    auto airborne{takeoff.telemetry()};
    airborne.position[1] = 2500 * 32;
    rotate(airborne.basis, 0, 600, data.trigonometry);
    flight_view chase{data};
    chase.select(flight_camera::chase);
    chase.detail_distance = 6;
    chase.draw(capture, airborne, 0);
    capture.save_ppm(std::filesystem::path{argv[2]} / "horizon-airborne.ppm", chase.palette());
  }
  // A ray just below the geometric horizon intersects the flat sea plane,
  // regardless of altitude, bank, FOV or the terrain visibility multiplier.
  // Its background must therefore be water, not a sky band.
  world_renderer sea{data};
  size_t horizon_samples{0};
  for(auto const size : {point2s{640, 480}, point2s{1598, 1196}, point2s{1920, 1080}}) {
    for(int metres : {20, 2500}) {
      for(int bank : {-600, 0, 600}) {
        for(double fov : {60., 100.}) {
          view_context horizon;
          perspective(horizon, size, fov);
          basis3s basis{{{0, 0, 16384}, {0, -16384, 0}, {16384, 0, 0}}};
          rotate(basis, 2, bank, data.trigonometry);
          camera_transform(horizon, {0, metres * 32, 0}, basis, {0, 16384, 0});
          framebuffer ocean{size[0], size[1]};
          ocean.clear(0);
          ocean.draw(world_renderer_probe::sky(sea, horizon));
          for(int y{4}; y < size[1] - 4; y += 7) {
            for(int x{4}; x < size[0] - 4; x += 13) {
              double const rx{double(x - ocean.origin[0]) * horizon.frustum[0] / (double(size[0]) / 2 * horizon.frustum[2])};
              double const ry{double(y - ocean.origin[1]) * horizon.frustum[1] / (double(size[1]) / 2 * horizon.frustum[2])};
              double const world_y{rx * basis[0][1] + ry * basis[1][1] + basis[2][1]};
              if(std::abs(world_y) < 128) {
                continue;
              }                              // Leave several raster pixels at the shared edge.
              auto const colour{ocean.pixels[static_cast<size_t>(y * size[0] + x)]};
              check(colour >= 160 && colour <= 185, "sky background contains an uncovered pixel");
              check((colour >= 173) == (world_y < 0), "sky/sea boundary does not meet the flat terrain horizon");
              ++horizon_samples;
            }
          }
        }
      }
    }
  }
  std::cout << horizon_samples << " independent sky/sea ray samples passed\n";
  // Translating the original cockpit into a larger logical canvas must not
  // change any of its pixels, including mirrors beyond the old 640x480 clip.
  for(auto head : {point2s{0, 0}, point2s{-256, 192}, point2s{256, 192}, point2s{0, 256}}) {
    cockpit_renderer native{data};
    cockpit_renderer panoramic{data};
    framebuffer reference{640, 480};
    framebuffer wide{1280, 960};
    reference.clear(42);
    wide.clear(42);
    auto native_state{run.presentation_state()};
    auto wide_state{native_state};
    native_state.put<uint8_t>(0x4645d0, 3);
    wide_state.put<uint8_t>(0x4645d0, 3);
    auto const p{run.telemetry()};
    native.draw(reference, p, 0, head[0], head[1], &native_state);
    panoramic.draw(wide, p, 0, head[0], head[1], &wide_state);
    for(int y{0}; y < 480; ++y) {
      for(int x{0}; x < 640; ++x) {
        check(reference.pixels[static_cast<size_t>(y * 640 + x)] == wide.pixels[static_cast<size_t>((y + 240) * 1280 + x + 320)], "panoramic cockpit differs from the original after translation");
      }
    }
    if(argc == 3) {
      std::filesystem::create_directories(argv[2]);
      wide.save_ppm(std::filesystem::path{argv[2]} / ("mirrors-" + std::to_string(head[0]) + "-" + std::to_string(head[1]) + ".ppm"), data.palette);
    }
  }
  // Mirror culling must match the glass mask, including a single visible pixel
  // at any screen edge. A bounding box alone renders empty rounded corners.
  size_t empty_corners{0};
  size_t visible_edges{0};
  for(auto name : {"mirror1.bin", "mirror2.bin", "mirror3.bin"}) {
    auto const &raw{data.cockpit_resources.at(name)};
    binary_view record{raw};
    mirror_geometry mirror{raw, data.trigonometry};
    for(auto const [distance, expected] : std::array<std::pair<double, double>, 7>{{{.25, .25}, {1., 1.}, {3., 1.}, {4., 1.}, {6., 1.5}, {12., 3.}, {16., 4.}}}) {
      view_context reflected;
      reflected.detail_distance = distance;
      mirror.camera({run.telemetry().basis, run.telemetry().position, 0}, reflected, {0, 12000, -10000});
      check(reflected.detail_distance == expected, "mirror detail range did not scale independently");
    }
    framebuffer source{mirror.stride, mirror.height};
    source.clear(7);
    for(auto size : {point2s{64, 48}, point2s{1280, 960}}) {
      framebuffer target{size[0], size[1]};
      for(int x : {-mirror.width, -mirror.width + 1, 0, size[0] - 1, int{size[0]}}) {
        for(int y : {-mirror.height, -mirror.height + 1, 0, size[1] - 1, int{size[1]}}) {
          std::array<int, 2> const origin{x - record.read<int16_t>(0), y - record.read<int16_t>(2)};
          target.clear(0);
          mirror.blit(target, source, origin);
          bool const painted{std::ranges::any_of(target.pixels, [](auto v){return v != 0;})};
          check(mirror.visible(target, origin) == painted, "mirror visibility differs from its actual glass mask");
          bool const bounds{x < size[0] && y < size[1] && x + mirror.width > 0 && y + mirror.height > 0};
          empty_corners += bounds && !painted;
          visible_edges += painted;
        }
      }
    }
  }
  check(empty_corners && visible_edges, "mirror visibility fixture misses empty corners or visible glass");
  std::cout << "Mirror range and 150 masked visibility cases passed (" << empty_corners << " empty corners skipped)\n";
  flight_view flight{data};
  check(flight.detail_distance == default_detail_distance, "a newly constructed flight view lost the gameplay default");
  for(double multiplier : {1.0, 6.0}) {
    flight.detail_distance = multiplier;
    output.resize(1280, 720);
    flight.draw(output, run);
    check(output.colour_coverage.empty(), "flat cockpit frame acquired true-colour edges");
    if(argc == 3) {
      output.save_ppm(std::filesystem::path{argv[2]} / ("detail-" + std::to_string(int(multiplier)) + "x.ppm"), flight.palette());
    }
  }

  for(auto const camera : {flight_camera::cockpit, flight_camera::outside}) {
    flight.select(camera);
    for(auto const &[size, fov] : std::array<std::pair<point2s, double>, 5>{{{{1193, 677}, 30}, {{1920, 1080}, 90}, {{3840, 2160}, 75}, {{768, 1024}, 120}, {{1920, 1080}, 150}}}) {
      output.resize(size[0], size[1]);
      flight.horizontal_fov = fov;
      flight.draw(output, run);
      check(std::count(output.pixels.begin(), output.pixels.end(), output.pixels[0]) < static_cast<ptrdiff_t>(output.pixels.size() * 9 / 10), "scene is unexpectedly blank");
      if(argc == 3) {
        std::filesystem::create_directories(argv[2]);
        output.save_ppm(std::filesystem::path{argv[2]} / (std::to_string(int(camera)) + "-" + std::to_string(size[0]) + "-" + std::to_string(int(fov)) + ".ppm"), flight.palette());
      }
    }
  }
  // Pitch/bank extremes exercise the expanded sky range, including looking
  // straight down and wide frusta whose corner heights no longer fit int16.
  auto p{run.telemetry()};
  flight.select(flight_camera::cockpit);
  flight.horizontal_fov = 150.;
  output.resize(1280, 720);
  for(int angle : {-4096, -3000, 3000, 4096}) {
    auto q = p;
    rotate(q.basis, 2, angle, data.trigonometry);
    flight.draw(output, q, 0);
  }
  std::cout << "Video options, square-pixel projection, transparent cockpit layers and ten high-resolution flight views passed\n";
}
