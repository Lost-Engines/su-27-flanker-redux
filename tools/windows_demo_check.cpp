#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include "demo_trajectory.h"
#include "render/lighting.h"
#include "resources/recording.h"

namespace {
void check(bool condition, char const *message) {
  if(!condition) throw std::runtime_error{message};
}
} // anonymous namespace

int main(int argc, char const *const *argv) {
  check(argc == 2, "usage: flanker_windows_demo_check ASSETS");
  std::filesystem::path const assets{argv[1]};
  auto const demo{flanker::load_demo(assets, flanker::demo_edition::windows)};
  check(demo.flight_model == flanker::flight::model::windows_demo && flanker::decode_recording(demo.recording).end_tick == 30630,
    "incorrect October flight model or input recording");
  flanker::game_data data{assets};
  data.select_terrain(true, false, demo.showcase);
  flanker::lighting_state automatic{data}, windows{data};
  constexpr int noon{12 * 60 * 60 * 16};
  flanker::time_lighting{data}.update(automatic, noon);
  flanker::time_lighting{data, flanker::palette_source::windows_demo}.update(windows, noon);
  check(automatic.palette == windows.palette, "incorrect automatic showcase palette");
  flanker::simulation::mission_runtime run{data, demo, true, 3};
  check(run.telemetry().mission_time == noon && run.can_take_control() && !run.can_save_recording(),
    "incorrect showcase clock or playback controls");

  uint64_t trajectory{flanker::demo_reference::initial_hash}, attitude_mass{flanker::demo_reference::initial_hash};
  for(int tick{0}; tick <= 30630; ++tick) {
    check(run.ticks() == tick && !run.player_crashed(), "October flight stopped early");
    flanker::demo_reference::sample_player(run, trajectory);
    auto const &world{run.world()};
    for(auto const &row : world.basis(0x481d63)) {
      for(auto value : row) flanker::demo_reference::hash_word(attitude_mass, static_cast<uint32_t>(value));
    }
    flanker::demo_reference::hash_word(attitude_mass, world.get<uint32_t>(0x482074));
    for(int step{0}; step < 8; ++step) run.step();
    run.take_events();
  }
  check(run.replay_finished() && run.telemetry().speed == 0, "October showcase did not finish parked");
  check(trajectory == flanker::demo_reference::windows_trajectory && attitude_mass == 0x0e857ae3e557d3fcULL,
    "flight differs from the trace of October's SU27.EXE");
  run.prepare_frame();
  auto const &world{run.world()};
  auto const subject{world.get<uint32_t>(0x51ae7c)};
  check(subject && (world.get<uint32_t>(subject + 0x87) & 0x8010) == 0x8010,
    "closing tower view stayed on the retired parachutist");
  flanker::simulation::mission_runtime takeover{data, demo, true};
  takeover.step();
  auto const position{takeover.telemetry().position};
  takeover.take_control();
  check(!takeover.replaying() && takeover.telemetry().position == position, "takeover reset the October flight");
  std::cout << "Windows showcase passed all 30,631 player states and takeover\n";
}
