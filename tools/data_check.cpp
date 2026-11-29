#include <cstdlib>
#include <iostream>
#include "render/models.h"
#include "render/raster.h"
#include "resources/validation.h"
#include "simulation/detail/presentation.h"

namespace {
auto model_frame(flanker::game_data const &data, std::string const &name, uint32_t const tick, bool const parked = false, std::span<int16_t const> parameters = {}) {
  flanker::model_renderer renderer{data, {}};
  flanker::model_transform pose;
  flanker::rotate(pose.basis, 0, 1500, data.trigonometry);
  flanker::rotate(pose.basis, 1, 2100, data.trigonometry);
  pose.position[2] = data.models.at(name).nodes.at(0).radius * 2;
  if(parked) {
    flanker::simulation::detail::animate_parameters(renderer.globals, tick);
    renderer.draw(name, pose, parameters, 0, true);
  } else {
    renderer.draw_preview(name, pose, tick);
  }
  flanker::framebuffer frame;
  frame.draw(renderer.commands);
  return frame.pixels;
}

void check_f15_fuselage_stores(flanker::game_data const &data) {
  flanker::view_context view;
  flanker::set_projection(view, {960, 540}, {11008, 6192, 16384});
  // Remove one store at a time. Each should be visible just above the tail
  // and completely covered when looking down through the airframe.
  for(int yaw : {-546, 546}) {                 // 12 degrees either side of the tail
    for(int elevation : {46, 3641}) {          // 1 and 80 degrees above the aircraft
      flanker::model_transform pose;
      pose.basis = {{{0, 0, 16384}, {0, -16384, 0}, {16384, 0, 0}}};
      flanker::rotate(pose.basis, 2, elevation, data.trigonometry);
      flanker::rotate(pose.basis, 1, yaw, data.trigonometry);
      pose.position[2] = 1280;
      std::array<int16_t, 28> loadout{};
      std::fill_n(loadout.begin() + 18, 4, 5); // Four fuselage AIM-120s
      auto const render{[&]{
        flanker::model_renderer renderer{data, view};
        renderer.draw("f15", pose, loadout, 0, true);
        flanker::framebuffer frame{960, 540};
        frame.draw(renderer.commands);
        return frame.pixels;
      }};
      auto const loaded{render()};
      for(size_t slot{18}; slot < 22; ++slot) {
        loadout[slot] = 0;
        bool const visible{render() != loaded};
        if(visible != (elevation == 46)) {
          throw flanker::format_error{"unexpected visibility for F-15 fuselage store " + std::to_string(slot - 17)
            + " at yaw " + std::to_string(yaw) + ", elevation " + std::to_string(elevation)};
        }
        loadout[slot] = 5;
      }
    }
  }
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_data_check ASSETS"};
    }
    flanker::game_data const data{argv[1]};
    check_f15_fuselage_stores(data);
    for(std::string const name : {"rls", "rls1", "tu95", "tu95c", "tu142"}) {
      if(model_frame(data, name, 0) == model_frame(data, name, 12)) {
        throw flanker::format_error{name + " has no visible motion"};
      }
    }
    if(model_frame(data, "tu95", 0, true) != model_frame(data, "tu95", 12, true)) {
      throw flanker::format_error{"parked Tu-95 propellers moved"};
    }
    if(model_frame(data, "rls", 0) != model_frame(data, "rls", 48)) {
      throw flanker::format_error{"rls dish did not return after three seconds"};
    }
    // GENERAL6's live Udaloy supplies 55 words. Its two extra radar fittings read 58 and 59.
    std::array<int16_t, 60> udaloy{};
    udaloy[43] = 4096;
    auto const neutral{model_frame(data, "bpk", 0, true, udaloy)};
    if(model_frame(data, "bpk", 0, true, std::span{udaloy}.first(55)) != neutral) {
      throw flanker::format_error{"short Udaloy pose changed the neutral radar fittings"};
    }
    udaloy[58] = 2048;
    udaloy[59] = 1024;
    if(model_frame(data, "bpk", 0, true, udaloy) == neutral) {
      throw flanker::format_error{"Udaloy radar fittings ignored explicit pose angles"};
    }
    std::cout << flanker::validate_resources(data, argv[1]) << '\n';
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
