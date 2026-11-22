#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "resources/recording.h"
#include "simulation/mission_runtime.h"

namespace {
uint64_t fingerprint(flanker::simulation::mission_runtime const &run) {
  auto const &e{run.world()};
  uint64_t value{14695981039346656037ULL};
  auto const add{[&](std::span<uint8_t const> b){
    for(auto v : b) {
      value = (value ^ v) * 1099511628211ULL;
    }
  }};
  for(auto const &[p, n] : std::array<std::array<uint32_t, 2>, 8>{{{0x462b70, 4}, {0x463818, 0x508}, {0x4645dc, 36}, {0x4654e8, 2}, {0x465760, 12}, {0x464450, 4}, {0x481b58, 0x58c}, {0x482450, 0x408}}}) {
    auto bytes{e.read_bytes(p, n)};
    // Native replay bypasses trim accumulation (0x438475) and stores only final
    // control axes. Its trim-neutral lamp can differ from the live flight.
    if(p == 0x463818) {
      bytes[8] &= uint8_t{0xfd};
    }
    add(bytes);
  }
  for(auto const &[p, b] : e.blocks) {
    if(p >= 0x20000000) {
      add(b);
    }
  }
  return value;
}
} // anonymous namespace
int main(int argc, char **argv) {
  using flanker::decode_mission;
  using flanker::decode_recording;
  using flanker::encode_mission;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::narrow16;
  using flanker::read_file;
  try {
    if(argc < 3 || argc > 5) {
      throw std::invalid_argument{"usage: flanker_replay_check ASSETS MISSION [TICKS] [--joystick]"};
    }
    bool const joystick{argc == 5 && std::string{argv[4]} == "--joystick"};
    auto const file{read_file(argv[2])};
    auto scenario{decode_mission(file)};
    if(encode_mission(scenario) != file) {
      throw format_error{"mission codec differs"};
    }
    game_data data{argv[1], !scenario.recording.empty() && scenario.format == "FM10"};
    if(!scenario.recording.empty()) {
      auto const end{decode_recording(scenario.recording).end_tick};
      flanker::simulation::mission_runtime run{data, scenario, true};
      uint32_t const checks{argc > 3 ? std::min(end + 1, static_cast<uint32_t>(std::stoul(argv[3]))) : end + 1};
      for(uint32_t tick{0}; tick < checks; ++tick) {
        for(int j{0}; j < 8; ++j) {
          run.step();
        }
        run.take_events();
      }
      if(checks > end) {
        if(!run.replay_finished() || run.ticks() != static_cast<int32_t>(end)) {
          throw format_error{"recording did not stop at its final tick"};
        }
      } else if(run.replay_finished() || run.ticks() != static_cast<int32_t>(checks)) {
        throw format_error{"recording stopped before the requested tick"};
      }
      std::cout << "Recording checked " << run.ticks() << '/' << end << " ticks, " << run.debrief().events.size() << " events; player present: " << run.player_present() << '\n';
    } else {
      uint32_t const ticks{argc > 3 ? static_cast<uint32_t>(std::stoul(argv[3])) : 1600U};
      flanker::simulation::mission_runtime live{data, scenario};
      std::vector<uint64_t> hashes;
      std::vector<bool> trim_lamps;
      if(live.speed() != 1) {
        throw format_error{"new flight did not start at normal speed"};
      }
      for(uint32_t tick{0}; tick < ticks; ++tick) {
        if(joystick) {
          flanker::flight::joystick_profile profile;
          profile.rudder = profile.throttle = true;
          flanker::flight::joystick_sample sample;
          sample.axes = {narrow16(static_cast<int32_t>(tick % 80) * 200 - 8000), narrow16(static_cast<int32_t>(tick % 120) * 160 - 9600), narrow16(static_cast<int32_t>(tick % 40) * 300 - 6000), narrow16(static_cast<int32_t>(tick % 200) * 120 - 12000)};
          sample.buttons = tick % 120 < 8 ? 1 : tick % 80 < 4 ? 16 : 0;
          live.joystick(tick >= 260 && tick < 280 ? std::nullopt : std::optional{sample}, profile);
        }
        if(tick == 8) {
          live.key(0x69);
        }
        if(tick == 16) {
          live.key(0x68);
        }
        if(tick == 24) {
          live.key(0xe8);
        }
        if(tick == 32) {
          live.key(0x6b);
        }
        if(tick == 40) {
          live.key(0xeb);
        }
        if(tick == 48) {
          live.key(0x1e);
        }
        if(tick == 80) {
          live.key(0x17);
        }
        if(tick == 96 || tick == 128) {
          live.key(0x14);
        }
        if(tick == 144) {
          live.key(3);
        }
        if(tick == 150) {
          live.key(0x0f);
        }
        if(tick == 151) {
          live.key(0x8f);
        }
        if(tick == 160) {
          live.key(0x39);
        }
        if(tick == 180) {
          live.key(0xb9);
        }
        if(tick == 200) {
          live.key(0x10);
        }
        if(tick == 240) {
          live.key(0x1d);
          live.key(0x10);
          live.release_keys();
          live.resume();
        }
        if(tick == 260) {
          live.key(0x6b);
        }
        if(tick == 265) {
          live.release_keys();
        }
        if(tick == 280) {
          live.key(0x1d);
          live.key(0x33);
        }
        if(tick == 290) {
          live.release_keys();
        }
        if(tick == 310) {
          live.key(0x36);
        }
        if(tick == 312) {
          live.release_keys();
        }
        for(int j{0}; j < 8; ++j) {
          live.step();
        }
        live.take_events();
        hashes.push_back(fingerprint(live));
        trim_lamps.push_back((live.world().get<uint8_t>(0x463820) & 2) != 0);
      }
      auto const encoded{encode_mission(live.recorded_mission())};
      auto const recording{decode_mission(encoded)};
      flanker::simulation::mission_runtime replay{data, recording, true};
      size_t trim_lamp_differences{0};
      for(uint32_t tick{0}; tick < ticks; ++tick) {
        for(int j{0}; j < 8; ++j) {
          replay.step();
        }
        replay.take_events();
        if(fingerprint(replay) != hashes[tick]) {
          throw format_error{"recorded flight diverged at tick " + std::to_string(tick)};
        }
        if(((replay.world().get<uint8_t>(0x463820) & 2) != 0) != trim_lamps[tick]) {
          ++trim_lamp_differences;
        }
      }
      if(replay.debrief().events != live.debrief().events) {
        throw format_error{"recorded debrief differs"};
      }
      replay.step();
      if(!replay.replay_finished()) {
        throw format_error{"recording missing its final delay"};
      }
      std::cout << ticks << " live/replayed ticks matched all actor bytes and compared globals (original trim lamp excluded); " << live.debrief().events.size() << " debrief events matched; " << trim_lamp_differences << " native-format trim-lamp differences\n";
    }
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
