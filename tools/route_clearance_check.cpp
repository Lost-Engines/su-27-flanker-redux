#include <algorithm>
#include <array>
#include <format>
#include <iostream>
#include "flight/terrain_queries.h"
#include "render/flight_view.h"
#include "simulation/detail/formation.h"
#include "simulation/mission_preparation.h"

namespace {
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

  constexpr int32_t end_tick{230 * 16};
  advance_to(live, 215 * 16);
  std::array<int32_t, 2> highest_ground{};
  for(int32_t tick{live.ticks() + 1}; tick <= end_tick; ++tick) {
    advance_to(live, tick);
    for(size_t i{0}; i < ids.size(); ++i) {
      auto const p{position(live, ids[i])};
      auto const ground{terrain.height(p)};
      highest_ground[i] = std::max(highest_ground[i], ground);
      if(p[1] <= ground) throw flanker::format_error{std::format("aircraft {} flew into the ridge at tick {}", ids[i], tick)};
    }
  }
  if(std::ranges::min(highest_ground) < 250 * 32) throw flanker::format_error{"both flight paths must cross the 250 m crest"};

  if(flanker::simulation::detail::formation_root(world, world.find(wing.id)) != leader) {
    throw flanker::format_error{"wingman lost the leader at the ridge"};
  }
  auto const track{flanker::decode_mission(flanker::encode_mission(live.recorded_mission()))};
  mission_runtime replay{data, track, true};
  advance_to(replay, end_tick);
  for(auto id : ids) {
    if(position(replay, id) != position(live, id)) throw flanker::format_error{"recorded route differs from live flight"};
  }

  auto retail_track{flanker::simulation::prepare_live_mission(scenario, data.trigonometry)};
  retail_track.recording = track.recording;
  mission_runtime retail{data, retail_track, true};
  advance_to(retail, 220 * 16);
  if(!retail.world().find(ids[0])) throw flanker::format_error{"retail leader disappeared before the ridge"};
  advance_to(retail, 224 * 16);
  if(retail.world().find(ids[0])) throw flanker::format_error{"original track lost the retail terrain collision"};
  std::cout << "General 6 formation cleared the ridge and replayed its route. Original playback retained the retail collision.\n";
}
