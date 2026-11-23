#include <array>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string>
#include "render/flight_view.h"
#include "resources/recording.h"
#include "simulation/mission_runtime.h"

namespace {
void check(bool const condition, std::string const &message) {
  if(!condition) {
    throw std::runtime_error{message};
  }
}
struct checkpoint {
  int32_t tick;
  flanker::vector3i position;
  int32_t speed;
  int32_t mass;
};
// Player records captured from the unmodified September 1995 DOS executable,
// before its next input tick. Includes both dogfights and the landing roll.
std::array<checkpoint, 22> constexpr original{{
    {0, {-1533551, 161, -1283012}, 0, 24698880},
    {640, {-1491988, 5274, -1386668}, 359, 24404745},
    {1280, {-1507384, 7774, -1240634}, 421, 24326012},
    {1920, {-1263124, 46012, -1171294}, 427, 24246602},
    {2560, {-938657, 46062, -1197094}, 572, 24174143},
    {3200, {-572559, 46063, -1316547}, 622, 23927996},
    {3840, {-314313, 80431, -1564361}, 498, 23503035},
    {4480, {-355827, 20585, -1664468}, 389, 23230442},
    {5120, {-570603, 61863, -1650838}, 411, 23160957},
    {5760, {-812497, 67161, -1453441}, 545, 23092092},
    {6400, {-775990, 56499, -1076172}, 630, 22846291},
    {6720, {-718574, 52115, -882296}, 651, 22634229},
    {7040, {-788659, 26921, -703495}, 608, 22422191},
    {7200, {-735665, 23168, -665724}, 509, 22302615},
    {7360, {-687074, 20778, -722396}, 499, 22182777},
    {7680, {-805290, 30102, -741754}, 486, 22147777},
    {8320, {-1145150, 26288, -767057}, 636, 22070911},
    {8960, {-1462765, 25341, -862341}, 430, 22065322},
    {9600, {-1696494, 12306, -996283}, 360, 22044729},
    {10240, {-1599022, 15120, -1164436}, 245, 22021123},
    {10880, {-1534653, 171, -1281210}, 166, 22018313},
    {11360, {-1515601, 162, -1314433}, 0, 22018255},
}};
void tick(flanker::simulation::mission_runtime &run) {
  for(int i{0}; i < 8; ++i) {
    run.step();
  }
}
} // anonymous namespace
int main(int const argc, char const *const *const argv) {
  using flanker::decode_mission;
  using flanker::decode_recording;
  using flanker::flight_camera;
  using flanker::flight_view;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::load_dos_demo;
  using flanker::read_file;
  namespace flight = flanker::flight;
  namespace simulation = flanker::simulation;
  check(argc == 2, "usage: flanker_dos_demo_check ASSETS");
  std::filesystem::path const assets{argv[1]};
  auto demo{load_dos_demo(assets)};
  game_data data{assets};
  data.select_terrain(true, false, true);
  check(decode_recording(demo.recording).end_tick == 11424, "demo duration changed");
  simulation::mission_runtime run{data, demo, true};
  flight_view view{data};
  view.select(flight_camera::outside);
  framebuffer frame;
  view.draw(frame, run);
  auto const sky{view.palette()[frame.pixels[320]]};
  check(sky.blue > 80 && sky.green > 80, "elapsed-time demo rendered as midnight");
  size_t camera_events{0};
  for(auto const &expected : original) {
    while(run.ticks() < expected.tick) {
      tick(run);
      if(run.ticks() == 7104) {
        check(run.world().get<int16_t>(0x4631a4) == 320, "demo cockpit look keys inverted");
      }
      for(auto const &event : run.take_events()) {
        camera_events += event.type == simulation::runtime_event::kind::camera_input;
      }
    }
    auto const &world{run.world()};
    check(world.vector<int32_t>(0x481d75) == expected.position
      && world.get(0x481de1) == expected.speed && world.get(0x482074) == expected.mass,
      std::format("DOS demo flight differs at tick {}", expected.tick));
    check(!run.player_crashed(), "demo player crashed");
  }
  while(!run.replay_finished()) {
    tick(run);
    run.take_events();
  }
  check(run.ticks() == 11424 && run.telemetry().speed == 0 && !run.player_crashed(), "demo did not finish parked");
  check(camera_events > 20, "recorded view changes missing");
  check(!run.can_save_recording(), "demo-specific state would be lost in retail recording export");
  {
    simulation::mission_runtime manual_view{data, demo, true};
    manual_view.key(0x48);
    check(manual_view.world().get<int16_t>(0x4631a4) == 160, "manual demo camera keys were translated");
  }

  simulation::mission_runtime takeover{data, demo, true};
  for(int i{0}; i < 960; ++i) {
    tick(takeover);
    takeover.take_events();
  }
  check(takeover.can_take_control(), "demo takeover unavailable");
  auto const position{takeover.world().vector<int32_t>(0x481d75)};
  takeover.take_control();
  check(!takeover.replaying() && takeover.world().vector<int32_t>(0x481d75) == position, "takeover reset the flight");
  for(int i{0}; i < 32; ++i) {
    tick(takeover);
  }
  check(!takeover.player_crashed(), "takeover flight failed");

  // The independent choice changes the player in an ordinary FM15 mission,
  // while its AI and weapons continue using retail behavior.
  data.select_terrain(false);
  auto mission{decode_mission(read_file(assets / "mission/t_freef.mis"))};
  check(mission.flight_model == flight::model::retail && !mission.dos_demo, "retail default changed");
  simulation::mission_runtime retail{data, mission};
  mission.flight_model = flight::model::dos_demo;
  simulation::mission_runtime earlier{data, mission};
  check(!earlier.world().dos_demo, "flight-model option changed world rules");
  check(!(earlier.world().get<uint32_t>(0x481dd7) & 0x20000), "demo player retained retail fine movement");
  auto const start{earlier.world().vector<int32_t>(0x481d75)};
  for(int i{0}; i < 160; ++i) {
    tick(retail);
    tick(earlier);
    retail.take_events();
    earlier.take_events();
  }
  check(earlier.world().vector<int32_t>(0x481d75) != start && !earlier.player_crashed(), "independent demo model did not fly");
  check(earlier.world().read_bytes(0x481d50, 0x340) != retail.world().read_bytes(0x481d50, 0x340), "flight model selection had no effect");
  std::cout << "DOS showcase: native flight checkpoints, full landing, takeover and independent flight model passed" << std::endl;
  return EXIT_SUCCESS;
}
