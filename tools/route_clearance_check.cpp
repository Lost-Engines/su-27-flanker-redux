#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <iostream>
#include <limits>
#include <numbers>
#include "flight/terrain_queries.h"
#include "render/flight_view.h"
#include "simulation/detail/formation.h"
#include "simulation/mission_preparation.h"

namespace {
using flanker::flight::waypoint_steering;
using flanker::simulation::mission_runtime;

void advance_to(mission_runtime &run, int32_t tick) {
  for(auto i{run.ticks()}; i < tick; ++i) {
    for(int j{0}; j < 8; ++j) run.step();
    run.take_events();
  }
  if(run.ticks() != tick) throw flanker::format_error{"flight ended before the ridge crossing"};
}

flanker::vector3i position(mission_runtime const &run, int16_t id) {
  auto const actor{run.world().find(id)};
  if(!actor) throw flanker::format_error{std::format("aircraft {} missing at tick {}", id, run.ticks())};
  return run.world().vector<int32_t>(actor + 0x25);
}

double wing_bank(mission_runtime const &run, int16_t id) {
  auto const &world{run.world()};
  auto const actor{world.find(id)};
  if(!actor) throw flanker::format_error{"wingman missing at bank check"};
  auto const up{world.vector(actor + 0x19)};
  auto const right{world.vector(actor + 0x1f)};
  return std::atan2(right[1], up[1]) * 180 / std::numbers::pi;
}

void check_windows_route(mission_runtime &run, std::array<int16_t, 2> const &ids) {
  advance_to(run, 100 * 16);
  if(std::abs(wing_bank(run, ids[1])) > 1) throw flanker::format_error{"Windows wingman banked at 01:40"};
  advance_to(run, 220 * 16);
  if(!run.world().find(ids[0])) throw flanker::format_error{"Windows leader disappeared before the ridge"};
  advance_to(run, 224 * 16);
  if(run.world().find(ids[0])) throw flanker::format_error{"Windows leader missed the original ridge collision"};
}
}

int main(int argc, char **argv) {
  if(argc != 2) throw std::invalid_argument{"usage: flanker_route_clearance_check ASSETS"};
  flanker::game_data const data{argv[1], false, true};
  auto const scenario{flanker::decode_mission(flanker::read_file(std::filesystem::path{argv[1]} / "mission/general6.mis"))};
  flanker::flight::terrain_queries const terrain{data.terrain};
  mission_runtime live{data, scenario};
  flanker::flight_view view{data};
  auto const wing{view.opening_subjects(live, 6).at(2)};
  view.follow(live, wing);
  auto const &world{live.world()};
  auto const leader{flanker::simulation::detail::formation_root(world, world.find(wing.id))};
  std::array<int16_t, 2> const ids{world.get<int16_t>(leader + 0x10), wing.id};
  if(ids[0] == ids[1]) throw flanker::format_error{"expected F6:3 to follow the wingman"};

  advance_to(live, 100 * 16);
  auto const bank{wing_bank(live, wing.id)};
  if(bank < 50 || bank > 60) throw flanker::format_error{"DOS wingman missed the bank at 01:40"};

  advance_to(live, 215 * 16);
  std::array<int32_t, 2> highest_ground{};
  std::array<int32_t, 2> clearance;
  clearance.fill(std::numeric_limits<int32_t>::max());
  for(int32_t tick{live.ticks() + 1}; tick <= 230 * 16; ++tick) {
    advance_to(live, tick);
    for(size_t i{0}; i < ids.size(); ++i) {
      auto const p{position(live, ids[i])};
      auto const ground{terrain.height(p)};
      highest_ground[i] = std::max(highest_ground[i], ground);
      clearance[i] = std::min(clearance[i], p[1] - ground);
      if(p[1] <= ground) throw flanker::format_error{std::format("aircraft {} flew into the ridge at tick {}", ids[i], tick)};
    }
  }
  if(std::ranges::min(highest_ground) < 220 * 32 || std::ranges::max(highest_ground) > 235 * 32) {
    throw flanker::format_error{"the DOS formation missed the lower shoulder of the ridge"};
  }

  if(flanker::simulation::detail::formation_root(world, world.find(wing.id)) != leader) {
    throw flanker::format_error{"wingman lost the leader at the ridge"};
  }
  constexpr int32_t end_tick{310 * 16};
  advance_to(live, end_tick);
  auto const forward{world.vector(world.find(wing.id) + 0x13)};
  if(forward[0] <= 0 || forward[2] <= 0) throw flanker::format_error{"wingman missed the right turn after 05:00"};

  auto const track{flanker::decode_mission(flanker::encode_mission(live.recorded_mission()))};
  mission_runtime replay{data, track, true};
  advance_to(replay, end_tick);
  for(auto id : ids) {
    if(position(replay, id) != position(live, id)) throw flanker::format_error{"recorded route differs from live flight"};
  }

  auto windows_mission{scenario};
  windows_mission.steering_override = waypoint_steering::windows;
  mission_runtime windows{data, windows_mission};
  check_windows_route(windows, ids);
  auto const windows_track{flanker::decode_mission(flanker::encode_mission(windows.recorded_mission()))};
  mission_runtime windows_replay{data, windows_track, true};
  check_windows_route(windows_replay, ids);
  if(position(windows, wing.id) != position(windows_replay, wing.id)) throw flanker::format_error{"Windows track diverged"};

  auto old_track{flanker::simulation::prepare_live_mission(scenario, data.trigonometry)};
  old_track.recording = track.recording;
  mission_runtime original{data, old_track, true};
  check_windows_route(original, ids);

  old_track.records.push_back({0x4341, {}});                                   // Older Redux recording with the 45 m adjustment.
  mission_runtime old_redux{data, old_track, true};
  advance_to(old_redux, 224 * 16);
  if(position(old_redux, ids[0])[1] < 260 * 32) throw flanker::format_error{"old Redux track lost its higher flight path"};
  mission_runtime fresh{data, old_track};
  auto const restarted{fresh.recorded_mission()};
  if(fresh.world().terrain_relative_routes || std::ranges::any_of(restarted.records, [](auto const &r){return r.kind == 0x4341;})) {
    throw flanker::format_error{"fresh flight inherited the old recording's clearance"};
  }

  auto overridden{track};
  overridden.steering_override = waypoint_steering::windows;
  mission_runtime comparison{data, overridden, true};
  check_windows_route(comparison, ids);
  mission_runtime exported{data, flanker::decode_mission(flanker::encode_mission(comparison.recorded_mission())), true};
  if(exported.world().waypoint_steering_mode() != waypoint_steering::windows) throw flanker::format_error{"playback override lost on export"};

  std::cout << std::format("DOS wingman bank {:.1f} degrees at 01:40. Ridge clearance {:.1f} m for the leader and {:.1f} m for the wingman.\n",
    bank, clearance[0] / 32.0, clearance[1] / 32.0);
}
