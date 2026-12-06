#include <algorithm>
#include <bit>
#include <cstdlib>
#include <iostream>
#include <set>
#include "platform/opengl_scene.h"
#include "platform/window.h"
#include "flight/airports.h"
#include "render/flight_view.h"

using flanker::world_renderer;

namespace flanker {
struct flight_view_probe {
  static auto &state(flight_view &view) {
    return view.cameras;
  }
};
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
void check(bool pass, char const *message) {
  if(!pass) {
    throw std::runtime_error{message};
  }
}
uint32_t rgba(uint8_t r, uint8_t g, uint8_t b) {
  return std::bit_cast<uint32_t>(std::array<uint8_t, 4>{r, g, b, 255});
}

void check_matrix_restore(flanker::opengl_scene &renderer) {
  flanker::framebuffer frame{32, 32};
  // Exercise the fresh context before anything explicitly selects a matrix.
  renderer.draw(frame, {});
  check(glGetError() == GL_NO_ERROR, "first Smooth draw left an OpenGL error");

  glMatrixMode(GL_MODELVIEW);
  glTranslatef(2, 0, 0);
  glMatrixMode(GL_PROJECTION);
  glTranslatef(3, 0, 0);
  glMatrixMode(GL_TEXTURE);
  renderer.draw(frame, {});
  glTranslatef(4, 0, 0); // Must apply to the caller's texture matrix.
  std::array<GLfloat, 16> matrix{};
  glGetFloatv(GL_MODELVIEW_MATRIX, matrix.data());
  check(matrix[12] == 2, "Smooth draw changed the modelview matrix");
  glGetFloatv(GL_PROJECTION_MATRIX, matrix.data());
  check(matrix[12] == 3, "Smooth draw changed the projection matrix");
  glGetFloatv(GL_TEXTURE_MATRIX, matrix.data());
  check(matrix[12] == 4, "Smooth draw did not restore the selected matrix");
  check(glGetError() == GL_NO_ERROR, "restoring the caller's matrices raised an OpenGL error");
  for(auto mode : {GL_TEXTURE, GL_PROJECTION, GL_MODELVIEW}) {
    glMatrixMode(mode);
    glLoadIdentity();
  }
}

void check_fullscreen_shortcut(flanker::window &display) {
  auto *const host{display.get()};
  auto const key{glfwSetKeyCallback(host, nullptr)};
  glfwSetKeyCallback(host, key);
  for(int const enter : {GLFW_KEY_ENTER, GLFW_KEY_KP_ENTER}) {
    bool const was_fullscreen{glfwGetWindowMonitor(host) != nullptr};
    key(host, enter, 0, GLFW_PRESS, GLFW_MOD_ALT);
    check(!display.pressed(enter) && display.keys.empty(), "Alt+Enter reached the game");
    display.poll();
    check((glfwGetWindowMonitor(host) != nullptr) != was_fullscreen, "Alt+Enter did not switch window mode");

    // Release Alt first and allow the held Enter to repeat.
    key(host, enter, 0, GLFW_REPEAT, 0);
    key(host, enter, 0, GLFW_RELEASE, 0);
    check(display.keys.empty(), "fullscreen shortcut leaked a repeat or release");
    display.poll();
    check((glfwGetWindowMonitor(host) != nullptr) != was_fullscreen, "held Enter toggled fullscreen twice");

    key(host, enter, 0, GLFW_PRESS, 0);
    key(host, enter, 0, GLFW_RELEASE, 0);
    check(display.pressed(enter) && display.keys.size() == 2, "ordinary Enter was lost after Alt+Enter");
    display.poll();
    check((glfwGetWindowMonitor(host) != nullptr) != was_fullscreen, "ordinary Enter changed window mode");
  }
}

void check_mirror_crop(flanker::game_data const &data, flanker::opengl_scene &renderer) {
  using flanker::framebuffer;
  std::array<flanker::draw_command, 5> commands;
  auto &background{commands[0]};
  background.points = {{-79, -58}, {79, -58}, {79, 58}, {-79, 58}};
  background.colour = 24;
  auto &stipple{commands[1]};
  stipple.points = {{35, -50}, {72, -50}, {72, -8}, {35, -8}};
  stipple.mode = 6;
  stipple.pattern = {1, 3, 7, 15, 31, 63, 127, 255};
  stipple.colour = 15;
  auto &mesh{commands[2]};
  mesh = stipple;
  mesh.points = {{45, -34}, {58, -34}, {58, -17}, {45, -17}};
  mesh.mode = 2;
  mesh.mesh = true;
  mesh.colour = 12;
  auto &line{commands[3]};
  line.kind = flanker::drawing_kind::line;
  line.points = {{43, -23}, {65, -23}};
  line.colour = 10;
  auto &point{commands[4]};
  point.kind = flanker::drawing_kind::point;
  point.points = {{54, -25}};
  point.colour = 14;

  for(bool smooth : {false, true}) {
    framebuffer full{158, 116}, crop{37, 43};
    auto const draw{[&](framebuffer &frame){
      frame.full_viewport = flanker::point2s{158, 116};
      frame.scene_palette = data.palette;
      if(smooth) renderer.draw(frame, commands);
      else frame.draw(commands);
      return frame.rgba(data.palette);
    }};
    auto const pixels{draw(full)};
    int const left{113}, top{13};
    crop.origin = {flanker::narrow16(full.origin[0] - left), flanker::narrow16(full.origin[1] - top)};
    auto const clipped{draw(crop)};
    check(std::set<uint32_t>(clipped.begin(), clipped.end()).size() >= 4, "cropped mirror lost its reflected geometry");
    for(int y{0}; y < crop.height; ++y) {
      for(int x{0}; x < crop.width; ++x) {
        check(clipped[static_cast<size_t>(y * crop.width + x)] == pixels[static_cast<size_t>((top + y) * full.width + left + x)],
          "clipping a mirror shifted its geometry or dither");
      }
    }
  }
}

void check_effect_strokes(flanker::game_data const &data, flanker::opengl_scene &renderer) {
  flanker::framebuffer flat{128, 96}, smooth{128, 96};
  flat.scene_palette = smooth.scene_palette = data.palette;
  std::array<flanker::draw_command, 2> marks;
  marks[0].kind = flanker::drawing_kind::line;
  marks[0].points = {{-32, -16}, {0, -16}, {0, 8}};
  marks[1].kind = flanker::drawing_kind::point;
  marks[1].points = {{24, 8}};
  for(auto &mark : marks) {
    mark.mark_scale = 3;
    mark.colour = 15;
  }
  flat.draw(marks);
  renderer.draw(smooth, marks);
  auto const &c{data.palette[15]};
  auto const ink{rgba(c.red, c.green, c.blue)};
  for(auto const &pixels : {flat.rgba(data.palette), smooth.rgba(data.palette)}) {
    for(int y{29}; y <= 35; ++y) {
      check((pixels[y * 128 + 46] == ink) == (y >= 31 && y <= 33), "HD effect line lost its three-pixel footprint");
    }
    check(pixels[44 * 128 + 48] != ink, "open effect streak acquired a closing edge");
    int dots{0};
    for(int y{53}; y <= 59; ++y) {
      for(int x{85}; x <= 91; ++x) dots += pixels[y * 128 + x] == ink;
    }
    check(dots == 9, "HD effect point lost its three-pixel footprint");
  }
}

void check_tarantul_railings(flanker::game_data const &data, flanker::opengl_scene &renderer) {
  flanker::view_context view;
  view.smooth = true;
  flanker::model_renderer model{data, view};
  flanker::model_transform pose;
  flanker::rotate(pose.basis, 0, 1500, data.trigonometry);
  flanker::rotate(pose.basis, 1, 2100, data.trigonometry);
  pose.position[2] = data.models.at("katersm4").nodes.at(0).radius * 3;
  model.draw_preview("katersm4", pose, 0);
  std::vector<flanker::draw_command> panels;
  for(auto const &c : model.commands) {
    if(c.mesh && c.kind == flanker::drawing_kind::fill) {
      panels.push_back(c);
    }
  }
  auto const hull_rail{std::ranges::find_if(panels, [](auto const &c){return c.points.size() == 16;})};
  check(hull_rail != panels.end(), "Tarantul hull rail missing");
  for(auto [width, height] : {std::array{640, 479}, std::array{641, 479}, std::array{1920, 1440}}) {
    flanker::framebuffer flat{width, height}, smooth{width, height};
    flat.origin = smooth.origin = {311, 223};
    flat.clear(255);
    smooth.clear(255);
    flat.scene_palette = smooth.scene_palette = data.palette;
    flat.draw(panels);
    renderer.draw(smooth, panels);
    check(std::ranges::count_if(flat.pixels, [](uint8_t p){return p != 255;}) > 100, "Tarantul mesh did not cover the frame");
    check(flat.rgba(data.palette) == smooth.rgba(data.palette), "smooth Tarantul mesh differs from indexed coverage");
    if(width == 1920) {
      auto rail{*hull_rail};
      rail.points = {{0, 0}, {24, 0}, {24, 24}, {0, 24}};
      flat.origin = {0, 0};
      flat.polygon(rail);
      for(int y{0}; y < 12; ++y) {
        for(int x{0}; x < 12; ++x) {
          bool const painted{(rail.pattern[y / 3] & (1U << (x / 3))) != 0};
          check(flat.pixels[y * width + x] == (painted ? rail.colour : 255), "Tarantul mesh lost its three-pixel dots");
        }
      }
      rail.kind = flanker::drawing_kind::line;
      rail.closed = true;
      rail.points = {{6, 6}, {18, 6}, {18, 18}, {6, 18}};
      flat.clear(255);
      smooth.clear(255);
      smooth.origin = flat.origin;
      flat.draw(std::span{&rail, 1});
      renderer.draw(smooth, std::span{&rail, 1});
      auto const wire{smooth.rgba(data.palette)};
      for(int x{4}; x <= 8; ++x) {
        uint8_t const expected{x >= 5 && x <= 7 ? rail.colour : uint8_t{255}};
        auto const at{static_cast<size_t>(12 * width + x)};
        auto const &c{data.palette[expected]};
        check(flat.pixels[at] == expected && wire[at] == rgba(c.red, c.green, c.blue), "Tarantul outline failed to close at its scaled width");
      }
    }
  }
}

void check_demo_terrain(flanker::game_data &data, std::filesystem::path const &directory, flanker::opengl_scene &renderer) {
  data.select_terrain(true, true, flanker::demo_edition::dos);
  flanker::simulation::mission_runtime demo{data, flanker::load_dos_demo(directory), true};
  flanker::flight_view view{data};
  flanker::framebuffer frame{960, 527};
  frame.backend = &renderer;
  std::vector<uint32_t> pixels;
  auto const draw_tick{[&](int tick){
    while(demo.ticks() < tick) {
      for(int sub{0}; sub < 8; ++sub) {
        demo.step();
      }
      for(auto const &event : demo.take_events()) {
        view.event(event);
      }
    }
    view.draw(frame, demo);
    frame.rgba(view.palette(), pixels);
  }};
  auto const pixel{[&](int x, int y){
    return std::bit_cast<std::array<uint8_t, 4>>(pixels.at(static_cast<size_t>(y * frame.width + x)));
  }};

  draw_tick(187);
  check(view.selected() == flanker::flight_camera::outside, "DOS demo takeoff camera missing");
  for(auto const &[x, y] : {flanker::point2s{80, 260}, flanker::point2s{880, 326}}) {
    auto const colour{pixel(x, y)};
    check(colour[1] > colour[0] && colour[1] > colour[2], "smooth DOS demo takeoff lost the grass beside the runway");
  }

  // In the first bank, a hillside face crosses the near and side planes.
  // The lower-right sky stays clear on both sides of the old one-frame jump.
  for(int tick : {522, 523}) {
    draw_tick(tick);
    check(view.selected() == flanker::flight_camera::stores_chase, "DOS demo bank camera missing");
    for(int y{462}; y <= 490; y += 7) {
      for(int x{640}; x <= 720; x += 10) {
        auto const colour{pixel(x, y)};
        check(colour[2] > 170 && colour[2] > colour[1], "clipped hillside triangle crossed the sky");
      }
    }
  }
  // Sample the same patch while a vertex leaves the viewport, then while
  // the highest visible face drops out. Both used to change the whole slope.
  auto const check_slope{[&](int start, int end, int x, int y){
    draw_tick(start);
    auto const first{pixel(x, y)};
    check(first[1] > first[2] && first[2] > first[0], "hillside sample missed the terrain");
    for(int tick{start + 1}; tick <= end; ++tick) {
      draw_tick(tick);
      auto const next{pixel(x, y)};
      for(size_t channel{0}; channel < 3; ++channel) {
        check(std::abs(int{next[channel]} - first[channel]) <= 2, "hillside changed shade across adjacent frames");
      }
    }
  }};
  check_slope(531, 533, 140, 400);
  check_slope(625, 626, 26, 60);
}
}
int main(int argc, char const *const *argv) {
  using flanker::basis3s;
  using flanker::camera_transform;
  using flanker::cockpit_renderer;
  using flanker::decode_mission;
  using flanker::draw_command;
  using flanker::drawing_kind;
  using flanker::find_file;
  using flanker::flight_camera;
  using flanker::flight_view;
  using flanker::flight_view_probe;
  using flanker::format_error;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::lower_ascii;
  using flanker::narrow16;
  using flanker::normalise14;
  using flanker::opengl_scene;
  using flanker::perspective;
  using flanker::point2s;
  using flanker::read_file;
  using flanker::rgb;
  using flanker::rotate;
  using flanker::scene_backend;
  using flanker::shadow_layer;
  using flanker::vector3i;
  using flanker::vector3s;
  using flanker::view_context;
  using flanker::window;
  using flanker::world_renderer_probe;
  std::cout << std::unitbuf;
  try {
    window display{1};
    glfwSwapInterval(0);
    check_fullscreen_shortcut(display);
    opengl_scene renderer;
    check_matrix_restore(renderer);
    for(auto size : {std::array<int, 2>{640, 480}, std::array<int, 2>{128, 96}, std::array<int, 2>{640, 480}}) {
      framebuffer frame{size[0], size[1]};
      frame.origin = {narrow16(size[0] / 2), narrow16(size[1] / 2)};
      frame.scene_palette[1] = {10, 20, 30};
      frame.scene_palette[2] = {255, 0, 0};
      frame.scene_palette[3] = {0, 255, 0};
      frame.scene_palette[4] = {0, 0, 255};
      frame.scene_palette[5] = {255, 255, 255};
      frame.clear(1);
      frame.write(0, 5);
      frame.write(frame.pixels.size() - 1, 2);
      auto const before{frame.rgba(frame.scene_palette)};
      renderer.draw(frame, {});
      check(frame.rgba(frame.scene_palette) == before, "initial image transfer lost pixels or flipped rows");
      draw_command triangle;
      triangle.points = {{-30, -30}, {30, -30}, {0, 30}};
      triangle.colour = 2;
      triangle.shades = {2, 3, 4};
      renderer.draw(frame, std::span{&triangle, size_t{1}});
      auto pixels{frame.rgba(frame.scene_palette)};
      std::set<uint32_t> interpolated;
      for(int y{size[1] / 2 - 30}; y <= size[1] / 2 + 30; ++y) {
        for(int x{size[0] / 2 - 30}; x <= size[0] / 2 + 30; ++x) {
          interpolated.insert(pixels[static_cast<size_t>(y * size[0] + x)]);
        }
      }
      check(interpolated.size() > 500, "vertex colours were not interpolated");
      auto const middle{static_cast<size_t>(size[1] / 2 * size[0] + size[0] / 2)};
      auto const colour{std::bit_cast<std::array<uint8_t, 4>>(pixels[middle])};
      check(colour[0] > 20 && colour[1] > 20 && colour[2] > 20, "smooth triangle missing from centre");
      draw_command cover;
      cover.points = {{-5, -5}, {5, -5}, {5, 5}, {-5, 5}};
      cover.colour = 5;
      renderer.draw(frame, std::span{&cover, size_t{1}});
      check(frame.rgba(frame.scene_palette)[middle] == rgba(255, 255, 255), "painter ordering failed");
      cover.radial = true;
      cover.colour = 4;
      cover.points = {{-25, -25}, {25, -25}, {25, 25}, {-25, 25}};
      renderer.draw(frame, std::span{&cover, size_t{1}});
      auto const faded{std::bit_cast<std::array<uint8_t, 4>>(frame.rgba(frame.scene_palette)[middle])};
      check(faded[2] > 230 && faded[0] < 40, "plume centre did not blend over previous geometry");
      frame.write(middle, 2);
      check(frame.rgba(frame.scene_palette)[middle] == rgba(255, 0, 0), "indexed cockpit did not cover the scene");
      framebuffer copy{size[0], size[1]};
      copy.inherit_backend(frame);
      copy.copy_span(0, frame, 0, frame.pixels.size());
      check(copy.rgba(copy.scene_palette) == frame.rgba(frame.scene_palette), "mirror/TV copy lost true colours");
      if(frame.width == 640) {
        display.present(frame.rgba(frame.scene_palette));
      }
      check(glGetError() == GL_NO_ERROR, "renderer did not restore presentation state");
    }
    // A ground shadow submitted after a tank must leave its visible surfaces
    // alone, while still darkening the runway and surrounding ground.
    for(uint8_t mode : {uint8_t{0}, uint8_t{6}}) {
      framebuffer flat{128, 96};
      framebuffer smooth{128, 96};
      flat.clear(1);
      smooth.clear(1);
      for(size_t j{0}; j < 256; ++j) {
        flat.scene_palette[j] = {static_cast<uint8_t>(j), static_cast<uint8_t>(j), static_cast<uint8_t>(j)};
      }
      smooth.scene_palette = flat.scene_palette;
      draw_command ground;
      ground.points = {{-50, -35}, {50, -35}, {50, 35}, {-50, 35}};
      ground.colour = 60;
      ground.shadow = shadow_layer::receiver;
      draw_command tank;
      tank.points = {{-5, -5}, {5, -5}, {5, 5}, {-5, 5}};
      tank.colour = 220;
      tank.shadow = shadow_layer::occluder;
      draw_command shadow;
      shadow.points = {{-30, -20}, {30, -20}, {30, 20}, {-30, 20}};
      shadow.colour = 10;
      shadow.mode = mode;
      shadow.pattern.fill(255);
      shadow.shadow = shadow_layer::shadow;
      std::array commands{ground, tank, shadow};
      flat.draw(commands);
      renderer.draw(smooth, commands);
      for(auto const &[x, y, colour] : {std::array{64, 48, 220}, std::array{80, 48, 10}, std::array{105, 48, 60}}) {
        auto const at{static_cast<size_t>(y * 128 + x)};
        check(flat.pixels[at] == colour && smooth.rgba(smooth.scene_palette)[at] == rgba(static_cast<uint8_t>(colour), static_cast<uint8_t>(colour), static_cast<uint8_t>(colour)), "ground shadow painted over a tank or failed to reach the runway");
      }
      // Ground submitted later restores its eligibility to receive a shadow.
      commands = {tank, ground, shadow};
      flat.draw(commands);
      renderer.draw(smooth, commands);
      check(flat.pixels[48 * 128 + 64] == 10 && smooth.rgba(smooth.scene_palette)[48 * 128 + 64] == rgba(10, 10, 10), "nearer ground retained a hidden object's shadow mask");
    }
    // Odd-sized windows must use all physical pixels, including after resize.
    glfwSetWindowSize(display.get(), 1193, 677);
    int ww{0};
    int wh{0};
    int pw{0};
    int ph{0};
    double const resize_deadline{glfwGetTime() + 2};
    do {
      glfwWaitEventsTimeout(.01);
      glfwGetWindowSize(display.get(), &ww, &wh);
      glfwGetFramebufferSize(display.get(), &pw, &ph);
    } while((ww != 1193 || wh != 677 || pw == 640) && glfwGetTime() < resize_deadline);
    check(display.resolution() == point2s{static_cast<int16_t>(pw), static_cast<int16_t>(ph)} && pw != 640, "window resolution was quantised to the old scale");
    framebuffer resized{pw, ph};
    resized.clear(1);
    display.present(resized.rgba(resized.scene_palette), display.resolution());
    framebuffer fixed{1920, 1080};
    fixed.clear(1);
    display.present(fixed.rgba(fixed.scene_palette), {1920, 1080});
    double const fit{std::min(pw / 1920., ph / 1080.)};
    int const w{int(1920 * fit)};
    int const h{int(1080 * fit)};
    // UI point (72,132), through both the fixed render surface and window fit.
    double const x{((pw - w) / 2 + 402. * w / 1920) * ww / pw};
    double const y{((ph - h) / 2 + 297. * h / 1080) * wh / ph};
    glfwSetCursorPos(display.get(), x, y);
    glfwPollEvents();
    auto const pointer{display.pointer()};
    check(pointer && std::abs((*pointer)[0] - 72) <= 1 && std::abs((*pointer)[1] - 132) <= 1, "scaled menu pointer coordinates disagree with presentation");
    check(glGetError() == GL_NO_ERROR, "resized texture presentation failed");
    // Ground-detail batches may begin outside the viewport while later marks
    // remain visible. Smooth must use the same clipped sample as Flat.
    size_t ground_cases{0};
    auto const ground_case{[&](point2s size, point2s first, uint8_t background){
      int const w{size[0]};
      int const h{size[1]};
      int const ox{w / 2};
      int const oy{h / 2};
      framebuffer reference{w, h};
      framebuffer smooth{w, h};
      for(size_t i{0}; i < 256; ++i) {
        reference.scene_palette[i] = {static_cast<uint8_t>(i), static_cast<uint8_t>(255 - i), static_cast<uint8_t>(i * 71)};
      }
      smooth.scene_palette = reference.scene_palette;
      reference.clear(background);
      smooth.clear(background);
      draw_command marks;
      marks.kind = drawing_kind::ground_detail;
      marks.ground_bitmaps[1] = {3, 0, 3, 0, 1, 0, 1, 0, 1, 0, 0xe0, 0xa0, 0xe0};
      marks.ground_marks = {{0, first[0], first[1]}, {0, 0, 0},
        {1, narrow16(-ox), narrow16(-oy)}, {1, narrow16(w - ox - 1), narrow16(-oy)},
        {1, narrow16(-ox), narrow16(h - oy - 1)}, {1, narrow16(w - ox - 1), narrow16(h - oy - 1)}};
      reference.draw(std::span{&marks, size_t{1}});
      renderer.draw(smooth, std::span{&marks, size_t{1}});
      check(smooth.rgba(smooth.scene_palette) == reference.rgba(reference.scene_palette), "Smooth ground-detail edge pixels differ from Flat");
      ++ground_cases;
    }};
    // Exercise every sample direction/background at main-view and mirror sizes.
    // One 4K case retains the large-stride check without repeating full image
    // uploads, readbacks and RGBA comparisons for the entire matrix at 4K.
    for(auto size : {point2s{640, 480}, point2s{128, 96}}) {
      int const w{size[0]};
      int const h{size[1]};
      int const ox{w / 2};
      int const oy{h / 2};
      for(auto first : {point2s{narrow16(-ox - 1), 0}, point2s{narrow16(w - ox), 0},
                        point2s{0, narrow16(-oy - 1)}, point2s{0, narrow16(h - oy)},
                        point2s{narrow16(220 - ox), narrow16(-oy - 1)}, point2s{narrow16(226 - ox), narrow16(h - oy)}, point2s{0, 0}}) {
        for(uint8_t background : {uint8_t{8}, uint8_t{220}, uint8_t{226}}) {
          ground_case(size, first, background);
        }
      }
    }
    ground_case({3840, 2160}, {-1921, 0}, 226);
    std::cout << ground_cases << " ground-detail edge cases match Flat rendering\n";
    if(argc > 1) {
      auto const directory{std::filesystem::path{argv[1]}};
      game_data data{directory};
      check_mirror_crop(data, renderer);
      check_effect_strokes(data, renderer);
      check_tarantul_railings(data, renderer);
      check_demo_terrain(data, directory, renderer);
      data.select_terrain(false, true);
      std::filesystem::path missions;
      for(auto const &entry : std::filesystem::directory_iterator{directory}) {
        if(entry.is_directory() && lower_ascii(entry.path().filename().string()) == "mission") {
          missions = entry.path();
          break;
        }
      }
      if(missions.empty()) {
        throw format_error{"missing mission directory"};
      }
      // Use contrasting palettes to check the smooth sky/sea boundary against
      // independent camera rays, including tower height and a banked 4K view.
      world_renderer horizon_world{data};
      size_t sea_samples{0};
      // Cover both bank directions and altitudes at native size. One banked
      // 4K frame checks the expanded physical viewport without multiplying the
      // expensive full-buffer conversion and readback across the whole matrix.
      struct horizon_case {
        point2s size;
        int metres;
        int bank;
      };
      std::array<horizon_case, 5> const horizons{{
        {{640, 480}, 20, -600}, {{640, 480}, 20, 600},
        {{640, 480}, 2500, -600}, {{640, 480}, 2500, 600},
        {{3840, 2160}, 2500, 600},
      }};
      for(auto const &[size, metres, bank] : horizons) {
        view_context horizon;
        perspective(horizon, size, 90.);
        horizon.smooth = true;
        basis3s basis{{{0, 0, 16384}, {0, -16384, 0}, {16384, 0, 0}}};
        rotate(basis, 2, bank, data.trigonometry);
        camera_transform(horizon, {0, metres * 32, 0}, basis, {0, 16384, 0});
        framebuffer ocean{size[0], size[1]};
        ocean.clear(0);
        for(size_t j{0}; j < 256; ++j) {
          ocean.scene_palette[j] = j >= 173 ? rgb{0, 0, 255} : rgb{255, 0, 0};
        }
        renderer.draw(ocean, world_renderer_probe::sky(horizon_world, horizon));
        auto const pixels{ocean.rgba(ocean.scene_palette)};
        for(int y{4}; y < size[1] - 4; y += 11) {
          for(int x{4}; x < size[0] - 4; x += 19) {
            double const rx{double(x - ocean.origin[0]) * horizon.frustum[0] / (double(size[0]) / 2 * horizon.frustum[2])};
            double const ry{double(y - ocean.origin[1]) * horizon.frustum[1] / (double(size[1]) / 2 * horizon.frustum[2])};
            double const world_y{rx * basis[0][1] + ry * basis[1][1] + basis[2][1]};
            if(std::abs(world_y) < 128) {
              continue;
            }
            check(pixels[static_cast<size_t>(y * size[0] + x)] == (world_y < 0 ? rgba(0, 0, 255) : rgba(255, 0, 0)), "smooth sea horizon is detached from the terrain plane");
            ++sea_samples;
          }
        }
      }
      std::cout << sea_samples << " smooth sky/sea ray samples passed\n";
      // This airfield angle exposes a ground shadow over the fuel tanks. Render
      // the same commands with and without receiver masking to exercise the
      // classification of actual runway polygons and child model surfaces.
      struct shadow_capture final : scene_backend {
        opengl_scene &renderer;
        framebuffer before;
        framebuffer after;
        size_t receivers{0};
        size_t occluders{0};
        size_t shadows{0};
        explicit shadow_capture(opengl_scene &r) : renderer{r} {}
        void draw(framebuffer &target, std::span<draw_command const> commands) override {
          before = target;
          before.backend = nullptr;
          std::vector<draw_command> original{commands.begin(), commands.end()};
          for(auto &c : original) {
            receivers += c.shadow == shadow_layer::receiver;
            occluders += c.shadow == shadow_layer::occluder;
            shadows += c.shadow == shadow_layer::shadow;
            c.shadow = shadow_layer::none;
          }
          renderer.draw(before, original);
          renderer.draw(target, commands);
          after = target;
          after.backend = nullptr;
        }
      } shadow_scene{renderer};
      flanker::simulation::mission_runtime takeoff{data, decode_mission(read_file(find_file(missions, "t_ftoff.mis")))};
      flight_view airfield{data};
      airfield.select(flight_camera::outside);
      framebuffer airport_frame{1280, 960};
      airport_frame.backend = &shadow_scene;
      airfield.draw(airport_frame, takeoff);
      auto &orbit_camera{flight_view_probe::state(airfield)};
      orbit_camera.put<int16_t>(0x484dcc, 512);
      size_t corrected{0};
      auto subject{takeoff.telemetry()};
      flanker::flight::airports airports{data.image};
      auto const *airport{airports.find(0x463488)};
      check(airport != nullptr, "missing shadow regression airfield");
      subject.position = airport->centre;
      orbit_camera.put<int16_t>(0x484dd0, 1000);
      orbit_camera.put<int16_t>(0x484dce, 2048);
      orbit_camera.outside_key(0x484dc0, 0);
      airfield.draw(airport_frame, subject, 0);
      auto old_pixels{shadow_scene.before.rgba(airfield.palette())};
      auto new_pixels{shadow_scene.after.rgba(airfield.palette())};
      for(size_t i{0}; i < new_pixels.size(); ++i) {
        auto const rgb{std::bit_cast<std::array<uint8_t, 4>>(new_pixels[i])};
        corrected += old_pixels[i] != new_pixels[i] && rgb[0] > 160 && rgb[1] > 160 && rgb[2] > 160;
      }
      check(shadow_scene.receivers && shadow_scene.occluders && shadow_scene.shadows, "airfield did not classify runway, solid models and shadows");
      check(corrected > 0, "airfield capture did not exercise a shadow overlapping solid scenery");
      if(argc > 2) {
        std::filesystem::create_directories(argv[2]);
        shadow_scene.before.save_ppm(std::filesystem::path{argv[2]} / "shadow-before.ppm", airfield.palette());
        shadow_scene.after.save_ppm(std::filesystem::path{argv[2]} / "shadow-after.ppm", airfield.palette());
      }
      std::cout << corrected << " airfield pixels protected from overlapping ground shadows\n";
      flanker::simulation::mission_runtime run{data, decode_mission(read_file(find_file(missions, "t_freef.mis")))};
      for(int j{0}; j < 256; ++j) {
        run.step();
      }
      run.take_events();
      struct observed_scene final : scene_backend {
        opengl_scene &renderer;
        size_t subviews{0};
        size_t clipped_ground_batches{0};
        explicit observed_scene(opengl_scene &renderer) : renderer{renderer} {}
        void draw(framebuffer &frame, std::span<draw_command const> commands) override {
          if(frame.width < 640) {
            ++subviews;
          }
          for(auto const &c : commands) {
            if(!c.ground_marks.empty()) {
              auto const first{c.ground_marks.front()};
              int const x{first[1] + frame.origin[0]};
              int const y{first[2] + frame.origin[1]};
              if(x < 0 || x >= frame.width || y < 0 || y >= frame.height) {
                ++clipped_ground_batches;
              }
            }
          }
          renderer.draw(frame, commands);
        }
      } backend{renderer};
      framebuffer frame;
      frame.backend = &backend;
      frame.scene_palette = data.palette;
      flight_view flight{data};
      auto &e{run.presentation_state()};
      e.put<uint8_t>(0x4645d0, 3);
      for(auto camera : {flight_camera::cockpit, flight_camera::outside, flight_camera::chase, flight_camera::tower, flight_camera::tactical_map, flight_camera::cockpit}) {
        flight.select(camera);
        flight.draw(frame, run);
        display.present(frame.rgba(flight.palette()));
      }
      cockpit_renderer cockpit{data};
      auto const p{run.telemetry()};
      auto scene{run.scene()};
      for(int mode{0}; mode < 6; ++mode) {
        e.put(0x481d2c, mode);
        if(mode == 3) {
          e.put<uint16_t>(0x481b80, 16);
          e.put<int8_t>(0x481c55, 3);
          e.put<int8_t>(0x481c54, 0);
          vector3i const target{p.position[0] + p.basis[0][0] * 8, 0, p.position[2] + p.basis[0][2] * 8};
          e.set_vector(0x481c42, target);
          e.set_vector(0x481c20, target);
          e.put<int16_t>(0x481c1e, 1);
          e.put<int16_t>(0x481c1c, 0);
          e.put(0x481c38, 1);
          e.set_vector(0x481be2, normalise14(vector3s{p.basis[0][0], -8000, p.basis[0][2]}).first);
        }
        for(int head : {64, -240}) {
          cockpit.draw(frame, p, e.get(0x462b70), 0, head, &e, &scene);
          display.present(frame.rgba(flight.palette()));
        }
      }
      // A paused aircraft near the airfield: orbit with keypad 4 and 6 while
      // keeping simulation time fixed, as in the reported flight crash.
      auto orbit{p};
      orbit.position = {-78400, 1024, -38400};
      flight_view orbit_view{data};
      orbit_view.select(flight_camera::outside);
      auto const clipped_before{backend.clipped_ground_batches};
      // The offending pose is eleven left steps from the initial outside view.
      // Render it, then a right step, rather than drawing all 64 intermediate
      // frames of the original interactive reproduction.
      for(int step{0}; step < 11; ++step) {
        orbit_view.key(0x4b, 0x3c);
      }
      orbit_view.draw(frame, orbit, 0);
      check(backend.clipped_ground_batches > clipped_before, "camera orbit did not exercise off-screen ground sampling");
      orbit_view.key(0x4d, 0x3c);
      orbit_view.draw(frame, orbit, 0);
      std::cout << "2 paused orbit views passed with " << backend.clipped_ground_batches - clipped_before << " clipped ground samples\n";
      check(backend.subviews > 3, "mirror and TV scenes were not rendered");
      std::cout << "18 integrated views, " << backend.subviews << " mirror/TV scene calls passed\n";
    }
    std::cout << "OpenGL scene: image transfer, smooth colours, painter order, indexed overlays, subviews and presentation passed\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
