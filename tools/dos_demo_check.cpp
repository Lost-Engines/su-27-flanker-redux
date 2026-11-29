#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include "demo_trajectory.h"
#include "render/flight_view.h"
#include "resources/recording.h"
#include "simulation/mission_runtime.h"

namespace flanker {
struct flight_view_probe {
  static detail::camera_state const &camera(flight_view const &view) {
    return view.cameras;
  }
  static uint32_t subject(flight_view const &view) {
    auto const controller{view.controller()};
    return controller ? view.cameras.get<uint32_t>(controller + 8) : 0;
  }
};
} // namespace flanker

namespace {
using flanker::demo_reference::hash_word;
using flanker::demo_reference::sample_player;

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
struct launch_checkpoint {
  int32_t tick;
  flanker::vector3i aircraft, missile;
};
// DOS object positions on the first tick of all four launches.
constexpr std::array<launch_checkpoint, 4> x35_launches{{
    {3373, {102756, 68643, -3084709}, {102843, 68541, -3084577}},
    {5168, {190266, 102768, -2444987}, {190216, 102660, -2444840}},
    {6335, {248616, 102707, -2023700}, {248427, 102663, -2023538}},
    {7089, {285963, 87779, -1753251}, {286185, 87727, -1753149}},
}};
uint32_t check_x35_launch(flanker::simulation::mission_runtime const &run, flanker::game_data const &data,
                          launch_checkpoint const &launch) {
  auto const &w{run.world()};
  auto const aircraft{w.find(9)};
  check(aircraft && w.vector<int32_t>(aircraft + 0x25) == launch.aircraft,
    std::format("X35 carrier left the DOS flight path at tick {}", run.ticks()));
  for(auto actor{w.get<uint32_t>(0x482450)}; actor; actor = w.get<uint32_t>(actor + 8)) {
    auto const model{data.registry.find(w.get<uint16_t>(actor + 0x7f) & 511)};
    if(model != data.registry.end() && model->second == "x35" && w.get<uint32_t>(actor + 0xb4) == aircraft
      && w.vector<int32_t>(actor + 0x25) == launch.missile) {
      return actor;
    }
  }
  throw std::runtime_error{std::format("friendly Su-27 missed its X35 launch at tick {}", run.ticks())};
}
uint32_t active_model(flanker::simulation::mission_runtime const &run, flanker::game_data const &data,
                      std::string_view const name) {
  auto const &w{run.world()};
  for(auto actor{w.get<uint32_t>(0x482450)}; actor; actor = w.get<uint32_t>(actor + 8)) {
    auto const model{data.registry.find(w.get<uint16_t>(actor + 0x7f) & 511)};
    if(model != data.registry.end() && model->second == name) {
      return actor;
    }
  }
  throw std::runtime_error{std::format("no active {} at tick {}", name, run.ticks())};
}
// Native active-list order, including the last 16 ticks of each object's life.
struct shot_group {
  int first, end, samples;
  uint64_t hash;
};
constexpr std::array<shot_group, 4> player_shots{{
    {3090, 3523, 675, 0x1dd1db75486e1018ULL},
    {4178, 4267, 88, 0xafe0c4bafc54eed7ULL},
    {6180, 6932, 773, 0x00ce4bfd6a06274cULL},
    {7189, 7357, 127, 0xa28233c5206c6976ULL},
}};
void sample_shots(flanker::simulation::mission_runtime const &run, int &samples, uint64_t &hash) {
  auto const &w{run.world()};
  for(auto actor{w.get<uint32_t>(0x482450)}; actor; actor = w.get<uint32_t>(actor + 8)) {
    if(w.get<uint32_t>(actor) == 0x45e4b0 && w.get<uint32_t>(actor + 0xb4) == 0x481d50) {
      hash_word(hash, static_cast<uint32_t>(run.ticks()));
      for(auto offset : {0x25U, 0x29U, 0x2dU, 0x91U}) {
        hash_word(hash, w.get<uint32_t>(actor + offset));
      }
      ++samples;
    }
  }
}
int count_ink(flanker::framebuffer const &frame, int left, int top, int right, int bottom, uint8_t colour) {
  int count{0};
  for(int y{top}; y < bottom; ++y) {
    auto const first{frame.pixels.begin() + y * frame.width};
    count += static_cast<int>(std::count(first + left, first + right, colour));
  }
  return count;
}
void check_palettes(flanker::game_data const &data, bool const demo) {
  using flanker::lighting_state;
  using flanker::palette_source;
  using flanker::time_lighting;
  lighting_state automatic{data}, dos{data}, retail{data}, windows{data};
  time_lighting const dos_colours{data, palette_source::dos_demo};
  time_lighting const windows_colours{data, palette_source::windows_demo};
  int32_t constexpr afternoon{13 * 60 * 60 * 16};
  time_lighting{data}.update(automatic, afternoon);
  dos_colours.update(dos, afternoon);
  time_lighting{data, palette_source::retail}.update(retail, afternoon);
  windows_colours.update(windows, afternoon);
  check(automatic.palette == (demo ? dos.palette : retail.palette), "automatic palette chose the wrong edition");
  auto const colour{[](lighting_state const &s, size_t i) {
    return std::array<int, 3>{s.palette[i * 3], s.palette[i * 3 + 1], s.palette[i * 3 + 2]};
  }};
  check(colour(dos, 162) == std::array{36, 146, 199} && colour(dos, 211) == std::array{48, 117, 60}
    && colour(dos, 254) == std::array{255, 255, 85}, "DOS sky, hill or VGA tail colour changed");
  check(colour(windows, 193) == std::array{72, 131, 99}
    && colour(retail, 193) == std::array{24, 116, 85}, "wrong Windows demo or retail colour record");
  check(windows.direction == retail.direction && dos.direction == retail.direction
    && windows.ambient == retail.ambient && windows.diffuse == retail.diffuse, "palette override changed scene lighting");
  auto const day{dos.palette};
  dos_colours.update(dos, 0);
  windows_colours.update(windows, 0);
  check(dos.palette == day && colour(windows, 196) == std::array{65, 135, 97}, "incorrect night palette");
}
void check_display_range(flanker::framebuffer const &frame, flanker::bitmap_font const &font, std::string const &label) {
  int const width{static_cast<int>(label.size()) * font.width};
  flanker::framebuffer digits{width, font.height};
  digits.clear(68);
  font.draw(digits, 0, 0, label, 10);
  for(int y{0}; y < digits.height; ++y) {
    auto const expected{digits.pixels.begin() + y * width};
    auto const actual{frame.pixels.begin() + (455 + y) * frame.width + 598 - width / 2};
    check(std::equal(expected, expected + width, actual), std::format("HDD did not draw {} km", label));
  }
}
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
  data.select_terrain(true, false, flanker::demo_edition::dos);
  check(decode_recording(demo.recording).end_tick == 11424, "demo duration changed");
  simulation::mission_runtime run{data, demo, true};
  flight_view view{data};
  view.detail_distance = 1;
  check_palettes(data, true);
  framebuffer frame;
  view.draw(frame, run);
  auto const sky{view.palette()[frame.pixels[320]]};
  check(sky.blue > 80 && sky.green > 80, "elapsed-time demo rendered as midnight");
  // Native daytime dial face, printed scale and HUD ink at 640x480.
  check(frame.pixels[403 * 640 + 158] == 22 && frame.pixels[403 * 640 + 152] == 15,
    "DOS palette coloured the gauge face or scale with the hillside ramp");
  size_t hud_green{0};
  for(int y{48}; y < 290; ++y) {
    auto const row{std::span{frame.pixels}.subspan(y * 640 + 191, 252)};
    hud_green += static_cast<size_t>(std::count(row.begin(), row.end(), uint8_t{10}));
  }
  check(hud_green > 400, "missing bright green DOS HUD");
  uint32_t su25{0}, x35{0}, sam{0}, first_f15{0};
  std::array<uint32_t, 4> f15_views{};
  constexpr std::array f15_cuts{10013, 10021, 10025, 10030};
  auto next_launch{x35_launches.begin()};
  auto shots{player_shots.begin()};
  int shot_samples{0};
  uint64_t shot_hash{14695981039346656037ULL};
  flanker::bitmap_font const hdd_font{data.cockpit_resources.at("font8x8.fnt")};
  size_t camera_events{0};
  uint64_t trajectory{flanker::demo_reference::initial_hash};
  sample_player(run, trajectory);
  for(auto const &expected : original) {
    while(run.ticks() < expected.tick) {
      tick(run);
      sample_player(run, trajectory);
      if(run.ticks() == 7104) {
        check(run.world().get<int16_t>(0x4631a4) == 320, "demo cockpit look keys inverted");
      }
      bool cut{false};
      for(auto const &event : run.take_events()) {
        if(event.type == simulation::runtime_event::kind::camera_input) {
          ++camera_events;
          cut = true;
        }
        view.event(event);
      }
      int32_t const now{run.ticks()};
      if(shots != player_shots.end() && now >= shots->first) {
        sample_shots(run, shot_samples, shot_hash);
        if(now == shots->end) {
          check(shot_samples == shots->samples && shot_hash == shots->hash,
            std::format("player missile path or lifetime differs from DOS in ticks {} to {}", shots->first, now));
          ++shots;
          shot_samples = 0;
          shot_hash = 14695981039346656037ULL;
        }
      }
      bool const missile_chase{now >= 6336 && now <= 6448};
      bool const outside_flyby{now >= 5332 && now <= 5548};
      bool const tower_landing{now >= 11208 && now <= 11296};
      if(cut || missile_chase || outside_flyby || tower_landing || now == 3507 || now == 7000
        || (now <= 6160 && now % 8 == 0 && view.selected() == flight_camera::cockpit)) {
        view.draw(frame, run);
      }
      if(next_launch != x35_launches.end() && now == next_launch->tick) {
        x35 = check_x35_launch(run, data, *next_launch);
        ++next_launch;
      }
      if(now == 1662 || now == 1737) {
        check(run.world().get<int16_t>(0x4631a0) == (now == 1662 ? -640 : 0)
          && run.world().get<int16_t>(0x4631a4) == (now == 1662 ? -240 : 0),
          "recorded cockpit hat did not look left and down, then return to centre");
      }
      if(now == 735) {
        su25 = flanker::flight_view_probe::subject(view);
        check(view.selected() == flight_camera::outside && su25
          && data.registry.at(run.world().get<uint16_t>(su25 + 0x7f) & 511) == "su25", "takeoff cut missed the Su-25");
      } else if(now == 808) {
        check(view.selected() == flight_camera::outside && flanker::flight_view_probe::subject(view) == su25,
          "cockpit cut lost the previous outside subject");
      } else if(now == 3484) {
        check(run.world().find(11), "F-16 broke up early");
      } else if(now == 3485) {
        check(!run.world().find(11), "F-16 stayed active after its DOS breakup tick");
        for(auto name : {"fd_1", "fd_2", "fd_3", "fd_4"}) {
          active_model(run, data, name);
        }
        auto const scene{run.scene()};
        check(std::ranges::count_if(scene.late, [](auto const &item){
          auto const *a{std::get_if<flanker::actor_view>(&item)};
          return a && a->model == flanker::damage_chip_model && a->random_seed && a->parameters.at(1) == 1;
        }) == 16, "F-16 breakup missed its sixteen new small chips");
      } else if(now == 3507) {
        // The F-16 smoke and trails are in clear sky inside this part of the HUD.
        check(count_ink(frame, 287, 90, 375, 195, 0) >= 15 && count_ink(frame, 287, 90, 375, 195, 7) >= 30
          && count_ink(frame, 287, 90, 375, 195, 8) >= 25, "distant breakup lost smoke or the DOS trail inks");
        check(!run.world().get<uint32_t>(0x481bd6), "cockpit retained the expired contact after the first breakup");
      } else if(now == 6613 || now == 6773 || now == 6915) {
        auto const &w{run.world()};
        auto const mig{w.find(16)};
        int const expected_health{now == 6613 ? 19 : now == 6773 ? 4 : -19};
        check(mig && w.get(mig + 0x83) == expected_health, "MiG damage differs after a recorded hit");
      } else if(now == 7000) {
        check(count_ink(frame, 30, 95, 95, 165, 0) > 400, "missing 7:12 burst to the left of the HUD");
      } else if(now == 7331) {
        auto const &w{run.world()};
        auto const mig{w.find(17)};
        check(mig && w.get<uint32_t>(0x481bd6) == mig, "7:33 cockpit track left the second MiG");
      } else if(now == 3745 || now == 4065) {
        auto const &w{run.world()};
        auto const leader{w.find(12)};
        check(leader && w.get<uint32_t>(leader + 0x24a) == (now == 3745 ? 0U : w.find(6)),
          "Su-25 leader received its surface contact on the wrong tick");
      } else if(now == 3999) {
        auto const &w{run.world()};
        check(w.get(w.find(14) + 0x1e4) == 3 && w.get(w.find(15) + 0x1e4) == 4,
          "Su-25 formation sent its order to the wrong wingman");
      } else if(now == 3840) {
        // The native four-minute cockpit view has the yellow sun in the upper half.
        auto const ink{std::count(frame.pixels.begin(), frame.pixels.begin() + frame.width * 240, 14)};
        check(ink > 300 && ink < 600, "DOS sun missing from the four-minute cockpit view");
      } else if(now == 5120 || now == 6160) {
        check_display_range(frame, hdd_font, now == 5120 ? "64" : "128");
      } else if(now == 5255) {
        auto const &w{run.world()};
        auto const aircraft{w.find(14)};
        check(aircraft && w.get(aircraft + 0x83) == -25
          && w.vector<int32_t>(aircraft + 0x25) == flanker::vector3i{585829, 75073, -1001727},
          "Su-25 missed the impact which produces the 5:40 debris");
      } else if(now == 5336) {
        auto const &w{run.world()};
        auto const wingman{w.find(2)};
        check(view.selected() == flight_camera::outside && wingman && flanker::flight_view_probe::subject(view) == wingman
          && w.vector<int32_t>(wingman + 0x25) == flanker::vector3i{-1280442, 85128, -1582822}
          && w.get(wingman + 0x91) == 667, "wingman missed the DOS rejoin before the 5:30 cut");
        sam = active_model(run, data, "r9m330");
      } else if(now == 5439 || now == 5500) {
        auto const position{now == 5439 ? flanker::vector3i{512791, 32701, -1047939}
          : flanker::vector3i{542930, 65262, -966284}};
        check(view.selected() == flight_camera::outside && flanker::flight_view_probe::subject(view) == sam
          && run.world().find(run.world().get<uint16_t>(sam + 16)) == sam
          && run.world().vector<int32_t>(sam + 0x25) == position,
          "outside camera lost the moving 9M330 before the recorded cut");
      } else if(now == 5456) {
        auto const &w{run.world()};
        auto const &camera{flanker::flight_view_probe::camera(view)};
        check(sam && flanker::flight_view_probe::subject(view) == sam && camera.get(0x482358) == 1269
          && camera.vector<int32_t>(0x51aed0 + 0xb3) == flanker::vector3i{520275, 42274, -1024332},
          "wrong distance or viewpoint along the 9M330 trail");
        int puffs{0};
        bool emitting{false};
        for(auto a{w.get<uint32_t>(0x482450)}; a; a = w.get<uint32_t>(a + 8)) {
          if(w.get<uint32_t>(a) == 0x45e000 && w.get<uint32_t>(a + 0xb7) == sam) {
            emitting = w.get<uint8_t>(a + 0xa2) == 6 && w.get(a + 0xab) == 16
              && w.get<int16_t>(a + 0xbb) == 54 && w.get<int16_t>(a + 0xbd) == 59;
          }
          auto const model{data.registry.find(w.get<uint16_t>(a + 0x7f) & 511)};
          if(model != data.registry.end() && model->second == "expl_05") {
            auto const position{w.vector<int32_t>(a + 0x25)};
            puffs += position == flanker::vector3i{605801, 60217, -993311} || position == flanker::vector3i{645333, 83162, -950806};
          }
        }
        check(emitting && puffs == 2, "5:40 view lost its missile trail or either Su-25 smoke puff");
        for(auto name : {"fd_1", "fd_2", "fd_3", "fd_4"}) {
          active_model(run, data, name);
        }
      } else if(now == 5470) {
        // This strip touches the left edge and the native clipper doubles
        // back along it. The actual HD trail crosses this column at y ~1070.
        framebuffer hd{1920, 1440};
        view.draw(hd, run);
        int const width{count_ink(hd, 180, 1000, 181, 1170, 7)};
        check(width >= 2 && width <= 16, "the clipped 9M330 trail vanished or filled a wedge at the screen edge");
      } else if(now == 5514 || now == 5519) {
        auto const subject{flanker::flight_view_probe::subject(view)};
        auto const &w{run.world()};
        check(view.selected() == flight_camera::outside && subject && (now == 5514 ? subject == w.find(1)
          : data.registry.at(w.get<uint16_t>(subject + 0x7f) & 511) == "x35"), "wrong subject after the 9M330 shot");
      } else if(now == 5533) {
        first_f15 = flanker::flight_view_probe::subject(view);
        check(view.selected() == flight_camera::outside && first_f15
          && data.registry.at(run.world().get<uint16_t>(first_f15 + 0x7f) & 511) == "f15", "5:41 cycle missed the F-15");
      } else if(now == 6647) {
        auto const flash{active_model(run, data, "expl_06")};
        check(run.world().get(flash + 0xaa) == 224, "DOS impact flash has the wrong duration");
      } else if(auto const cut_at{std::find(f15_cuts.begin(), f15_cuts.end(), now)}; cut_at != f15_cuts.end()) {
        auto const subject{flanker::flight_view_probe::subject(view)};
        auto const slot{f15_views.begin() + (cut_at - f15_cuts.begin())};
        check(view.selected() == flight_camera::outside && subject
          && data.registry.at(run.world().get<uint16_t>(subject + 0x7f) & 511) == "f15"
          && (slot != f15_views.begin() || subject == first_f15)
          && std::find(f15_views.begin(), slot, subject) == slot, "10:19 flyby missed a member of the F-15 formation");
        *slot = subject;
      } else if(now == 11216 || now == 11232 || now == 11296) {
        auto const &camera{flanker::flight_view_probe::camera(view)};
        check(view.selected() == flight_camera::tower
          && camera.vector<int32_t>(0x484dd8 + 8) == flanker::vector3i{-1503664, 2144, -1325696}
          && camera.get<int16_t>(0x484dd8 + 20) == (now == 11216 ? 2 : 3), "wrong landing tower position or zoom");
      } else if(now == 6400) {
        // The original chase camera's state four seconds into following the third X35.
        auto const &camera{flanker::flight_view_probe::camera(view)};
        check(camera.get(0x482358) == 640 && camera.vector<int32_t>(0x482418) == flanker::vector3i{250729, 100132, -1999339}
          && camera.vector<int32_t>(0x482424) == flanker::vector3i{1530, -2895, 16042}
          && camera.vector<int32_t>(0x482430) == flanker::vector3i{-301, -16072, -3162}
          && camera.vector<int32_t>(0x48243c) == flanker::vector3i{43, -88, 435}, "6:40 chase framing differs from DOS");
      } else if(now == 6336 || now == 6448) {
        check(view.selected() == flight_camera::stores_chase && x35 && flanker::flight_view_probe::subject(view) == x35,
          "6:43 camera missed the third X35");
        if(now == 6448) {
          check(run.world().vector<int32_t>(x35 + 0x25) == flanker::vector3i{253715, 91976, -1976472},
            "X35 differs from its DOS position at 6:43");
          check(run.world().vector<int32_t>(x35 + 0x43) == run.world().vector<int32_t>(x35 + 0x25),
            "6:43 chase view drew the missile ahead of its DOS position");
          // All 640 x 18 indexed pixels of the original recording's 6:43 status strip.
          uint64_t strip{14695981039346656037ULL};
          for(auto const pixel : std::span{frame.pixels}.last(640 * 18)) {
            strip = (strip ^ pixel) * 1099511628211ULL;
          }
          check(strip == 0x2e8f2772df07d469ULL, std::format("6:43 status strip differs from DOS ({:016x})", strip));
        }
      }
    }
    auto const &world{run.world()};
    check(world.vector<int32_t>(0x481d75) == expected.position
      && world.get(0x481de1) == expected.speed && world.get(0x482074) == expected.mass,
      std::format("DOS demo flight differs at tick {}", expected.tick));
    check(!run.player_crashed(), "demo player crashed");
  }
  while(run.ticks() < 11424 && !run.replay_finished()) {
    tick(run);
    sample_player(run, trajectory);
    run.take_events();
  }
  tick(run); // Consume the end marker after the final mission tick.
  check(run.replay_finished() && run.ticks() == 11424 && run.telemetry().speed == 0 && !run.player_crashed(),
    "demo did not finish parked");
  check(trajectory == flanker::demo_reference::dos_trajectory, "player trajectory differs from the DOS recording");
  check(shots == player_shots.end(), "showcase ended before all ten player missile paths were checked");
  check(next_launch == x35_launches.end(), "DOS showcase finished before the fourth X35 launch");
  auto const ship{run.world().find(4)};
  check(ship && run.world().get(ship + 0x83) == 200, "ship lost health during the DOS showcase");
  check(camera_events > 20, "recorded view changes missing");
  check(!run.can_save_recording(), "demo-specific state would be lost in retail recording export");
  {
    simulation::mission_runtime manual_view{data, demo, true};
    manual_view.key(0x48);
    while(manual_view.ticks() < 1662) {
      tick(manual_view);
    }
    check(manual_view.world().get<int16_t>(0x4631a0) == 0 && manual_view.world().get<int16_t>(0x4631a4) == 160,
      "the recorded hat overrode the manual cockpit view");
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
  check_palettes(data, false);
  auto mission{decode_mission(read_file(assets / "mission/t_freef.mis"))};
  check(mission.flight_model == flight::model::retail && mission.showcase == flanker::demo_edition::none, "retail default changed");
  simulation::mission_runtime retail{data, mission};
  mission.flight_model = flight::model::dos_demo;
  simulation::mission_runtime earlier{data, mission};
  check(!earlier.world().dos_demo(), "flight-model option changed world rules");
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
