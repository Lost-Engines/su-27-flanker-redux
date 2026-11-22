#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include "math/attitude.h"
#include "render/animation.h"
#include "render/lighting.h"
#include "render/world.h"

int main(int const argc, char const *const *const argv) {
  if(argc < 8 || argc > 17) {
    std::cerr << "usage: flanker_render_world ASSETS X Y Z PITCH ROLL OUTPUT.ppm [--sky] [--ground] [--environment CASE] [--sun] [--actors] [--flight]\n";
    return 2;
  }
  try {
    flanker::game_data const data{argv[1]};
    flanker::vector3i position{std::stoi(argv[2]), std::stoi(argv[3]), std::stoi(argv[4])};
    flanker::basis3s basis{{{0, 0, 16384}, {0, -16384, 0}, {16384, 0, 0}}};
    flanker::rotate(basis, 0, std::stoi(argv[5]), data.trigonometry);
    flanker::rotate(basis, 2, std::stoi(argv[6]), data.trigonometry);
    flanker::view_context view;
    bool sky{false};
    int environment{-1};
    bool sun{false};
    bool with_actors{false};
    for(int i{8}; i < argc; ++i) {
      sky |= std::string{argv[i]} == "--sky" || std::string{argv[i]} == "--ground";
      if(std::string{argv[i]} == "--flight") {
        flanker::set_projection(view, {640, 480}, {10000, 7500, 17320});
      }
      if(std::string{argv[i]} == "--ground") {
        view.flags |= 0x200;
      }
      if(std::string{argv[i]} == "--environment" && i + 1 < argc) {
        environment = std::stoi(argv[++i]);
        sky = true;
      }
      if(std::string{argv[i]} == "--sun") {
        sun = true;
      }
      if(std::string{argv[i]} == "--actors") {
        with_actors = true;
        sun = true;
      }
    }
    flanker::world_renderer renderer{data};
    flanker::vector3s light{4000, 14000, -6000};
    auto palette{data.palette};
    if(environment >= 0) {
      flanker::time_lighting clock{data};
      flanker::lighting_state lighting;
      auto const raw{data.image.read(0x47e380, 708)};
      std::copy(raw.begin(), raw.end(), lighting.palette.begin());
      std::array<int32_t, 6> const times{13 * 3600, 5 * 3600, 21 * 3600 + 15 * 60, 0, 9 * 3600, 23 * 3600};
      clock.update(lighting, times.at(static_cast<size_t>(environment)) * 16);
      view.flags = static_cast<uint16_t>(0x3200 | lighting.view_flags);
      view.ambient = lighting.ambient;
      view.diffuse = lighting.diffuse;
      light = lighting.direction;
      palette = flanker::display_palette(lighting.palette);
      renderer.parameters.fill(0);
      renderer.parameters[0] = lighting.night_colour;
      renderer.parameters[5] = lighting.first_glow;
      renderer.parameters[6] = lighting.second_glow;
      renderer.clouds.create(1, 64000, static_cast<uint32_t>(271548 + environment));
      renderer.sun_enabled = sun;
      renderer.sun_strength = lighting.sun_strength;
    }
    if(with_actors && environment == 4) {
      position[1] = 96000;
      auto const right{flanker::normalise14(flanker::cross14({0, -16384, 0}, light)).first};
      basis = {right, flanker::normalise14(flanker::cross14(light, right)).first, light};
    }
    auto const camera{flanker::camera_transform(view, position, basis, light)};
    std::vector<flanker::actor_view> actors;
    std::vector<flanker::smoke_trail> trails;
    std::array<flanker::aircraft_appearance, 5> appearances;
    flanker::model_animation const animation{data};
    if(with_actors) {
      if(environment < 0) {
        throw std::invalid_argument{"--actors requires --environment CASE"};
      }
      std::array<std::string, 5> const names{"su27", "mig29", "f16", "f15", "tu22"};
      for(size_t j{0}; j < 5; ++j) {
        flanker::actor_view a;
        for(auto const &[id, name] : data.registry) {
          if(name == names[j]) {
            a.model = id;
            break;
          }
        }
        a.flags = 0x10008;
        int const k{static_cast<int>(j)};
        flanker::rotate(a.pose.basis, 0, environment * 300 + k * 160, data.trigonometry);
        flanker::rotate(a.pose.basis, 1, environment * 500 + k * 300, data.trigonometry);
        flanker::vector3i const displacement{(k - 2) * 1700, 400 - k * 500, 7000 + k * 3000};
        a.pose.position = position;
        flanker::translate(basis, a.pose.position, displacement);
        auto &appearance{appearances[j]};
        appearance.side = static_cast<uint8_t>(j % 2);
        appearance.speed = 200;
        appearance.actuators.tick = environment * 16;
        appearance.actuators.desired = j % 2 ? 8 : 1;
        appearance.actuators.values[0] = j % 2 ? 0 : animation.limits[0];
        appearance.actuators.values[1] = flanker::narrow16(k * 4);
        appearance.angular_rates[0] = flanker::narrow16((k - 2) * 8);
        appearance.alpha = flanker::narrow16(k * 32);
        appearance.mach = flanker::narrow16(environment * 200);
        a.compose = [&, j](flanker::model_transform &transform, std::vector<int16_t> &parameters){
          flanker::shape_pose pose;
          pose.transform = transform;
          animation.ai(appearances[j], pose, environment * 16);
          transform = pose.transform;
          parameters.assign(pose.parameters.begin(), pose.parameters.begin() + pose.count);
        };
        actors.push_back(std::move(a));
      }
      for(size_t j : {size_t{0}, size_t{2}}) {
        flanker::smoke_trail trail;
        trail.position = actors[j].pose.position;
        trail.active = 1;
        trail.last = 25;
        trail.age = 12;
        trail.width_shift = 3;
        trail.material = 12;
        for(int k{0}; k < 40; ++k) {
          trail.history[static_cast<size_t>(k)] = {flanker::narrow16(-k * 80), flanker::narrow16(k * k / 5), flanker::narrow16(k * 8)};
        }
        trails.push_back(trail);
      }
    }
    flanker::framebuffer frame;
    frame.clear(8);
    renderer.draw(view, camera, frame, sky, actors, trails);
    std::filesystem::path output{argv[7]};
    frame.save_ppm(output, palette);
    output.replace_extension("raw");
    frame.save_indices(output);
    std::cout << renderer.queued_count << " queue records, " << renderer.command_count << " drawing commands\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
