#include <algorithm>
#include <iostream>
#include "resources/editor_catalog.h"
#include "simulation/mission_preparation.h"
#include "simulation/mission_runtime.h"

namespace {
using flanker::simulation::mission_runtime;
using flanker::simulation::select_f15_flight;

void check(bool condition, char const *message) {
  if(!condition) throw std::runtime_error{message};
}

void formation_flight(flanker::game_data const &data, flanker::mission mission) {
  auto const original{mission};
  check(!mission_runtime{data, original}.player_present(), "general6 gained a player without a selection");
  check(select_f15_flight(mission, data.editor_image), "no F-15 formation found");
  auto const leader{std::ranges::find(mission.aircraft, flanker::f15_aircraft_type, &flanker::aircraft_definition::type)};
  check(leader != mission.aircraft.end() && leader->skills[0] == 4 && leader->wing_size_index == 1, "wrong flight selected");
  auto expected{original};
  expected.aircraft.at(static_cast<size_t>(leader - mission.aircraft.begin())).skills[0] = 4;
  expected.header[10] = leader->side;
  check(flanker::encode_mission(expected) == flanker::encode_mission(mission), "taking over changed the authored formation or other units");

  mission_runtime run{data, mission};
  check(run.player_present() && run.telemetry().model == 18, "player did not spawn in the F-15");
  auto const stores{run.telemetry().visuals.stores};
  check(stores.size() == 8 && std::ranges::all_of(stores, [](int16_t s){return s != 0;}), "authored F-15 stores missing");
  check(run.world().get(0x463b70) == 13000 * 1024 && run.telemetry().fuel == 3600 * 1024, "incorrect F-15 mass or fuel");
  run.key(0x6b); // Left arrow.
  for(int i{0}; i < 128; ++i) run.step();
  auto const flight{run.telemetry()};
  check(flight.bank < -100 && !run.player_crashed(), "F-15 did not respond to the player's roll input");
  auto const track{flanker::decode_mission(flanker::encode_mission(run.recorded_mission()))};
  mission_runtime replay{data, track, true};
  for(int i{0}; i < 128; ++i) replay.step();
  auto const playback{replay.telemetry()};
  check(playback.model == 18 && playback.bank == flight.bank && playback.position == flight.position, "F-15 recording diverged");
  auto const saved{flanker::decode_mission(flanker::encode_mission(run.saved_mission()))};
  check(mission_runtime{data, saved}.telemetry().model == 18, "tactical save lost the F-15");
}

void converted_flight(flanker::game_data const &data, flanker::mission mission) {
  auto const leader{std::ranges::find_if(mission.aircraft, [](auto const &a){return a.skills[0] == 4;})};
  check(leader != mission.aircraft.end(), "missing training pilot");
  auto const original{mission};
  check(select_f15_flight(mission, data.editor_image), "training flight could not be converted");
  check(leader->type == flanker::f15_aircraft_type && leader->fuel == 3000, "training flight did not keep its fuel percentage");
  check(leader->payloads == std::vector<std::array<uint16_t, 2>>{{511, 45}}, "training flight did not receive the F-15 gun-only loadout");
  check(mission_runtime{data, mission}.telemetry().model == 18, "training aerobatic paint replaced the F-15");
  check(flanker::flight::player{data, mission}.telemetry().model == 18, "standalone flight lost the F-15");

  auto armed{original};
  auto const idx{static_cast<size_t>(leader - mission.aircraft.begin())};
  armed.aircraft[idx].payloads.push_back({1, 1});
  check(select_f15_flight(armed, data.editor_image), "armed flight could not be converted");
  auto const f15{flanker::read_editor_aircraft(data.editor_image, flanker::f15_aircraft_type)};
  check(armed.aircraft[idx].payloads == f15.presets.back().payloads && armed.aircraft[idx].payloads.size() == 9, "armed F-15 preset missing");
}

void runway_flight(flanker::game_data const &data, flanker::mission mission) {
  check(select_f15_flight(mission, data.editor_image), "could not select the takeoff training flight");
  auto const leader{std::ranges::find_if(mission.aircraft, [](auto const &a){return a.skills[0] == 4;})};
  leader->flags |= 64;
  leader->fuel = 5999;
  mission_runtime run{data, mission};
  check(run.player_present() && run.telemetry().position[1] == 112, "F-15 did not start on its wheels at its own standing height");
  run.key(0x26); // Hold the ground refuelling key.
  for(int i{0}; i < 192; ++i) run.step();
  check(run.telemetry().fuel == 6000 * 1024, "ground refuelling did not stop at F-15 tank capacity");
  check(run.telemetry().position[1] == 112 && !run.player_crashed(), "F-15 did not settle on its wheels");
}
}

int main(int argc, char **argv) {
  if(argc != 2) return 1;
  std::filesystem::path const assets{argv[1]};
  flanker::game_data const data{assets};
  formation_flight(data, flanker::decode_mission(flanker::read_file(assets / "mission/general6.mis")));
  converted_flight(data, flanker::decode_mission(flanker::read_file(assets / "mission/t_freef.mis")));
  runway_flight(data, flanker::decode_mission(flanker::read_file(assets / "mission/t_ftoff.mis")));
  std::cout << "F-15 formation, flight controls, loadouts, recording and tactical save passed\n";
}
