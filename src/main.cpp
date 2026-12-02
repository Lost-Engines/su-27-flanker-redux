#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include "platform/audio_output.h"
#include "platform/command_line.h"
#include "platform/data_directory.h"
#include "platform/debrief_menu.h"
#include "platform/mission_editor.h"
#include "platform/network_menu.h"
#include "platform/opengl_scene.h"
#include "platform/settings.h"
#include "platform/user_files.h"
#include "platform/window.h"
#include "render/flight_view.h"
#include "render/models.h"
#include "render/raster.h"
#include "render/video.h"
#include "render/world.h"
#include "resources/font.h"
#include "resources/mission.h"
#include "resources/validation.h"
#include "simulation/mission_preparation.h"

namespace {
int usage_error(std::string_view message) {
  std::cerr << "Command-line error: " << message << '\n';
  return EXIT_FAILURE;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  std::string capture;
  std::string selected{"su27"};
  int scale{0};
  bool fullscreen{false};
  int frame_limit{0};
  flanker::video_options video;
  int fragment_multiplier{flanker::default_damage_fragment_multiplier};
  bool check_data{false};
  bool model_view{false};
  bool flight_mode{true};
  bool no_sound{false};
  bool direct_mission{false};
  bool mirrors{false};
  bool replay{false};
  bool mig29_mod{false};
  bool f15{false};
  auto showcase{flanker::demo_edition::none};
  auto const select_demo{[&](flanker::demo_edition edition){
    if(showcase != flanker::demo_edition::none && showcase != edition) {
      throw std::invalid_argument{"choose either --demo-dos or --demo-win"};
    }
    showcase = edition;
    direct_mission = flight_mode = replay = true;
  }};
  bool mission_option{false};
  bool inspector_option{false};
  std::optional<flanker::flight::model> flight_model;
  std::optional<flanker::flight::waypoint_steering> waypoint_steering;
  auto palette{flanker::palette_source::automatic};
  std::string mission_name{"t_freef.mis"};
  std::optional<flanker::follow_selector> follow;
  bool list_follow{false};
  std::optional<bool> smooth;
  std::optional<flanker::peer_options> command_network;
  uint16_t network_port{10325};
  uint16_t local_port{10325};
  std::string bind_address;
  auto const select_network{[&](bool host, std::string const &server){
    if(command_network) throw std::invalid_argument{"choose either --host or --join"};
    command_network.emplace();
    command_network->host = host;
    command_network->server = server;
    direct_mission = true;
  }};
  auto const port_value{[](int port, bool allow_zero){
    if(port < (allow_zero ? 0 : 1) || port > 65535) throw std::invalid_argument{"invalid UDP port"};
    return static_cast<uint16_t>(port);
  }};
  auto const select_mission{[&](std::string const &file){
    mission_name = file;
    mission_option = direct_mission = true;
  }};

  bool help{false};
  boost::program_options::options_description cli{"Options", 100};
  cli.add_options()
    ("help", boost::program_options::bool_switch(&help), "Show these options")
    ("check-data", boost::program_options::bool_switch(&check_data), "Validate bundled resources and exit")
    ("mission", boost::program_options::value<std::string>()->value_name("FILE")->notifier(select_mission),
      "Launch a mission directly")
    ("mig-29", boost::program_options::bool_switch(&mig29_mod), "Use Vladimir Kazakov's MiG-29 conversion for retail missions and recordings")
    ("f-15", boost::program_options::bool_switch(&f15), "Fly an F-15 in the selected mission (default: free flight)")
    ("follow", boost::program_options::value<std::string>()->value_name("[VIEW:]N")->notifier([&](std::string const &s){
      follow = flanker::parse_follow_selector(s);
      direct_mission = true;
    }), "Start on object N from --list-follow, or a view subject such as F6:3 (one-based)")
    ("list-follow", boost::program_options::bool_switch(&list_follow), "List the mission's opening camera subjects and exit")
    ("host", boost::program_options::bool_switch()->notifier([&](bool){select_network(true, {});}),
      "Host the selected mission over IPv4 UDP")
    ("join", boost::program_options::value<std::string>()->value_name("ADDRESS")->notifier([&](std::string const &server){select_network(false, server);}),
      "Join a host with the selected local mission")
    ("port", boost::program_options::value<int>()->value_name("N")->notifier([&](int n){network_port = port_value(n, false);}),
      "Host UDP port (default 10325)")
    ("local-port", boost::program_options::value<int>()->value_name("N")->notifier([&](int n){local_port = port_value(n, true);}),
      "Local UDP port (default 10325, 0 selects a free port)")
    ("bind-address", boost::program_options::value<std::string>(&bind_address)->value_name("ADDRESS"), "Bind to this local IPv4 interface")
    ("replay", boost::program_options::value<std::string>()->value_name("FILE")->notifier([&](std::string const &file){
      select_mission(file);
      flight_mode = replay = true;
    }), "Play a supplied .trk demo or a saved recording")
    ("demo-dos", boost::program_options::bool_switch()->notifier([&](bool){select_demo(flanker::demo_edition::dos);}),
      "Play the September 1995 DOS demo showcase")
    ("demo-win", boost::program_options::bool_switch()->notifier([&](bool){select_demo(flanker::demo_edition::windows);}),
      "Play the October 1995 Windows demo showcase")
    ("flight-model", boost::program_options::value<std::string>()->value_name("MODEL")->notifier([&](std::string const &name){
      if(name != "retail" && name != "dos-demo") throw std::invalid_argument{"flight model must be retail or dos-demo"};
      flight_model = name == "dos-demo" ? flanker::flight::model::dos_demo : flanker::flight::model::retail;
    }), "Override the mission flight model with retail or dos-demo")
    ("waypoint-steering", boost::program_options::value<std::string>()->value_name("dos|windows")->notifier([&](std::string const &name){
      if(name == "dos") waypoint_steering = flanker::flight::waypoint_steering::dos;
      else if(name == "windows") waypoint_steering = flanker::flight::waypoint_steering::windows;
      else throw std::invalid_argument{"waypoint steering must be dos or windows"};
    }), "Select AI waypoint steering (defaults to dos in live missions and recorded rules in replays)")
    ("flight", boost::program_options::bool_switch(&flight_mode), "Fly the selected mission with live cockpit instruments")
    ("inspect", boost::program_options::bool_switch()->notifier([&](bool){inspector_option = true; flight_mode = false;}),
      "Browse the scenery without simulation")
    ("model", boost::program_options::value<std::string>()->value_name("NAME")->notifier([&](std::string const &name){
      selected = flanker::lower_ascii(name);
      model_view = inspector_option = true;
      flight_mode = false;
    }), "Open the model inspector")
    ("palette", boost::program_options::value<std::string>()->value_name("SET")->notifier([&](std::string const &name){
      if(name == "auto") palette = flanker::palette_source::automatic;
      else if(name == "retail") palette = flanker::palette_source::retail;
      else if(name == "dos-demo") palette = flanker::palette_source::dos_demo;
      else if(name == "windows-demo") palette = flanker::palette_source::windows_demo;
      else throw std::invalid_argument{"palette must be auto, retail, dos-demo or windows-demo"};
    }), "Select auto (mission default), retail, dos-demo or windows-demo")
    ("renderer", boost::program_options::value<std::string>()->value_name("MODE")->notifier([&](std::string const &name){
      if(name != "flat" && name != "smooth") throw std::invalid_argument{"renderer must be flat or smooth"};
      smooth = name == "smooth";
    }), "Use flat (software, default) or smooth (OpenGL) shading")
    ("detail-distance", boost::program_options::value<std::string>()->value_name("N")->notifier([&](std::string const &s){video.detail_distance = flanker::parse_detail_distance(s);}),
      "Multiply visibility range, 0.25..16 (default 12)")
    ("resolution", boost::program_options::value<std::string>()->value_name("WxH")->notifier([&](std::string const &s){video.resolution = flanker::parse_resolution(s);}),
      "Render at a fixed resolution, or auto for window pixels (default)")
    ("fov", boost::program_options::value<std::string>()->value_name("DEGREES")->notifier([&](std::string const &s){video.horizontal_fov = flanker::parse_fov(s);}),
      "Horizontal FOV, 30..150 degrees (default preserves the original vertical FOV)")
    ("fullscreen", boost::program_options::bool_switch(&fullscreen), "Start fullscreen at the desktop resolution (Alt+Enter to toggle)")
    ("scale", boost::program_options::value<int>(&scale)->value_name("N")->notifier([](int n){
      if(n < 0 || n > 8) throw std::invalid_argument{"scale must be 0 through 8"};
    }), "Initial window scale, 0 fits the desktop (default)")
    ("frames", boost::program_options::value<int>(&frame_limit)->value_name("N")->notifier([](int n){
      if(n < 1) throw std::invalid_argument{"frames must be positive"};
    }), "Exit after N rendered frames")
    ("capture", boost::program_options::value<std::string>(&capture)->value_name("FILE"), "Write the last frame as PPM")
    ("mirrors", boost::program_options::bool_switch(&mirrors), "Enable cockpit rear-view mirrors")
    ("no-sound", boost::program_options::bool_switch(&no_sound), "Disable audio output");
  flanker::add_damage_fragment_option(cli, fragment_multiplier);
  try {
    flanker::parse_command_line(argc, argv, cli);
  } catch(boost::program_options::error const &error) {
    return usage_error(error.what());
  } catch(std::invalid_argument const &error) {
    return usage_error(error.what());
  }
  if(help) {
    std::cout << "Su-27 Flanker Redux — enhanced reconstruction\n"
      << "Choose a mission and read its briefing before flight.\n" << cli
      << "WASD/QE move camera, drag/arrows look, M switches model/scene, PgUp/PgDn change model, Esc exits\n";
    return EXIT_SUCCESS;
  }
  bool const bundled_demo{showcase != flanker::demo_edition::none};
  if(f15 && (replay || inspector_option)) return usage_error("--f-15 requires a live mission");
  if(f15) direct_mission = true;
  if(bundled_demo && (mission_option || inspector_option)) {
    return usage_error("a bundled demo cannot be combined with another mission or inspector");
  }
  if(command_network && flight_model == flanker::flight::model::dos_demo) {
    return usage_error("multiplayer requires the retail flight model");
  }
  if(command_network) {
    if(replay || !flight_mode) {
      return usage_error("multiplayer requires live flight");
    }
    command_network->port = network_port;
    command_network->local_port = local_port;
    command_network->bind_address = bind_address;
  }
  auto settings{flanker::load_settings()};
  if(mirrors) {
    settings.mirrors = true;
  }
  mirrors = settings.mirrors;
  if(smooth) {
    settings.smooth = *smooth;
  }
  if(video.detail_distance) {
    settings.detail_distance = *video.detail_distance;
  }
  auto const directory{flanker::bundled_data_directory()};
  flanker::game_data data{directory, false, settings.smooth};
  if(check_data) {
    std::cout << flanker::validate_resources(data, directory) << '\n';
    return EXIT_SUCCESS;
  }
  std::filesystem::path mission_path{mission_name};
  if(!bundled_demo && !std::filesystem::is_regular_file(mission_path)) {
    mission_path = flanker::find_file(directory / "mission" / mission_path.parent_path(), mission_path.filename().string());
  }
  auto mission{bundled_demo ? flanker::load_demo(directory, showcase) : flanker::decode_mission(flanker::read_file(mission_path))};
  if(!bundled_demo && mig29_mod) mission.mig29_mod = true;
  if(f15 && !flanker::simulation::select_f15_flight(mission, data.editor_tables(mission.mig29_mod))) {
    return usage_error("this mission has no player flight or F-15 formation to take over");
  }
  // The native live loader takes its seed from GetTickCount.
  // A numbered observer launch uses the file seed so the listed units
  // spawn in the same order when the user follows one in a separate run.
  auto const launch_mission{[&](bool playback, bool use_file_seed = false){
    auto result{mission};
    result.steering_override = waypoint_steering;
    if(flight_model) {
      result.flight_model = *flight_model;
    }
    if(!playback && !use_file_seed) {
      auto const seed{static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count())};
      for(size_t j{0}; j < 4; ++j) {
        result.header[6 + j] = static_cast<uint8_t>(seed >> (j * 8));
      }
    }
    return result;
  }};
  auto const configure_observer{[&](flanker::flight_view &view, flanker::simulation::mission_runtime &run){
    if(!(run.world().get<uint8_t>(0x464404) & 1)) {
      std::cerr << "This mission disables external views.\n";
      return false;
    }
    auto const subjects{view.opening_subjects(run, list_follow ? 0U : follow->function_key)};
    if(list_follow) {
      std::cout << "Number  View  Side    Unit (mission ID)\n";
      for(size_t i{0}; i < subjects.size(); ++i) {
        auto const &unit{subjects[i]};
        std::cout << std::format("{:>6}  F{:<3}  {:<6}  {} ({})\n", i + 1, unit.function_key, unit.side, unit.name, static_cast<uint16_t>(unit.id));
      }
      std::cout << subjects.size() << " camera subjects at mission start.\n";
    } else {
      if(follow->number > subjects.size()) {
        std::cerr << "--follow " << (follow->function_key ? std::format("F{}:", follow->function_key) : "") << follow->number
          << " is out of range (" << subjects.size() << " available at mission start). Use --list-follow to see the units.\n";
        return false;
      }
      view.follow(run, subjects[follow->number - 1]);
    }
    return true;
  }};
  if((follow || list_follow) && (!flight_mode || command_network)) {
    std::cerr << "--follow and --list-follow use the local mission flight view.\n";
    return EXIT_FAILURE;
  }
  if(list_follow) {
    data.select_terrain(replay && mission.format == "FM10", settings.smooth, mission.showcase);
    flanker::simulation::mission_runtime run{data, launch_mission(replay, true), replay, static_cast<uint8_t>(settings.detail), std::nullopt, fragment_multiplier};
    flanker::flight_view view{data, palette};
    return configure_observer(view, run) ? EXIT_SUCCESS : EXIT_FAILURE;
  }
  if(!data.models.contains(selected)) {
    if(model_view) {
      return usage_error("unknown model: " + selected);
    }
    throw flanker::format_error{"missing default aircraft model: " + selected};
  }
  std::vector<std::string> names;
  for(auto const &[name, model] : data.models) {
    static_cast<void>(model);
    names.push_back(name);
  }
  auto index{static_cast<size_t>(std::find(names.begin(), names.end(), selected) - names.begin())};
  flanker::window display{scale, video.resolution, fullscreen};
  std::unique_ptr<flanker::opengl_scene> smooth_scene;
  flanker::framebuffer frame;
  flanker::framebuffer scene_frame;
  auto const configure_rendering{[&](bool legacy, flanker::demo_edition demo = flanker::demo_edition::none){
    if(settings.smooth && !smooth_scene) {
      try {
        smooth_scene = std::make_unique<flanker::opengl_scene>();
      }
      catch(std::exception const &error) {
        settings.smooth = false;
        std::cerr << "Smooth renderer unavailable: " << error.what() << "; using flat shading.\n";
      }
    }
    frame.backend = settings.smooth ? smooth_scene.get() : nullptr;
    frame.scene_palette = data.palette;
    data.select_terrain(legacy, settings.smooth, demo);
  }};
  configure_rendering(false);
  auto inspector_colours{data.palette};
  if(!flight_mode && palette != flanker::palette_source::automatic) {
    flanker::lighting_state light{data};
    flanker::time_lighting{data, palette}.update(light, flanker::day_ticks / 2);
    inspector_colours = flanker::display_palette(light.palette);
    frame.scene_palette = inspector_colours;
  }
  flanker::world_renderer world{data};
  flanker::bitmap_font const font{data.cockpit_resources.at("fint8x8.fnt")};
  if(replay) {
    configure_rendering(mission.format == "FM10", mission.showcase);
  }
  std::unique_ptr<flanker::debrief_menu> debrief;
  std::unique_ptr<flanker::settings_menu> options;
  std::unique_ptr<flanker::network_menu> network_options;
  std::unique_ptr<flanker::network_peer> peer;
  bool network_runtime{false};
  bool network_audio_attempted{false};
  bool network_ended{false};
  double join_request_time{-10};
  std::unique_ptr<flanker::mission_editor> editor;
  if(flight_mode) {
    editor = std::make_unique<flanker::mission_editor>(data, mission, !direct_mission, directory, mig29_mod);
    editor->configure(&settings);
    if(direct_mission && !bundled_demo) {
      editor->open(mission_path, mission);
    } else if(!direct_mission) {
      editor->command(57601);
    }
  }
  bool browsing{flight_mode && !direct_mission};
  std::string flight_notice;
  flanker::vector3i camera_position{-1380720, 16000, -1310720};
  for(auto const &aircraft : mission.aircraft) {
    if(std::ranges::find(aircraft.skills, uint8_t{4}) != aircraft.skills.end() && !aircraft.route.empty()) {
      camera_position = aircraft.route.front().position;
      camera_position[1] = std::max(camera_position[1], 1600);
      break;
    }
  }
  std::unique_ptr<flanker::simulation::mission_runtime> runtime;
  std::unique_ptr<flanker::flight_view> flight;
  if(flight_mode) {
    runtime = std::make_unique<flanker::simulation::mission_runtime>(data, launch_mission(replay, follow.has_value()), replay, static_cast<uint8_t>(settings.detail), std::nullopt, fragment_multiplier);
    flight = std::make_unique<flanker::flight_view>(data, palette);
    flight->horizontal_fov = video.horizontal_fov;
    runtime->presentation_state().put<uint8_t>(0x4645d0, mirrors ? 3 : 0);
    if(follow && !configure_observer(*flight, *runtime)) return EXIT_FAILURE;
  }
  std::unique_ptr<flanker::audio_output> audio;
  auto const start_audio{[&]{
    audio.reset();
    if(!no_sound && flight_mode && !browsing && (!peer || (network_runtime && runtime->network_ready()))) {
      try {
        audio = std::make_unique<flanker::audio_output>(data, false, settings.sound);
      }
      catch(std::exception const &error) {
        std::cerr << "Sound unavailable: " << error.what() << '\n';
      }
    }
  }};
  auto const disconnect{[&]{
    if(peer && network_runtime) {
      network_ended = true;
      runtime->network_leave();
    }
    if(peer) {
      peer->leave();
    }
    peer.reset();
    network_runtime = false;
    network_audio_attempted = false;
  }};
  auto const launch_network{[&](flanker::peer_options const &o){
    if(mission.showcase != flanker::demo_edition::none || flight_model == flanker::flight::model::dos_demo) {
      throw std::invalid_argument{"Multiplayer requires a retail mission and flight model."};
    }
    auto connection{std::make_unique<flanker::network_peer>(o)};
    disconnect();
    audio.reset();
    configure_rendering(false);
    peer = std::move(connection);
    network_ended = false;
    browsing = false;
    join_request_time = -10;
    flight_notice.clear();
  }};
  std::optional<double> crash_at;
  bool crash_prompt{false};
  bool crash_offered{false};
  flanker::gui::dialog_definition crash_definition;
  crash_definition.title = "Flanker";
  crash_definition.bounds = {0, 0, 210, 70};
  crash_definition.controls = {{0x50000000, {12, 12, 186, 20}, 65535, "#130", "Return to Mission Editor?"},
    {0x50010001, {42, 43, 50, 14}, 1, "#128", "Yes"}, {0x50010000, {118, 43, 50, 14}, 2, "#128", "No"}};
  flanker::gui::dialog crash_dialog{std::move(crash_definition)};
  auto const launch{[&](bool replaying){
    crash_at.reset();
    crash_prompt = crash_offered = false;
    auto const loading{flanker::decode_image(data.cockpit_resources.at("loading.img"))};
    flanker::framebuffer splash;
    splash.pixels = loading.pixels;
    display.present(splash.rgba(loading.palette));
    disconnect();
    audio.reset();
    flight.reset();
    runtime.reset();
    network_ended = false;
    browsing = false;
    configure_rendering((replaying && mission.format == "FM10") || mission.showcase != flanker::demo_edition::none, mission.showcase);
    runtime = std::make_unique<flanker::simulation::mission_runtime>(data, launch_mission(replaying), replaying, static_cast<uint8_t>(settings.detail), std::nullopt, fragment_multiplier);
    runtime->presentation_state().put<uint8_t>(0x4645d0, settings.mirrors ? 3 : 0);
    flight = std::make_unique<flanker::flight_view>(data, palette);
    flight->horizontal_fov = video.horizontal_fov;
    flight_notice.clear();
    start_audio();
  }};
  if(command_network) {
    launch_network(*command_network);
  }
  start_audio();
  bool exit_menu{false};
  bool takeover_prompt{false};
  bool debrief_from_planner{false};
  flanker::gui::dialog interrupt_dialog{data.editor_ui, 100135};
  flanker::gui::dialog_definition takeover_definition;
  takeover_definition.title = "Flanker";
  takeover_definition.bounds = {0, 0, 240, 70};
  takeover_definition.controls = {{0x50000000, {12, 12, 216, 20}, 65535, "#130", "Do you want to take control?"},
    {0x50010001, {52, 43, 50, 14}, 1, "#128", "Yes"}, {0x50010000, {138, 43, 50, 14}, 2, "#128", "No"}};
  flanker::gui::dialog takeover_dialog{std::move(takeover_definition)};
  double accumulated{0};
  double camera_pitch{-1000};
  double camera_yaw{0};
  flanker::model_renderer renderer{data, {}};
  renderer.globals[0] = 1;
  std::array<double, 3> angles{1500, 2100, 1500};
  double zoom{2};
  bool shadows{false};
  double previous{glfwGetTime()};
  size_t frames{0};
  std::vector<uint32_t> presentation_pixels;
  while(true) {
    if(!display.poll()) {
      if(editor) {
        glfwSetWindowShouldClose(display.get(), GLFW_FALSE);
        disconnect();
        audio.reset();
        options.reset();
        debrief.reset();
        network_options.reset();
        browsing = true;
        exit_menu = false;
        display.capture(false);
        editor->command(57665);
      } else {
        break;
      }
    }
    if(!flight_mode && display.pressed(GLFW_KEY_ESCAPE)) {
      break;
    }
    auto const resolution{video.resolution ? *video.resolution : display.resolution()};
    scene_frame.resize(resolution[0], resolution[1]);
    scene_frame.inherit_backend(frame);
    bool high_resolution{false};
    double const now{glfwGetTime()};
    double const elapsed{std::min(.1, now - previous)};
    previous = now;
    if(peer) {
      try {
        peer->poll();
        if(peer->protocol().stopped) {
          throw flanker::format_error{"The multiplayer connection has ended."};
        }
        if(peer->ready() && !network_runtime) {
          runtime = std::make_unique<flanker::simulation::mission_runtime>(data, launch_mission(false), false, static_cast<uint8_t>(settings.detail), peer->mission_connection(), fragment_multiplier);
          runtime->presentation_state().put<uint8_t>(0x4645d0, settings.mirrors ? 3 : 0);
          flight = std::make_unique<flanker::flight_view>(data, palette);
          flight->horizontal_fov = video.horizontal_fov;
          network_runtime = true;
        }
        if(network_runtime) {
          for(auto const &p : peer->take_packets()) {
            runtime->network_receive(p.sender, p.payload);
          }
          if(!runtime->network_ready() && now - join_request_time >= 4.8) {
            runtime->network_join_request();
            join_request_time = now;
          }
          runtime->network_advance();
          runtime->network_update();
          if(runtime->world().get(0x47bac0) == 10) {
            throw flanker::format_error{"The host has left the mission."};
          }
          if(runtime->network_ready() && !network_audio_attempted) {
            network_audio_attempted = true;
            start_audio();
          }
        }
      } catch(std::exception const &error) {
        flight_notice = error.what();
        std::cerr << flight_notice << '\n';
        try {
          disconnect();
        } catch(...) {
          peer.reset();
          network_runtime = false;
        }
        exit_menu = true;
        runtime->release_keys();
      }
    }
    if(network_options) {
      auto const action{network_options->update(display)};
      if(action == flanker::network_menu::action::cancel) {
        network_options.reset();
        continue;
      }
      if(action == flanker::network_menu::action::connect) {
        try {
          launch_network(network_options->value());
          network_options.reset();
          exit_menu = false;
          continue;
        }
        catch(std::exception const &error) {
          network_options->notice = error.what();
        }
      }
      editor->draw(frame);
      network_options->draw(frame);
      display.title("Su-27 Flanker Redux — Multiplayer");
    } else if(peer && (!network_runtime || !runtime->network_ready())) {
      if(display.pressed(GLFW_KEY_ESCAPE)) {
        disconnect();
        browsing = true;
        continue;
      }
      frame.clear(24);
      font.draw(frame, 64, 192, network_runtime ? "SYNCHRONISING THE MISSION..." : "CONNECTING TO HOST...", 15);
      font.draw(frame, 64, 224, "ESC: CANCEL", 15);
      display.title("Su-27 Flanker Redux — Connecting");
    } else if(options) {
      auto const action{options->update(display)};
      if(action != flanker::settings_menu::action::none) {
        if(action == flanker::settings_menu::action::apply) {
          settings = options->value;
          runtime->presentation_state().put<uint8_t>(0x4645d0, settings.mirrors ? 3 : 0);
          if(audio) {
            audio->options(settings.sound);
          }
          try {
            flanker::save_settings(settings);
          } catch(std::exception const &error) {
            std::cerr << "Options not saved: " << error.what() << '\n';
          }
        }
        options.reset();
        accumulated = 0;
        previous = glfwGetTime();
        continue;
      }
      options->draw(frame);
      display.title("Su-27 Flanker Redux — Flight options");
    } else if(browsing) {
      editor->debrief_available = runtime && !runtime->debrief().events.empty();
      auto const action{editor->update(display)};
      if(action == flanker::mission_editor::action::quit) {
        break;
      }
      if(action == flanker::mission_editor::action::network) {
        mission = editor->value();
        network_options = std::make_unique<flanker::network_menu>(data);
        continue;
      }
      if(action == flanker::mission_editor::action::debrief) {
        debrief_from_planner = true;
        debrief = std::make_unique<flanker::debrief_menu>(data, editor->opened_debrief ? *editor->opened_debrief : runtime->debrief());
        browsing = false;
        continue;
      }
      if(action == flanker::mission_editor::action::fly || action == flanker::mission_editor::action::record || action == flanker::mission_editor::action::replay) {
        mission = editor->value();
        launch(action == flanker::mission_editor::action::replay);
        exit_menu = false;
        accumulated = 0;
        previous = glfwGetTime();
        continue;
      }
      editor->draw(frame);
      display.title(editor->filename() + " - Flanker");
    } else if(debrief) {
      if(debrief->update(display)) {
        debrief.reset();
        if(debrief_from_planner) {
          browsing = true;
          debrief_from_planner = false;
        }
        accumulated = 0;
        previous = glfwGetTime();
        continue;
      }
      editor->draw(frame);
      debrief->draw(frame);
      display.title("Su-27 Flanker Redux — Mission debrief");
    } else if(flight_mode) {
      auto &frame{scene_frame};
      high_resolution = true;
      if(runtime->player_crashed() && display.pressed(GLFW_KEY_ESCAPE)) {
        disconnect();
        browsing = true;
        exit_menu = false;
        audio.reset();
        display.capture(false);
        continue;
      }
      if(!runtime->player_crashed()) {
        crash_at.reset();
        crash_prompt = crash_offered = false;
      } else {
        if(!crash_at) {
          crash_at = glfwGetTime();
        }
        if(!crash_offered && !exit_menu && !peer && glfwGetTime() - *crash_at >= 6) {
          crash_prompt = crash_offered = true;
          runtime->release_keys();
          crash_dialog.set_focus(1);
        }
      }
      if(crash_prompt) {
        auto const control{crash_dialog.update(flanker::gui::input::read(display))};
        if(control.activated == 1) {
          disconnect();
          browsing = true;
          crash_prompt = false;
          audio.reset();
          display.capture(false);
          continue;
        }
        if(control.activated == 2) {
          crash_prompt = false;
          accumulated = 0;
          previous = glfwGetTime();
          continue;
        }
        accumulated = 0;
      } else if(exit_menu && takeover_prompt) {
        auto const control{takeover_dialog.update(flanker::gui::input::read(display))};
        if(control.activated == 1 || display.pressed(GLFW_KEY_Y)) {
          runtime->take_control();
          takeover_prompt = exit_menu = false;
          accumulated = 0;
          previous = glfwGetTime();
          continue;
        }
        if(control.activated == 2 || display.pressed(GLFW_KEY_N)) {
          runtime->resume();
          takeover_prompt = exit_menu = false;
          accumulated = 0;
          previous = glfwGetTime();
          continue;
        }
        accumulated = 0;
      } else if(exit_menu) {
        interrupt_dialog.get(1026).enabled = !runtime->replaying() && !peer && !network_ended;
        interrupt_dialog.get(1015).enabled = runtime->can_recover() && !peer;
        interrupt_dialog.get(2).enabled = !network_ended && !runtime->replay_finished();
        auto const control{interrupt_dialog.update(flanker::gui::input::read(display))};
        if(control.activated == 1005 || display.pressed(GLFW_KEY_Q) || display.pressed(GLFW_KEY_M)) {
          disconnect();
          browsing = true;
          exit_menu = false;
          audio.reset();
          display.capture(false);
          continue;
        }
        if(control.activated == 2 && interrupt_dialog.get(2).enabled) {
          runtime->resume();
          exit_menu = false;
          continue;
        }
        if(display.pressed(GLFW_KEY_O)) {
          if(audio) {
            settings.sound = audio->options();
          }
          options = std::make_unique<flanker::settings_menu>(data, settings);
          continue;
        }
        if(display.pressed(GLFW_KEY_D)) {
          debrief = std::make_unique<flanker::debrief_menu>(data, runtime->debrief());
          continue;
        }
        if((control.activated == 1026 || display.pressed(GLFW_KEY_S)) && !runtime->replaying() && !peer && !network_ended) {
          try {
            auto const path{flanker::save_user_file("saves", "situation", ".mis", flanker::encode_mission(runtime->saved_mission()))};
            flight_notice = "SAVED: " + path.filename().string();
          } catch(std::exception const &error) {
            flight_notice = "Could not save situation";
            std::cerr << error.what() << '\n';
          }
        }
        if(display.pressed(GLFW_KEY_F) && runtime->can_save_recording()) {
          try {
            auto const path{flanker::save_user_file("recordings", "flight", ".trk", flanker::encode_mission(runtime->recorded_mission()))};
            flight_notice = "SAVED: " + path.filename().string();
          } catch(std::exception const &error) {
            flight_notice = "Could not save recording";
            std::cerr << error.what() << '\n';
          }
        }
        if((control.activated == 1015 || display.pressed(GLFW_KEY_C)) && runtime->can_recover() && !peer) {
          runtime->recover();
          exit_menu = false;
        }
        if(display.pressed(GLFW_KEY_R) && !peer) {
          launch(runtime->replaying());
          exit_menu = false;
        }
        accumulated = 0;
      } else {
        runtime->joystick(glfwGetWindowAttrib(display.get(), GLFW_FOCUSED) ? flanker::sample_joystick(settings) : std::nullopt, settings.profile());
        for(auto const &event : display.keys) {
          if(event.key == GLFW_KEY_PAUSE) {
            if(event.action == GLFW_PRESS) {
              runtime->pause();
            }
            continue;
          }
          if(auto const code = flanker::flight_key_code(event.key)) {
            if(event.action != GLFW_RELEASE && *code == 1 && runtime->can_take_control()) {
              takeover_prompt = true;
              takeover_dialog.set_focus(1);
            }
            runtime->key(*code | (event.action == GLFW_RELEASE ? 128U : 0U));
          }
        }
        if(display.focus_lost) {
          runtime->release_keys();
        }
        if(runtime->world().get(0x47bac0) == 7) {
          exit_menu = true;
          runtime->release_keys();
          accumulated = 0;
          if(peer) {
            runtime->resume();
          }
        }
        if(!peer && !exit_menu && runtime->speed()) {
          if(runtime->fast_forward()) {
            // The native launch/map clock runs as fast as simulation permits.
            // Yield to input and drawing regularly without skipping physics.
            auto const until{glfwGetTime() + 0.012};
            accumulated = 0;
            do {
              runtime->step();
            } while(runtime->fast_forward() && !runtime->replay_finished() && glfwGetTime() < until);
          } else {
            accumulated += elapsed * runtime->speed();
            while(accumulated >= 1.0 / 128) {
              runtime->step();
              accumulated -= 1.0 / 128;
            }
          }
        } else {
          accumulated = 0;
        }
      }
      auto const events{runtime->take_events()};
      bool settings_changed{false};
      for(auto const &event : events) {
        flight->event(event);
        if(event.type == flanker::simulation::runtime_event::kind::settings && !runtime->replaying()) {
          if(event.values[0] == 0) {
            settings_changed = true;
          } else if(event.values[0] == 1 && settings.joystick && flanker::calibrate_joystick(settings)) {
            settings_changed = true;
          }
        }
      }
      if(audio) {
        try {
          audio->update(*runtime, events, exit_menu || crash_prompt);
        }
        catch(std::exception const &error) {
          std::cerr << "Sound stopped: " << error.what() << '\n';
          audio.reset();
        }
      }
      if(settings_changed) {
        if(audio) {
          settings.sound = audio->options();
        }
        try {
          flanker::save_settings(settings);
        } catch(std::exception const &error) {
          std::cerr << "Options not saved: " << error.what() << '\n';
        }
      }
      if(display.clicked && !exit_menu && !crash_prompt) {
        if(auto const point = display.pointer()) {
          flight->click(*runtime, (*point)[0], (*point)[1]);
        }
      }
      flight->detail_distance = settings.detail_distance;
      flight->draw(frame, *runtime);
      if(exit_menu || crash_prompt) {
        // Keep the flight palette intact; only the dialog rectangle uses UI colours.
        flanker::framebuffer overlay;
        overlay.coverage.resize(overlay.pixels.size());
        flanker::gui::painter paint{overlay};
        auto const &dialog{crash_prompt ? crash_dialog : takeover_prompt ? takeover_dialog : interrupt_dialog};
        dialog.draw(paint);
        if(!flight_notice.empty()) {
          font.draw(overlay, 8, 464, flight_notice, 15);
        }
        overlay.colour_pixels = overlay.rgba(flanker::gui::palette(data.palette));
        overlay.colour_coverage = overlay.coverage;
        frame.fit(overlay);
      }
      display.title(std::string{"Su-27 Flanker Redux — "} + (runtime->replaying() ? "Recording: " : "") + mission.title + (!peer && (exit_menu || crash_prompt || !runtime->speed()) ? " [paused]" : peer ? " [multiplayer]" : ""));
    } else {
      auto &frame{scene_frame};
      high_resolution = true;
      if(display.pressed(GLFW_KEY_PAGE_DOWN)) {
        index = (index + 1) % names.size();
      }
      if(display.pressed(GLFW_KEY_PAGE_UP)) {
        index = (index + names.size() - 1) % names.size();
      }
      if(display.pressed(GLFW_KEY_M)) {
        model_view = !model_view;
      }
      if(model_view && display.pressed(GLFW_KEY_S)) {
        shadows = !shadows;
      }
      display.capture(glfwGetWindowAttrib(display.get(), GLFW_FOCUSED) && glfwGetMouseButton(display.get(), GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS);
      if(model_view) {
        angles[0] += display.mouse_delta[1] * 8 + (display.held(GLFW_KEY_DOWN) - display.held(GLFW_KEY_UP)) * elapsed * 2000;
        angles[1] += display.mouse_delta[0] * 8 + (display.held(GLFW_KEY_RIGHT) - display.held(GLFW_KEY_LEFT)) * elapsed * 2000;
        for(auto &angle : angles) {
          angle = std::fmod(angle, 16384.0);
        }
        zoom = std::clamp(zoom * std::pow(1.15, -display.wheel_delta), 1.1, 30.0);
        selected = names[index];
        auto const radius{data.models.at(selected).nodes.at(0).radius};
        flanker::model_transform transform;
        for(size_t axis{0}; axis < 3; ++axis) {
          flanker::rotate(transform.basis, axis, static_cast<int32_t>(angles[axis]), data.trigonometry);
        }
        transform.position = {0, 0, std::max(100, static_cast<int32_t>(radius * zoom))};
        renderer.reset();
        renderer.flags = shadows;
        renderer.light_distance = radius / 2;
        flanker::perspective(renderer.view, resolution, video.horizontal_fov);
        renderer.view.shadows = shadows;
        renderer.view.smooth = frame.backend != nullptr;
        renderer.view.shadow_basis = {{{16384, 0, 0}, {-6000, 0, -4000}, {0, 0, 16384}}};
        renderer.view.shadow_position = {0, -std::max(100, radius / 4), 0};
        renderer.draw_preview(selected, transform, static_cast<uint32_t>(now * 16));
        frame.clear(8);
        if(frame.backend) {
          frame.backend->draw(frame, renderer.commands);
        } else {
          frame.draw(renderer.commands);
        }
        display.title("Su-27 Flanker Redux — model preview: " + selected + " | Drag: rotate, wheel: zoom, PgUp/PgDn: model, S: shadow");
        font.draw(frame, 8, 8, "MODEL INSPECTOR: " + selected, 15);
        font.draw(frame, 8, frame.height - 16, "DRAG: ROTATE  WHEEL: ZOOM  PGUP/DN: MODEL  M: SCENE", 15);
      } else {
        camera_pitch += display.mouse_delta[1] * 6 + (display.held(GLFW_KEY_DOWN) - display.held(GLFW_KEY_UP)) * elapsed * 1600;
        camera_pitch = std::clamp(camera_pitch, -4000.0, 4000.0);
        camera_yaw = std::fmod(camera_yaw - display.mouse_delta[0] * 6 + (display.held(GLFW_KEY_LEFT) - display.held(GLFW_KEY_RIGHT)) * elapsed * 1600, 16384.0);
        flanker::basis3s basis{{{0, 0, 16384}, {0, -16384, 0}, {16384, 0, 0}}};
        flanker::rotate(basis, 1, static_cast<int32_t>(camera_yaw), data.trigonometry);
        flanker::rotate(basis, 0, static_cast<int32_t>(camera_pitch), data.trigonometry);
        double const speed{elapsed * (display.held(GLFW_KEY_LEFT_SHIFT) ? 320000 : 32000)};
        int const forward{display.held(GLFW_KEY_W) - display.held(GLFW_KEY_S)};
        int const right{display.held(GLFW_KEY_D) - display.held(GLFW_KEY_A)};
        for(size_t i{0}; i < 3; ++i) {
          camera_position[i] = flanker::narrow32(int64_t{camera_position[i]} + static_cast<int64_t>(speed * (basis[2][i] * forward + basis[0][i] * right) / 16384));
        }
        camera_position[1] = std::max(32, flanker::narrow32(int64_t{camera_position[1]} + static_cast<int64_t>(speed * (display.held(GLFW_KEY_E) - display.held(GLFW_KEY_Q)))));
        flanker::view_context view;
        flanker::perspective(view, resolution, video.horizontal_fov);
        view.detail_distance = settings.detail_distance;
        view.flags |= 0x200;
        auto const camera{flanker::camera_transform(view, camera_position, basis, {4000, 14000, -6000})};
        frame.clear(8);
        world.draw(view, camera, frame);
        font.draw(frame, 8, 8, "SCENE INSPECTOR: " + mission.title, 15);
        font.draw(frame, 8, frame.height - 16, "WASD/QE: MOVE  DRAG/ARROWS: LOOK  SHIFT: FAST  M: MODELS", 15);
        display.title("Su-27 Flanker Redux — scene inspection: " + mission.title);
      }
    }
    if(!high_resolution) {
      scene_frame.clear(0);
      scene_frame.fit(frame);
    }
    scene_frame.rgba(options ? options->palette() : (browsing || debrief || network_options) && editor ? editor->palette() : flight && !browsing && !debrief && !options && !network_options && (!peer || (network_runtime && runtime->network_ready())) ? flight->palette() : inspector_colours, presentation_pixels);
    display.present(presentation_pixels, resolution);
    ++frames;
    if(frame_limit > 0 && frames >= static_cast<size_t>(frame_limit)) {
      break;
    }
  }
  if(!capture.empty() && frames > 0) {
    scene_frame.save_ppm(capture, options ? options->palette() : (browsing || debrief || network_options) && editor ? editor->palette() : flight && !browsing && !debrief && !options && !network_options && (!peer || (network_runtime && runtime->network_ready())) ? flight->palette() : inspector_colours);
  }
  disconnect();
  return EXIT_SUCCESS;
}
