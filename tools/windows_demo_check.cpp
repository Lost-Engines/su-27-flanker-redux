#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include "demo_trajectory.h"
#include "render/actor_animation.h"
#include "render/flight_view.h"
#include "resources/recording.h"

namespace flanker {
struct flight_view_probe {
  static uint32_t subject(flight_view const &view) {
    auto const controller{view.controller()};
    return controller ? view.cameras.get<uint32_t>(controller + 8) : 0;
  }
};
} // namespace flanker

namespace {
void check(bool condition, char const *message) {
  if(!condition) throw std::runtime_error{message};
}
// Compare original object coordinates in game units (32 units per metre).
bool near(flanker::simulation::detail::world_state const &world, uint32_t actor, flanker::vector3i expected, int tolerance) {
  if(!actor) return false;
  auto const position{world.vector<int32_t>(actor + 0x25)};
  for(size_t i{0}; i < 3; ++i) {
    if(std::abs(int64_t{position[i]} - expected[i]) > tolerance) return false;
  }
  return true;
}

uint32_t launched(flanker::simulation::detail::world_state const &world, uint32_t owner, uint32_t target, uint16_t model, uint32_t skip = 0) {
  for(auto p{world.get<uint32_t>(0x482450)}; p; p = world.get<uint32_t>(p + 8)) {
    if(p != skip && flanker::actor_class(world, p) == 0x3007 && world.get<uint16_t>(p + 0x7f) == model
       && world.get<uint32_t>(p + 0xb4) == owner && world.get<uint32_t>(p + 0xb0) == target) return p;
  }
  return 0;
}

bool small_digit(flanker::framebuffer const &frame, int x, int y, std::array<uint8_t, 8> glyph) {
  for(int row{0}; row < 8; ++row) {
    for(int column{0}; column < 8; ++column) {
      bool const lit{frame.pixels[static_cast<size_t>((y + row) * frame.width + x + column)] == 10};
      if(lit != bool(glyph[static_cast<size_t>(row)] & (0x80 >> column))) return false;
    }
  }
  return true;
}

int colour_pixels(flanker::framebuffer const &frame, int x0, int y0, int x1, int y1, uint8_t ink) {
  int count{};
  for(int y{y0}; y < y1; ++y) {
    auto const row{frame.pixels.begin() + y * frame.width};
    count += static_cast<int>(std::count(row + x0, row + x1, ink));
  }
  return count;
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
  auto const rgb_at{[&](size_t i) {
    return std::array{int(automatic.palette[i * 3]), int(automatic.palette[i * 3 + 1]), int(automatic.palette[i * 3 + 2])};
  }};
  check(rgb_at(162) == std::array{36, 146, 197} && rgb_at(185) == std::array{81, 134, 69},
    "October sky or airfield grass differs from the displayed Windows palette");
  flanker::simulation::mission_runtime run{data, demo, true, 3};
  check(run.telemetry().mission_time == noon && run.can_take_control() && !run.can_save_recording(),
    "incorrect showcase clock or playback controls");

  flanker::flight_view view{data};
  flanker::framebuffer frame{640, 480};
  uint32_t first_shot{}, second_shot{};
  int health_before{};
  uint64_t damage_history{flanker::demo_reference::initial_hash};
  uint64_t aircraft_paths{flanker::demo_reference::initial_hash};
  uint64_t friendly_path{flanker::demo_reference::initial_hash};
  uint64_t opponent_path{flanker::demo_reference::initial_hash}, head_angles{flanker::demo_reference::initial_hash};
  auto const player{run.world().find(1)};
  uint64_t trajectory{flanker::demo_reference::initial_hash}, attitude_mass{flanker::demo_reference::initial_hash};
  for(int tick{0}; tick <= 30630; ++tick) {
    check(run.ticks() == tick && !run.player_crashed(), "October flight stopped early");
    flanker::demo_reference::sample_player(run, trajectory);
    auto const &world{run.world()};
    bool cut{};
    for(auto const &event : run.take_events()) {
      view.event(event);
      if(event.type == flanker::simulation::runtime_event::kind::camera_input) cut = true;
    }
    if(cut || tick == 7888 || tick == 7954 || tick == 8032 || tick == 8784) view.draw(frame, run);
    if(tick == 1024 || tick == 6208) {
      flanker::framebuffer hd{1920, 1440};
      view.draw(hd, run);
      check(colour_pixels(hd, 1200, 1110, 1280, 1170, 14) == 120 * 9 && colour_pixels(hd, 1280, 1110, 1360, 1170, 14) == 120 * 9,
        "both afterburner lamps should be yellow on takeoff and at 06:28");
    } else if(tick == 2061 || tick == 2062) {
      check(view.selected() == (tick == 2061 ? flanker::flight_camera::stores_chase : flanker::flight_camera::tower),
        "02:08 Chase+ to Tower cut missed the original tick");
    } else if(tick == 2704) {
      flanker::framebuffer hd{1920, 1440};
      view.draw(hd, run);
      check(world.get<uint16_t>(0x481c52) == 126 && colour_pixels(hd, 666, 1035, 1206, 1050, 14) == 114 * 9,
        "02:49 six active pylon lamps disappeared from the HD panel");
    } else if(tick == 4768) {
      check(view.selected() == flanker::flight_camera::cockpit && world.find(12) && world.get<uint32_t>(0x481420) == world.find(12)
        && world.get<int16_t>(0x4631a0) == -108 && world.get<int16_t>(0x4631a4) == 160, "04:58 cockpit lost the MiG-29");
      auto const selected{world.get<uint32_t>(0x481e6f)};
      check(world.get(selected + 1) == 0x414 && world.get<int16_t>(0x481c4e) == 3 && world.get<uint16_t>(0x481c52) == 1792,
        "04:58 lost the October HUD's R-77 label or its three active R-73 pylons");
    } else if(tick == 4847) {
      auto const mig{world.find(12)};
      check(launched(world, world.find(2), mig, 73) && world.get(mig + 0x83) == -11,
        "the friendly Su-27 missed the hit just before the player's 05:03 launch");
    } else if(tick == 4848) {
      check(launched(world, player, world.find(12), 63) != 0, "05:03 player launch lost its target");
    } else if(tick == 4942) {
      check(!world.find(12), "MiG-29 survived its original removal tick");
    } else if(tick == 5568 || tick == 5572) {
      view.draw(frame, run);
      check(colour_pixels(frame, 316, 126, 325, 129, 10) == 27, "05:48 helmet circle should remain visible across the blink cycle");
    } else if(tick == 5820 || tick == 5821 || tick == 5827) {
      view.draw(frame, run);
      auto const sky{view.palette()[162]};
      check(world.get(0x481dd3) == (tick == 5820 ? 640 : 589), "06:04 cockpit flash lost the incoming hit");
      check(tick == 5821 ? sky.red == 168 && sky.green == 59 : sky.red == 36 && sky.green == 146, "06:04 red flash onset or recovery changed");
    } else if(tick == 6168) {
      check(world.get<uint32_t>(world.find(17) + 0x24a) == world.find(13), "first F-15 missed its intercept");
    } else if(tick == 6583) {
      auto const frogfoot{world.find(19)};
      check(near(world, frogfoot, {538781, 6701, -1339792}, 0) && flanker::flight_view_probe::subject(view) == frogfoot,
        "06:51 outside camera did not select the friendly Su-25");
    } else if(tick == 7728) {
      check(view.selected() == flanker::flight_camera::cockpit && !world.get<int16_t>(0x4631a0)
        && !world.get<int16_t>(0x4631a4), "08:03 missed the forward cockpit and its radar");
    } else if(tick == 7762) {
      first_shot = launched(world, player, world.find(17), 171);
      check(first_shot && near(world, world.find(17), {389215, 116042, -1853255}, 0),
        "08:06 launch lost the original F-15 flight path");
    } else if(tick == 7888) {
      auto const friendly{world.find(13)};
      check(near(world, friendly, {245023, 68928, -1486652}, 0) && near(world, world.find(19), {420176, 73281, -1609223}, 0)
        && near(world, world.find(17), {361875, 111794, -1769584}, 0)
        && near(world, launched(world, friendly, world.find(4), 129), {348006, 645, -1309359}, 0), "08:13 contacts left their October trajectories");
      check(colour_pixels(frame, 587, 356, 595, 366, 10) == 27 && colour_pixels(frame, 552, 372, 562, 379, 10) == 19
        && colour_pixels(frame, 578, 376, 588, 383, 10) == 19 && colour_pixels(frame, 543, 388, 554, 395, 10) == 35,
        "08:13 radar lost or moved an October contact symbol");
    } else if(tick == 7954) {
      second_shot = launched(world, player, world.find(17), 171);
      check(second_shot && second_shot != first_shot && flanker::flight_view_probe::subject(view) == second_shot,
        "camera did not hand off to the second R-77");
    } else if(tick == 8032) {
      check(view.selected() == flanker::flight_camera::stores_chase && flanker::flight_view_probe::subject(view) == second_shot
        && near(world, first_shot, {301811, 126040, -1720810}, 1024)
        && near(world, second_shot, {197476, 198995, -1848354}, 0), "08:22 lost the two recorded R-77s");
    } else if(tick == 8784) {
      check(near(world, world.find(13), {-79628, 64317, -1705749}, 0)
        && near(world, world.find(16), {212609, 138253, -2060289}, 0), "09:09 aircraft positions differ from October");
      check(colour_pixels(frame, 495, 433, 504, 440, 10) == 16 && colour_pixels(frame, 548, 392, 566, 407, 10) == 23,
        "09:09 radar contacts moved from their original screen positions");
      // Native 09:09 framebuffer, including the blank cells around each digit.
      constexpr std::array<uint8_t, 8> two{0x70, 0x88, 0x08, 0x10, 0x20, 0x40, 0xf8, 0};
      constexpr std::array<uint8_t, 8> three{0xf8, 0x10, 0x30, 0x08, 0x08, 0x88, 0x70, 0};
      check(small_digit(frame, 342, 75, two) && small_digit(frame, 371, 276, three) && small_digit(frame, 598, 455, two),
        "October heading tape, lower HUD or radar range used the wrong small digits");
    } else if(tick == 8896) {
      auto const opponent{world.find(16)};
      check(world.get<uint32_t>(0x481420) == opponent && world.get<int16_t>(0x4631a0) == 104
        && world.get<int16_t>(0x4631a4) == 190 && near(world, opponent, {231213, 118554, -1983673}, 96),
        "09:16 cockpit did not follow the approaching F-15");
      auto const newest{launched(world, opponent, player, 240)};
      auto const older{launched(world, opponent, player, 240, newest)};
      check(near(world, newest, {232567, 112843, -1973207}, 0) && near(world, older, {236299, 102264, -1949383}, 0),
        "09:16 encounter lost the two inbound AIM-9s");
      health_before = world.get(0x481dd3);
    } else if(tick == 8936) {
      check(health_before - world.get(0x481dd3) == 57, "incoming hits did not register their October damage");
    } else if(tick == 9157) {
      auto const leader{world.find(9)};
      check(leader && !world.get<uint32_t>(leader + 0x24a), "09:32 F-15 leader took an unassigned contact");
    } else if(tick == 10753) {
      auto const opponent{world.find(10)};
      check(opponent && world.get<uint32_t>(opponent + 0x24a) == player, "11:12 F-15 missed its leader's target handoff");
    } else if(tick == 11440) {
      auto const wingman{world.find(2)}, opponent{world.find(10)};
      check(wingman && opponent && launched(world, wingman, opponent, 171), "11:55 wingman missed its R-77 launch at the F-15");
    } else if(tick == 11511 || tick == 11512) {
      auto const opponent{world.find(10)};
      check(opponent && world.get(opponent + 0x83) == (tick == 11511 ? 40 : -10), "11:59 F-15 kill moved from its original tick");
    } else if(tick == 11888) {
      check(!world.find(10) && world.get(0x481dd3) == 446, "12:23 F-15 gun pass returned");
    } else if(tick == 13264 || tick == 15219 || tick == 15220 || tick == 15232) {
      // The October capture returns to Me on the 12:15:51.250 frame.
      auto const expected{tick >= 15220 ? player : world.find(2)};
      check(view.selected() == flanker::flight_camera::outside && flanker::flight_view_probe::subject(view) == expected,
        "Outside view should retain the wingmate at 13:49 and 15:51, then cycle back to the player");
    } else if(tick == 21056) {
      view.draw(frame, run);
      check(colour_pixels(frame, 330, 210, 362, 231, 9) == 0 && colour_pixels(frame, 396, 200, 634, 230, 9) > 100
        && colour_pixels(frame, 405, 227, 634, 270, 12) > 100, "21:56 blue smoke should pass behind the fins with both trails visible aft");
    } else if(tick == 25368) {
      view.draw(frame, run);
      check(colour_pixels(frame, 315, 90, 348, 215, 12) > 100 && colour_pixels(frame, 334, 222, 350, 247, 12) == 0,
        "26:23 red smoke should disappear behind the climbing aircraft");
    } else if(tick == 30152) {
      view.draw(frame, run);
      check(view.selected() == flanker::flight_camera::tower && world.get<uint16_t>(world.get<uint32_t>(0x51ae7c) + 0x7f) == 17
        && colour_pixels(frame, 82, 464, 162, 479, 0) == 0 && colour_pixels(frame, 170, 464, 218, 479, 0) > 30,
        "31:24 parachutist should have a blank object name and visible Friend label");
    }
    flanker::demo_reference::hash_word(damage_history, world.get<uint32_t>(0x481dd3));
    for(uint32_t i{0}; i < 15; ++i) {
      flanker::demo_reference::hash_word(damage_history, world.get<uint16_t>(0x463830 + i * 2));
    }
    if(tick <= 7888) {
      flanker::demo_reference::hash_word(aircraft_paths, static_cast<uint32_t>(tick));
      for(auto actor{world.get<uint32_t>(0x482450)}; actor; actor = world.get<uint32_t>(actor + 8)) {
        if(flanker::actor_class(world, actor) != 0x3006) continue;
        flanker::demo_reference::hash_word(aircraft_paths, world.get<uint16_t>(actor + 0x10));
        for(auto value : world.vector<int32_t>(actor + 0x25)) flanker::demo_reference::hash_word(aircraft_paths, static_cast<uint32_t>(value));
      }
    }
    if(tick >= 2657 && tick <= 8896) {
      auto const friendly{world.find(13)};
      check(friendly != 0, "lost the friendly Su-27 before 09:16");
      for(auto value : world.vector<int32_t>(friendly + 0x25)) flanker::demo_reference::hash_word(friendly_path, static_cast<uint32_t>(value));
    }
    if(tick >= 8784 && tick <= 9984) {
      auto const opponent{world.find(16)};
      check(opponent != 0, "lost the tracked F-15 before 10:24");
      for(auto value : world.vector<int32_t>(opponent + 0x25)) flanker::demo_reference::hash_word(opponent_path, static_cast<uint32_t>(value));
      for(uint32_t p : {0x4631a0U, 0x4631a4U}) flanker::demo_reference::hash_word(head_angles, static_cast<uint32_t>(world.get<int16_t>(p)));
    }
    for(auto const &row : world.basis(0x481d63)) {
      for(auto value : row) flanker::demo_reference::hash_word(attitude_mass, static_cast<uint32_t>(value));
    }
    flanker::demo_reference::hash_word(attitude_mass, world.get<uint32_t>(0x482074));
    for(int step{0}; step < 8; ++step) run.step();
  }
  check(run.replay_finished() && run.telemetry().speed == 0, "October showcase did not finish parked");
  check(trajectory == flanker::demo_reference::windows_trajectory && attitude_mass == 0x0e857ae3e557d3fcULL,
    "flight differs from the trace of October's SU27.EXE");
  check(damage_history == 0x1fee85a87ca31e90ULL, "player or subsystem damage differs from October during the replay");
  check(aircraft_paths == 0x3484f329354a030cULL, "AI aircraft identities or positions differ from October through 08:13");
  check(friendly_path == 0x3679177fdf4079b1ULL, "friendly Su-27 path differs from October between 02:46 and 09:16");
  check(opponent_path == 0x4b650a267635669fULL, "F-15 path differs from October between 09:09 and 10:24");
  check(head_angles == 0x596dcc5d6dcbc58cULL, "cockpit tracking differs from October between 09:09 and 10:24");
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
  std::cout << "Windows showcase passed all 30,631 player flight and damage states, the combat encounters and takeover\n";
}
