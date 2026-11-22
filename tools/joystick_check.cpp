#include <cstdlib>
#include <iostream>
#include "flight/input.h"
#include "io/binary.h"

int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::format_error;
  using flanker::read_file;
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_joystick_check FIXTURE"};
    }
    auto const file{read_file(argv[1])};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "JOY1") {
      throw format_error{"not a JOY1 fixture"};
    }
    size_t count{0};
    while(r.remaining()) {
      flanker::flight::controls c;
      std::array<int16_t *, 11> fields{&c.pitch, &c.roll, &c.rudder, &c.throttle, &c.trim_roll, &c.trim_pitch, &c.trim_rudder, &c.left_throttle, &c.right_throttle, &c.pitch_step, &c.pitch_acceleration};
      for(auto *p : fields) {
        *p = r.read<int16_t>();
      }
      c.held = r.read<uint8_t>();
      c.trim_held = r.read<uint8_t>();
      flanker::flight::joystick_profile profile;
      auto const flags{r.read<uint8_t>()};
      profile.rudder = flags & 4;
      profile.throttle = flags & 8;
      for(auto &row : profile.calibration) {
        for(auto &v : row) {
          v = r.read<int16_t>();
        }
      }
      profile.throttle_curve.resize(r.read<uint8_t>());
      for(auto &row : profile.throttle_curve) {
        for(auto &v : row) {
          v = r.read<int16_t>();
        }
      }
      flanker::flight::joystick_sample sample;
      for(auto &v : sample.axes) {
        v = r.read<int16_t>();
      }
      auto const held{r.read<uint16_t>()};
      auto const previous{r.read<uint16_t>()};
      sample.buttons = r.read<uint16_t>();
      c.update_joystick(profile, sample);
      for(auto const *p : fields) {
        if(*p != r.read<int16_t>()) {
          throw format_error{"joystick control mismatch in case " + std::to_string(count)};
        }
      }
      if(flanker::flight::merge_joystick_buttons(held, previous, sample.buttons) != r.read<uint16_t>()) {
        throw format_error{"joystick button mismatch"};
      }
      ++count;
    }
    std::cout << count << " native joystick, trim, throttle and button cases matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
