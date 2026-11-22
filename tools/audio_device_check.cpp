#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include "platform/audio_output.h"

int main(int argc, char **argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_audio_device_check ASSETS MISSION"};
    }
    flanker::game_data data{argv[1]};
    flanker::simulation::mission_runtime mission{data, flanker::decode_mission(flanker::read_file(argv[2]))};
    flanker::audio_output output{data, true, 2};
    using event = flanker::simulation::runtime_event;
    std::array<event, 1> const start{{{event::kind::sound_start}}};
    std::array<event, 1> const cycle{{{event::kind::settings}}};
    auto check{[&](int mode){
      if(output.options() != mode || (mission.world().get<uint32_t>(0x462cc0) & 3) != (mode == 0 ? 3U : mode == 1 ? 1U : 0U)) {
        throw std::runtime_error{"sound options changed unexpectedly"};
      }
    }};
    output.update(mission, start, false);
    check(2);
    for(int mode{0}; mode < 3; ++mode) {
      output.options(mode);
      output.update(mission, start, false);
      check(mode);
      output.update(mission, cycle, false);
      check((mode + 1) % 3);
      output.update(mission, start, false);
      check((mode + 1) % 3);
    }
    output.options(0);
    for(int frame{0}; frame < 24; ++frame) {
      for(int j{0}; j < 8; ++j) {
        mission.step();
      }
      if(frame == 3) {
        mission.key(0x22);
      }                                    // Gear sound request and delayed voice.
      auto const events{mission.take_events()};
      output.update(mission, events, false);
      std::this_thread::sleep_for(std::chrono::milliseconds{25});
    }
    if(output.mixed_blocks() < 2) {
      throw std::runtime_error{"null device did not consume sound blocks"};
    }
    std::cout << output.mixed_blocks() << " original-size blocks mixed through the null playback device; saved sound modes survived startup and cycling\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
