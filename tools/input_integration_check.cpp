#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "platform/window.h"
#include "render/flight_view.h"
#include "render/instruments/overlays.h"

namespace {
void check(bool const pass, char const *const message) {
  if(!pass) {
    throw std::runtime_error{message};
  }
}
void key(flanker::simulation::mission_runtime &run, int const host_key, bool const release = false) {
  auto const code{flanker::flight_key_code(host_key)};
  check(code.has_value(), "missing host key mapping");
  run.key(*code | (release ? 128U : 0U));
}
void toggle(flanker::simulation::mission_runtime &run) {
  key(run, GLFW_KEY_LEFT_CONTROL);
  key(run, GLFW_KEY_J);
  key(run, GLFW_KEY_J, true);
  key(run, GLFW_KEY_LEFT_CONTROL, true);
}
} // anonymous namespace

int main(int argc, char **argv) {
  using flanker::decode_mission;
  using flanker::flight_camera;
  using flanker::flight_key_code;
  using flanker::flight_view;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::read_file;
  try {
    if(argc != 2 && argc != 3) {
      throw std::invalid_argument{"usage: flanker_input_integration_check ASSETS [CAPTURE.ppm]"};
    }
    game_data const data{argv[1]};
    auto const scenario{decode_mission(read_file(std::filesystem::path{argv[1]} / "mission/t_freef.mis"))};
    // Native Windows 0x4041d0 translates extended 0x14b/0x14d to 0x6b/0x6d.
    check(flight_key_code(GLFW_KEY_LEFT) == 0x6b && flight_key_code(GLFW_KEY_RIGHT) == 0x6d, "desktop left/right codes reversed");
    for(auto const &[host_key, sign] : {std::pair{GLFW_KEY_LEFT, 1}, std::pair{GLFW_KEY_RIGHT, -1}}) {
      flanker::simulation::mission_runtime run{data, scenario};
      key(run, host_key);
      for(int i{0}; i < 128; ++i) {
        run.step();
      }
      check(sign * run.input.roll > 0, "host arrow did not reach the correct roll control");
      check(sign * run.world().get<int16_t>(0x481b72) > 0, "mixed aircraft roll control reversed");
      check(sign * run.telemetry().bank < -100, "aircraft did not bank in the commanded direction");
      flanker::flight::controls stick;
      flanker::flight::joystick_sample sample;
      sample.axes[0] = static_cast<int16_t>(-sign * 16384);
      stick.update_joystick({}, sample);
      check(stick.roll * run.input.roll > 0, "keyboard roll disagrees with the same joystick direction");
      std::cout << (sign > 0 ? "left" : "right") << " arrow: control " << run.input.roll << ", bank " << run.telemetry().bank << '\n';
      key(run, host_key, true);
      for(int i{0}; i < 8; ++i) {
        run.step();
      }
      check(run.input.roll == run.input.trim_roll, "arrow release left roll held");
    }
    flanker::simulation::mission_runtime run{data, scenario};
    for(int i{0}; i < 128; ++i) {
      run.step();
    }
    // The comma key sets the same look-left bit as the joystick hat.
    key(run, GLFW_KEY_COMMA);
    for(int i{0}; i < 8; ++i) {
      run.step();
    }
    key(run, GLFW_KEY_COMMA, true);
    check(run.world().get<int16_t>(0x4631a0) == -320, "hat input did not turn the cockpit view left");
    key(run, GLFW_KEY_KP_5);
    key(run, GLFW_KEY_KP_5, true);
    flight_view view{data};
    framebuffer frame;
    check(flanker::instruments::control_position(run.world()).empty(), "control display enabled by default");
    toggle(run);
    check(flanker::instruments::control_position(run.world()).size() == 5, "Ctrl+J did not enable the original overlay");
    for(auto const camera : {flight_camera::cockpit, flight_camera::outside, flight_camera::chase}) {
      view.select(camera);
      view.draw(frame, run);
      check(frame.pixels[254 * 640 + 520] == 10 && frame.pixels[234 * 640 + 540] == 10, "control display missing from rendered flight view");
      if(argc == 3 && camera == flight_camera::cockpit) {
        frame.save_ppm(argv[2], view.palette());
      }
    }
    // The display follows final mixed controls, independently of the input device.
    auto &state{run.presentation_state()};
    state.put<int16_t>(0x481b72, 4096);
    state.put<int16_t>(0x481b70, -4096);
    state.put<int16_t>(0x481b74, -4096);
    auto commands{flanker::instruments::control_position(state)};
    check(commands.at(3).points.at(0) == flanker::instruments::point{200, 56}, "stick marker did not follow mixed roll/pitch");
    check(commands.at(4).points.at(0) == flanker::instruments::point{240, 59}, "rudder marker did not follow mixed control");
    state.put<uint32_t>(0x47baac, state.get<uint32_t>(0x47baac) | 64U);
    check(flanker::instruments::control_position(state).empty(), "special-view overlay suppression ignored");
    state.put<uint32_t>(0x47baac, state.get<uint32_t>(0x47baac) & ~64U);
    toggle(run);
    check(flanker::instruments::control_position(run.world()).empty(), "second Ctrl+J did not hide the overlay");
    std::cout << "Host arrow press/release, roll direction, Ctrl+J toggles, mixed controls and rendered overlay passed\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
