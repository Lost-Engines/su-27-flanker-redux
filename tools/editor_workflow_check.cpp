#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <iostream>
#include "platform/mission_editor.h"
#include "platform/user_files.h"

namespace {
void require(bool const value, char const *const message) {
  if(!value) {
    throw std::runtime_error{message};
  }
}
auto region_hash(flanker::framebuffer const &frame, std::array<flanker::rgb, 256> const &palette, flanker::gui::rectangle r)->uint64_t {
  uint64_t hash{14695981039346656037ULL};
  for(int y{r.y}; y < r.y + r.height; ++y) {
    for(int x{r.x}; x < r.x + r.width; ++x) {
      auto const &c{palette[frame.pixels.at(static_cast<size_t>(y * frame.width + x))]};
      for(auto channel : {c.red, c.green, c.blue}) {
        hash = (hash ^ channel) * 1099511628211ULL;
      }
    }
  }
  return hash;
}
void press_control(flanker::mission_editor &editor, int id) {
  require(editor.active_dialog() != nullptr, "expected an open editor dialog");
  auto const &d{*editor.active_dialog()};
  auto const r{d.rect(d.get(id))};
  flanker::gui::input e;
  e.clicked = true;
  e.x = r.x + 3;
  e.y = r.y + 3;
  editor.update(e);
}
void airfield_checks(flanker::game_data const &data, std::filesystem::path const &assets) {
  flanker::mission_editor editor{data, {}, true, assets};
  flanker::game_settings settings;
  editor.configure(&settings);
  flanker::framebuffer frame;
  auto const palette{editor.palette()};
  // The same 21x21 regions in the DOS 1.1 planner, captured with each overlay setting.
  std::array<flanker::point2s, 6> const centres{{{267, 141}, {280, 234}, {319, 249}, {439, 215}, {549, 194}, {270, 306}}};
  using hashes = std::array<uint64_t, 6>;
  hashes const empty{0xc2f029c6afc579a5, 0x6adf8bcbb19340b1, 0x8cc0d47948aff625, 0x35ca1262910b1505, 0x3933f721c5b11661, 0xaaa28d9ba1c97225};
  hashes const runways{0x8a94495e88cb83d3, 0x59d64550c5456377, 0x9f1c6db52090a563, 0xa0e63f7240c2cd67, 0x8f5db0ecdb7f726f, 0xc57717a2869ad253};
  auto expect{[&](hashes const &expected, char const *scene){
    editor.draw(frame);
    for(size_t i{0}; i < centres.size(); ++i) {
      auto const &p{centres[i]};
      auto const actual{region_hash(frame, palette, {p[0] - 10, p[1] - 10, 21, 21})};
      if(actual != expected[i]) {
        throw std::runtime_error{std::format("{} at {},{}: got {:016x}, expected {:016x}", scene, p[0], p[1], actual, expected[i])};
      }
    }
  }};
  auto key{[&](int code, bool ctrl = false, bool alt = false){
    flanker::gui::input e;
    e.keys.push_back(code);
    e.ctrl = ctrl;
    e.alt = alt;
    editor.update(e);
  }};
  auto filters{[&]{
    key(GLFW_KEY_H, true);
    auto *d{editor.active_dialog()};
    require(d && d->id == 104, "Ctrl+H did not open Hide Objects");
    return d;
  }};

  expect(empty, "fresh editor");
  auto *d{filters()};
  require(!d->get(3009).checked && !d->get(3002).enabled && !d->get(1071).enabled, "wrong visibility controls on a blank map");
  press_control(editor, 3009);
  require(d->get(3009).checked && d->get(1071).enabled, "clicking Airfields did not enable Apply");
  press_control(editor, 2);
  expect(empty, "closing an unapplied filter");

  d = filters();
  d->set_focus(3000);
  key(GLFW_KEY_DOWN); // Russia
  key(GLFW_KEY_F, false, true);
  key(GLFW_KEY_ENTER); // Apply is the dialog's default button.
  require(editor.active_dialog() && d->get(3009).checked && !d->get(1071).enabled, "keyboard Apply did not commit the overlay");
  d->set_focus(3000);
  key(GLFW_KEY_UP); // All
  require(d->get(3009).checked, "Airfields changed with the Side selector");
  key(GLFW_KEY_ESCAPE);
  expect(runways, "blank map with Airfields");
  editor.command(57600);
  expect(runways, "New with Airfields enabled");

  auto endpoints{empty};
  endpoints[2] = 0xbb3c46c075a1e966; // landing
  endpoints[5] = 0xc4d0f4c222c37052; // takeoff
  auto both{runways};
  both[2] = endpoints[2];
  both[5] = endpoints[5];
  editor.open(assets / "mission/t_ftoff.mis");
  expect(both, "T_FTOFF routes over Airfields");
  filters();
  press_control(editor, 3009);
  press_control(editor, 1071);
  key(GLFW_KEY_ESCAPE);
  expect(endpoints, "T_FTOFF routes only");

  editor.open(assets / "mission/t_rwy.mis");
  hashes const runway_training{0xaf9172f39e2f3e14, 0x7b58e34bda711861, 0x387e221666579d5c, 0xb0256beb1ab4905e, 0x51c39591f7f4587f, 0x29001cb53e272987};
  expect(runway_training, "T_RWY routes only");
  d = filters();
  press_control(editor, 3009);
  d->set_focus(3000);
  key(GLFW_KEY_DOWN);
  key(GLFW_KEY_ESCAPE);
  // Four unused airfields make the overlay visible in this mission.
  editor.open(assets / "mission/t_ftoff.mis");
  expect(both, "Airfields after changing Side");
  editor.open(assets / "mission/t_rwy.mis");
  expect(runway_training, "T_RWY routes over Airfields on opening the mission");
  d = filters();
  press_control(editor, 3002); // hide Russian flights
  press_control(editor, 1071);
  d->set_focus(3000);
  key(GLFW_KEY_UP);
  require(d->get(3002).mixed, "All did not reflect a partially hidden group of flights");
  press_control(editor, 3009);
  press_control(editor, 1071);
  require(d->get(3002).mixed, "applying Airfields overwrote an unrelated country filter");
  press_control(editor, 3013); // Hide All
  press_control(editor, 1071);
  key(GLFW_KEY_ESCAPE);
  expect(empty, "Hide All");
  editor.open(assets / "mission/t_ftoff.mis");
  expect(endpoints, "opening another mission after Hide All");
  filters();
  press_control(editor, 3007); // Show All
  press_control(editor, 1071);
  key(GLFW_KEY_ESCAPE);
  expect(both, "Show All");

  // S_LEAD_7 has six Ukrainian flights saved with the ordinary hide flag.
  filters();
  for(int const id : {3009, 3014, 3015}) {
    press_control(editor, id);
  }
  press_control(editor, 1071);
  key(GLFW_KEY_ESCAPE);
  editor.open(assets / "mission/s_lead_7.mis");
  hashes lead_training{0x3ec9afabb5a05ee4, 0x044023e6bd3af7c9, 0x3bac2cf10d3dff89, 0x35ca1262910b1505, 0x3933f721c5b11661, 0xf382294692db0718};
  expect(lead_training, "S_LEAD_7 authored visibility");
  d = filters();
  d->set_focus(3000);
  key(GLFW_KEY_DOWN);
  key(GLFW_KEY_DOWN); // Ukraine
  require(d->get(3002).enabled && !d->get(3002).checked && !d->get(3002).mixed, "file-hidden flights were shown as visible");
  key(GLFW_KEY_UP);
  key(GLFW_KEY_UP); // All
  press_control(editor, 3007);
  for(int const id : {3009, 3014, 3015}) {
    press_control(editor, id);
  }
  press_control(editor, 1071);
  key(GLFW_KEY_ESCAPE);
  // DOS clips route lines to the exposed rectangle when the dialog closes.
  // Compare with its full redraw of the same mission with those units visible.
  lead_training[0] = 0xdfdd10fa4fa71237;
  lead_training[3] = 0xaa1d04fd2a98744d;
  expect(lead_training, "S_LEAD_7 after showing hidden units");
  require(!editor.modified(), "changing visibility marked the mission as edited");
}
void map_checks(flanker::game_data const &data, std::filesystem::path const &assets, std::filesystem::path const &captures) {
  using flanker::encode_mission;
  using flanker::framebuffer;
  using flanker::game_settings;
  using flanker::mission_editor;
  using flanker::point2s;
  mission_editor editor{data, {}, true, assets};
  game_settings settings;
  editor.configure(&settings);
  framebuffer frame;
  editor.open(assets / "mission/t_ftoff.mis");
  editor.draw(frame);
  auto capture{[&](char const *name){
    if(!captures.empty()) {
      std::filesystem::create_directories(captures);
      editor.draw(frame);
      frame.save_ppm(captures / (std::string{name} + ".ppm"), editor.palette());
    }
  }};
  capture("map-takeoff");
  auto const original{editor.value()};
  auto const map{frame.pixels};
  // Native DOSBox T_FTOFF.MIS map coordinates: takeoff, two turns, landing.
  for(auto const p : {point2s{270, 306}, point2s{322, 325}, point2s{353, 301}, point2s{319, 249}}) {
    require(frame.pixels.at(static_cast<size_t>(p[1] * 640 + p[0])) == settings.side_colours[5] || frame.pixels.at(static_cast<size_t>(p[1] * 640 + p[0])) == flanker::gui::black, "waypoint is missing from the original DOS map position");
  }
  // RGB hashes from the independent DOSBox capture, including each marker's
  // background and route segment. These also catch palette and scaling drift.
  auto const palette{editor.palette()};
  std::array<flanker::gui::rectangle, 4> const regions{{{260, 296, 21, 21}, {309, 239, 21, 21}, {315, 318, 15, 14}, {346, 294, 15, 15}}};
  std::array<uint64_t, 4> const hashes{0xc4d0f4c222c37052ULL, 0xbb3c46c075a1e966ULL, 0x54f535f281963a4dULL, 0xdcd5104df8cbdcb0ULL};
  for(size_t i{0}; i < regions.size(); ++i) {
    require(region_hash(frame, palette, regions[i]) == hashes[i], "map marker pixels differ from the original DOS capture");
  }
  // Sample the whole map as well: correct route coordinates alone cannot catch
  // distant terrain disappearing when narrowed to the flight renderer's range.
  std::array<std::string_view, 9> const sea{"10000000111", "11110101111", "11100011111", "11000001000", "11110001111", "11110111111", "11111111111", "11111111111", "11111111111"};
  for(size_t row{0}; row < sea.size(); ++row) {
    for(size_t col{0}; col < sea[row].size(); ++col) {
      auto const &c{palette[frame.pixels.at((50 + row * 50) * 640 + 100 + col * 50)]};
      require((c.red > 0) == (sea[row][col] == '1'), "full-map land/sea sample differs from the DOS capture");
    }
  }
  flanker::gui::input e;
  e.x = 400;
  e.y = 400;
  e.clicked = e.down = true;
  e.time = 2;
  editor.update(e);
  e.clicked = e.down = false;
  editor.update(e);
  editor.draw(frame);
  require(!editor.active_dialog() && !editor.modified(), "blank map click changed the mission or opened properties");
  require(std::equal(map.begin() + 16 * 640, map.end(), frame.pixels.begin() + 16 * 640), "blank map click hid or changed a route");
  require(!std::equal(map.begin(), map.begin() + 16 * 640, frame.pixels.begin()), "moving over the map did not show coordinates");
  capture("map-coordinates");
  e.x = 180;
  e.y = 6;
  editor.update(e);
  editor.draw(frame);
  require(std::equal(map.begin(), map.begin() + 16 * 640, frame.pixels.begin()), "menu bar did not return when the pointer left the map");
  e.x = 322;
  e.y = 325;
  e.down = e.clicked = true;
  e.time = 3;
  editor.update(e);
  require(editor.active_dialog() && editor.active_dialog()->id == 113, "waypoint click opened aircraft properties instead of waypoint properties");
  require(editor.active_dialog()->definition.title == "Waypoint 1: Su-27", "waypoint number or aircraft name does not match the original");
  require(editor.active_dialog()->get(3121).value == "2000" && editor.active_dialog()->get(3123).value == "800", "waypoint dialog did not read its selected route point");
  e.down = e.clicked = false;
  editor.update(e);
  require(!editor.modified() && encode_mission(editor.value()) == encode_mission(original), "waypoint selection modified the mission");
  capture("map-waypoint");
  e.down = e.clicked = true;
  e.time = 3.1;
  editor.update(e);
  require(editor.active_dialog() && editor.active_dialog()->id == 113, "waypoint double click opened aircraft properties");
  e.clicked = false;
  e.x += 20;
  e.y -= 10;
  editor.update(e);
  e.down = false;
  editor.update(e);
  auto const changed{editor.value().aircraft.front().route[1].position};
  require(editor.modified() && changed[2] > original.aircraft.front().route[1].position[2] && changed[0] > original.aircraft.front().route[1].position[0], "waypoint drag did not follow the mouse east/north");
  require(changed[1] == original.aircraft.front().route[1].position[1], "map drag changed waypoint altitude");
  require(editor.active_dialog() && editor.active_dialog()->id == 113, "waypoint information disappeared after dragging");
  capture("map-dragged");
  // Empty clicks deselect the waypoint, but the route must remain visible.
  e.x = 400;
  e.y = 450;
  e.down = e.clicked = true;
  e.time = 4;
  editor.update(e);
  e.down = e.clicked = false;
  editor.update(e);
  editor.command(32715);
  require(!editor.active_dialog(), "empty map click did not deselect the waypoint");
  capture("map-deselected");
  e.x = 342;
  e.y = 315;
  e.clicked = true;
  e.time = 5;
  editor.update(e);
  require(editor.active_dialog() && editor.active_dialog()->id == 113, "dragged waypoint cannot be selected again");
  editor.command(32715);
  require(editor.active_dialog() && editor.active_dialog()->id == 101, "aircraft properties command stopped working");
  capture("map-aircraft");
  editor.command(57643);
  require(encode_mission(editor.value()) == encode_mission(original), "one Undo did not restore a complete waypoint drag");
  editor.open(assets / "mission/t_ftoff.mis");
  editor.command(608);
  editor.command(611);
  editor.draw(frame);
  require(std::equal(map.begin() + 16 * 640, map.end(), frame.pixels.begin() + 16 * 640), "100% map button did not restore the original map extent");
  editor.open(assets / "mission/general1.mis");
  editor.draw(frame);
  capture("map-general1");
  // The DOSBox map contains crowded ship, airfield and vehicle markers and two target flags.
  auto const observer_map{region_hash(frame, palette, {56, 16, 584, 464})};
  require(observer_map == 0x1d5549b5a9d49761ULL, "GENERAL1 map differs from DOS");
  editor.command(32718);
  auto *display{editor.active_dialog()};
  require(display && !display->get(3014).checked && !display->get(3015).checked, "range rings enabled by default");
  press_control(editor, 3014);
  press_control(editor, 3015);
  press_control(editor, 1071);
  press_control(editor, 2);
  editor.draw(frame);
  require(std::ranges::find(frame.pixels, 12) != frame.pixels.end() &&
          std::ranges::find(frame.pixels, 14) != frame.pixels.end(), "enabling the range overlays did not draw both rings");
  flanker::gui::input fly;
  fly.clicked = true;
  fly.x = 41;
  fly.y = 47;
  require(editor.update(fly) == mission_editor::action::fly, "Fly button rejected the observer mission");
  fly = {};
  fly.ctrl = true;
  fly.keys = {GLFW_KEY_F};
  require(editor.update(fly) == mission_editor::action::fly, "Ctrl+F rejected the observer mission");
  std::cout << "DOS map placement and waypoint interactions passed\n";
}

void mig29_planner_checks(flanker::game_data const &data, std::filesystem::path const &assets) {
  auto const path{assets / "mission/t_ftoff.mis"};
  auto saved{flanker::decode_mission(flanker::read_file(path))};
  saved.mig29_mod = true;
  flanker::mission_editor editor{data, saved, false, assets};
  auto const waypoint_title{[](flanker::mission_editor &planner){
    flanker::gui::input click;
    click.x = 322;
    click.y = 325;
    click.down = click.clicked = true;
    click.time = 3;
    planner.update(click);
    click.down = click.clicked = false;
    planner.update(click);
    auto const *dialog{planner.active_dialog()};
    require(dialog && dialog->id == 113, "MiG planner check could not open the waypoint");
    return dialog->definition.title;
  }};
  require(waypoint_title(editor) == "Waypoint 1: MiG-29", "saved mission did not open with the MiG catalogue");
  editor.open(path);
  require(waypoint_title(editor) == "Waypoint 1: Su-27", "opening a stock mission retained the MiG catalogue");

  flanker::mission_editor mod{data, {}, true, assets, true};
  require(mod.value().mig29_mod, "new planner mission lost the command-line conversion");
  mod.open(path);
  require(waypoint_title(mod) == "Waypoint 1: MiG-29", "command-line conversion was lost when opening a mission");
}

void recording_checks(flanker::game_data const &data, std::filesystem::path const &assets) {
  using flanker::decode_mission;
  using flanker::encode_mission;
  using flanker::mission_editor;
  using flanker::read_file;
  auto const source{read_file(assets / "mission/air1.trk")};
  auto const track{decode_mission(source)};
  mission_editor editor{data, track, false, assets};
  require(encode_mission(editor.value()) == source, "planner constructor changed a recorded mission");
  editor.open(assets / "mission/air1.trk");
  require(encode_mission(editor.value()) == source, "planner open discarded recording or changed original weather/format");
  editor.command(32722);
  require(editor.update(flanker::gui::input{}) == mission_editor::action::replay, "Play did not launch a loaded track");
  editor.command(57601);
  auto *d{editor.active_dialog()};
  auto const &all{d->get(3171).items};
  require(std::ranges::find(all, std::string{"air1.mis"}) != all.end() && std::ranges::find(all, std::string{"air1.trk"}) != all.end(), "browser omitted mission or demo extension");
  d->set_focus(3173);
  flanker::gui::input down;
  down.keys = {GLFW_KEY_DOWN};
  editor.update(down);
  d = editor.active_dialog();
  auto const &demos{d->get(3171).items};
  require(d->get(3173).selection == 1 && std::ranges::find(demos, std::string{"air1.mis"}) == demos.end(), "demo filter includes an unrecorded mission");
  auto const row{std::ranges::find(demos, std::string{"air1.trk"})};
  require(row != demos.end(), "demo filter omitted supplied track");
  auto const index{std::distance(demos.begin(), row)};
  d->set_focus(3171);
  for(int i{0}; i < index; ++i) {
    editor.update(down);
  }
  require(d->get(3175).value == "Airmanship", "track title was not previewed");
  d->set_focus(561);
  flanker::gui::input run;
  run.keys = {GLFW_KEY_ENTER};
  require(editor.update(run) == mission_editor::action::replay, "Run flew the initial mission instead of playing its recording");
  require(encode_mission(editor.value()) == source, "Run changed recorded inputs or initial mission state");
  // Source media contains three incomplete bonus tracks. Report each through
  // the normal editor error dialog before handing anything to the simulation.
  for(auto path : {"bonus/missions/dogfight/me73s27.trk", "bonus/missions/flying/spd_rec.trk", "bonus/missions/flying/wes's.trk"}) {
    editor.open(assets / "mission" / path);
    flanker::gui::input play;
    play.ctrl = true;
    play.keys = {GLFW_KEY_Y};
    require(editor.update(play) == mission_editor::action::none && editor.active_dialog(), "incomplete original recording reached the flight loop");
  }
  std::cout << "Supplied demo browsing, unchanged recording state, Run/Play and malformed track handling passed\n";
}

} // anonymous namespace
auto main(int const argc, char const *const *const argv)->int {
  try {
    if(argc < 2 || argc > 3) {
      throw std::invalid_argument{"expected ASSETS [CAPTURE_DIRECTORY]"};
    }
    flanker::game_data const data{argv[1]};
    recording_checks(data, std::filesystem::absolute(argv[1]));
    mig29_planner_checks(data, argv[1]);
    airfield_checks(data, argv[1]);
    map_checks(data, argv[1], argc == 3 ? std::filesystem::path{argv[2]} : std::filesystem::path{});
    flanker::mission empty;
    flanker::mission_editor editor{data, empty, true, argv[1]};
    flanker::framebuffer frame;
    flanker::game_settings settings;
    editor.configure(&settings);
    auto capture{[&](char const *name){
      if(argc == 3) {
        std::filesystem::create_directories(argv[2]);
        editor.draw(frame);
        frame.save_ppm(std::filesystem::path{argv[2]} / (std::string{name} + ".ppm"), editor.palette());
      }
    }};
    auto accept{[&]{
      flanker::gui::input e;
      e.keys = {GLFW_KEY_ENTER};
      auto *d{editor.active_dialog()};
      d->set_focus(1);
      editor.update(e);
    }};
    auto cancel{[&]{
      flanker::gui::input e;
      e.keys = {GLFW_KEY_ESCAPE};
      editor.update(e);
    }};
    auto edit{[&](int id, std::string const &value){
      auto &c{editor.active_dialog()->get(id)};
      c.value = value;
      c.modified = true;
    }};
    require(editor.value().aircraft.empty(), "new mission must start empty like SCE");
    capture("workspace");
    editor.command(57601);
    editor.command(57665);
    require(editor.update(flanker::gui::input{}) == flanker::mission_editor::action::quit, "application close was swallowed by the startup file dialog");
    flanker::gui::input toolbar;
    toolbar.clicked = true;
    toolbar.x = 14;
    toolbar.y = 75;
    editor.update(toolbar);
    require(editor.active_dialog() && editor.active_dialog()->id == 117, "DOS toolbox Open button has the wrong hit area");
    capture("startup");
    cancel();
    toolbar.x = 40;
    toolbar.y = 48;
    require(editor.update(toolbar) == flanker::mission_editor::action::none, "empty mission launched from the disabled toolbox button");

    editor.command(32719);
    edit(1011, "Discarded title");
    cancel();
    require(editor.value().title.empty(), "Cancel changed mission title");
    editor.command(32719);
    edit(1011, "Planner workflow");
    edit(1012, "A mission authored through the recovered SCE controls.");
    capture("briefing");
    accept();
    require(editor.value().title == "Planner workflow", "briefing title was not applied");
    editor.command(601);
    flanker::gui::input click;
    click.x = 400;
    click.y = 430;
    click.clicked = true;
    click.time = 1;
    editor.update(click);
    require(editor.value().aircraft.size() == 1, "aircraft planning tool did not place a flight");
    require(editor.value().aircraft.front().start_tick == 0, "new aircraft must start at the mission clock, not twelve hours later");
    require(editor.value().aircraft.front().route.size() == 1, "first placement must create only waypoint zero");
    click.x = 480;
    click.y = 360;
    click.time = 1.5;
    editor.update(click);
    require(editor.value().aircraft.front().route.size() == 2, "placement click did not append route point");
    cancel();
    editor.command(32715);
    require(editor.active_dialog()->id == 101, "aircraft properties did not open");
    auto &leader{editor.active_dialog()->get(905)};
    leader.selection = 4;
    leader.modified = true;
    auto &wing{editor.active_dialog()->get(902)};
    wing.selection = 2;
    wing.modified = true;
    capture("aircraft");
    cancel();
    require(editor.value().aircraft.front().wing_size_index == 2, "wing-size combo did not update the mission");
    editor.command(32715);
    auto &airframe{editor.active_dialog()->get(901)};
    airframe.selection = flanker::f15_aircraft_type;
    airframe.modified = true;
    cancel();
    require(editor.value().aircraft.front().skills[0] == 4, "changing to an F-15 removed the player");
    editor.command(32715);
    auto *d{editor.active_dialog()};
    require(d->get(901).selection == flanker::f15_aircraft_type && d->get(905).items.back() == "Me"
      && d->get(906).items.back() != "Me", "F-15 player assignment missing in the planner");
    auto const payload_button{d->rect(d->get(632))};
    click.x = payload_button.x + 5;
    click.y = payload_button.y + 5;
    click.time = 2;
    editor.update(click);
    require(editor.active_dialog()->id == 114, "payload button did not open native payload layout");
    require(!editor.active_dialog()->get(3145).value.empty(), "empty aircraft weight missing");
    capture("payload");
    cancel();
    editor.command(32841);
    press_control(editor, 10115);
    editor.active_dialog()->set_focus(1002);
    flanker::gui::input down;
    down.keys = {GLFW_KEY_DOWN};
    editor.update(down);
    require(settings.units[2] == 1, "altitude units did not change");
    cancel();
    require(settings.units[2] == 0, "Cancel did not restore preferences");
    require(!settings.smooth && settings.mirrors && settings.detail_distance == 12.0, "new settings should use Flat, mirrors and 12x detail");
    editor.command(32841);
    capture("graphics");
    editor.active_dialog()->set_focus(1510);
    flanker::gui::input up;
    up.keys = {GLFW_KEY_UP};
    editor.update(up);
    require(settings.detail_distance == 10.0, "graphics distance combo did not apply immediately");
    cancel();
    require(settings.detail_distance == 12.0, "Cancel failed to restore detail distance");
    editor.command(32841);
    editor.active_dialog()->set_focus(1510);
    editor.update(up);
    accept();
    require(settings.detail_distance == 10.0 && flanker::load_settings().detail_distance == 10.0, "graphics distance was not saved");
    settings.detail_distance = 6.25;
    flanker::save_settings(settings);
    editor.command(32841);
    auto const &distance{editor.active_dialog()->get(1510)};
    require(distance.items.at(static_cast<size_t>(distance.selection)).starts_with("6.25x"), "custom command-line distance missing from graphics menu");
    press_control(editor, 10115);
    press_control(editor, 10129);
    accept();
    require(flanker::load_settings().detail_distance == 6.25, "changing preferences tabs lost custom distance");
    editor.command(32737);
    edit(1100, "9999");
    accept();
    require(editor.active_dialog() && !editor.active_dialog()->notice.empty(), "invalid pressure accepted");
    cancel();
    editor.command(32737);
    edit(1002, "25");
    capture("weather");
    accept();
    require(!editor.active_dialog(), "weather did not accept valid values");
    editor.command(32713);
    d = editor.active_dialog();
    d->get(1053).selection = 2;
    edit(1059, "secret");
    accept();
    require(editor.value().header[11] == 2, "classification did not apply");
    editor.command(32719);
    require(!editor.active_dialog()->get(1011).enabled, "classified briefing is editable");
    cancel();
    editor.command(32712);
    edit(1059, "wrong");
    accept();
    require(editor.value().header[11] == 2 && editor.active_dialog(), "incorrect declassification password accepted");
    edit(1059, "secret");
    accept();
    require(editor.value().header[11] == 0, "correct declassification password rejected");
    auto const saved_name{"workflow-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".mis"};
    editor.command(57604);
    edit(3170, saved_name);
    capture("save");
    accept();
    if(editor.active_dialog()) {
      throw std::runtime_error{"mission save failed: " + editor.active_dialog()->notice};
    }
    require(!editor.modified(), "mission remained modified after saving");
    auto const path{flanker::user_data_directory() / "missions" / saved_name};
    auto const saved{flanker::decode_mission(flanker::read_file(path))};
    require(saved.title == editor.value().title && saved.aircraft.size() == 1, "saved mission did not round-trip");
    editor.command(32719);
    edit(1011, "Updated saved mission");
    accept();
    editor.command(57603);
    require(!editor.active_dialog() && !editor.modified(), "saving changes to an existing mission failed");
    require(flanker::decode_mission(flanker::read_file(path)).title == "Updated saved mission", "replacement save retained old mission data");
    editor.command(57601);
    capture("open");
    cancel();
    flanker::gui::input launch;
    launch.ctrl = true;
    launch.keys = {GLFW_KEY_F};
    require(editor.update(launch) == flanker::mission_editor::action::fly, "Ctrl+F did not start selected player flight");
    editor.command(615);
    capture("preview");
    auto const &preview_names{editor.active_dialog()->get(1013).items};
    require(preview_names.size() >= 5 && preview_names[0] == "A-50" && preview_names[1] == "F-15" && preview_names[2] == "F-16" && preview_names[3] == "Il-76" && preview_names[4] == "MiG-23", "preview list differs from the native sorted catalogue");
    editor.draw(frame);
    auto const stopped{frame.rgba(editor.palette())};
    flanker::gui::input later;
    later.time = 100;
    editor.update(later);
    editor.draw(frame);
    require(frame.rgba(editor.palette()) == stopped, "preview rotates before Play is selected");
    auto const preview_rect{editor.active_dialog()->rect(editor.active_dialog()->get(1104))};
    require(frame.pixels.at(static_cast<size_t>((preview_rect.y + 1) * 640 + preview_rect.x + 1)) == 170, "aircraft preview does not use the original sky palette");
    require(editor.active_dialog()->get(1013).items.size() >= 30, "native preview aircraft catalogue missing");
    editor.draw(frame);
    require(!editor.active_dialog()->get(1011).value.empty(), "encyclopedia information missing");
    cancel();
    std::filesystem::remove(path);
    cancel();
    auto const before{flanker::encode_mission(editor.value())};
    editor.command(601);
    cancel();
    require(flanker::encode_mission(editor.value()) == before, "cancelled unplaced aircraft changed the mission");
    editor.command(32719);
    edit(1011, "Unsaved close check");
    accept();
    editor.command(57665);
    require(editor.active_dialog() && editor.active_dialog()->id == 120, "closing a dirty mission did not offer Save/Discard/Cancel");
    cancel();
    require(editor.modified(), "cancelled close lost unsaved changes");
    editor.command(32737);
    editor.command(57665);
    require(editor.active_dialog() && editor.active_dialog()->id == 120, "application close through a modal dialog bypassed unsaved changes");
    editor.command(57665);
    require(editor.active_dialog() && editor.active_dialog()->id == 120 && editor.modified(), "repeated close discarded unsaved changes");
    cancel();
    require(editor.value().title == "Unsaved close check", "cancelled application close changed the mission");
    editor.command(57665);
    auto const save_button{editor.active_dialog()->rect(editor.active_dialog()->get(1054))};
    flanker::gui::input save_close;
    save_close.clicked = true;
    save_close.x = save_button.x + 3;
    save_close.y = save_button.y + 3;
    require(editor.update(save_close) == flanker::mission_editor::action::quit, "Save did not complete the application close");
    require(flanker::decode_mission(flanker::read_file(path)).title == "Unsaved close check", "close did not save the modified mission");
    std::filesystem::remove(path);
    editor.command(32719);
    edit(1011, "Discard close check");
    accept();
    editor.command(57665);
    flanker::gui::input discard;
    discard.keys = {GLFW_KEY_ENTER};
    editor.active_dialog()->set_focus(1);
    require(editor.update(discard) == flanker::mission_editor::action::quit, "Discard did not complete the application close");
    std::cout << "Original planner workflow passed: blank mission, briefing, aircraft, payload, weather validation, classification, password rejection, save/load and flight launch\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
