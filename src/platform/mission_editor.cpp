#include "mission_editor.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include "platform/user_files.h"
#include "editor/aircraft_rules.h"
#include "editor/defaults.h"
#include "editor/mission_rules.h"
#include "flight/terrain_queries.h"
#include "render/detail/map_palette.h"
#include "simulation/mission_preparation.h"

namespace flanker {
namespace {
std::vector<std::string> const sides{"Unknown", "Russia", "Ukraine", "USA", "Turkey"};
std::vector<std::string> const skills{"Average", "Good", "High", "Excellent", "Me"};
std::vector<std::string> const sorties{"Nothing", "Escort", "CAP", "Intercept", "GAI", "CAS", "Fighter sweep", "Ground attack", "Antiradar", "Pinpoint strike", "Antiship strike", "AWACS", "Runway attack", "Observation"};
std::vector<std::string> const commands{"Turning point", "Take-off", "Landing", "Bombing", "Missile to ground", "Missile to ship", "Rocket attack", "Begin loop", "End loop", "Wingmen on", "Wingmen off", "Lock altitude", "Unlock altitude"};
template<typename T, typename B> void put(B &bytes, size_t at, T value) {
  auto const bits{static_cast<std::make_unsigned_t<T>>(value)};
  for(size_t j{0}; j < sizeof(T); ++j) {
    bytes.at(at + j) = static_cast<uint8_t>(bits >> (j * 8));
  }
}

} // anonymous namespace
mission_editor::mission_editor(game_data const &data, mission source, bool const fresh, std::filesystem::path directory, bool const default_mig29_mod)
  : data{data},
    default_mig29_mod{default_mig29_mod},
    catalogue{data.editor_image},
    font{data.cockpit_resources.at("font6x8.fnt")},
    terrain{data},
    directory{std::move(directory)},
    menus{data.editor_ui} {
  flight::airports const airfields{data.image};
  for(size_t j{0}; j < 6; ++j) {
    airports[j] = airfields.entries[j].centre;
  }
  if(fresh) {
    new_mission();
  } else {
    set_mission(std::move(source));
  }
  terrain.editor_map = true;
  menus.enabled = [this](int id){return enabled(id);};
  menus.checked = [this](int id){
    return id == 59392 ? planning_toolbar : id == 32717 ? standard_toolbar : id == 59393 ? status_bar : false;
  };
  form();
}
void mission_editor::new_mission() {
  mission empty;
  empty.format = "FM15";
  empty.header = editor::default_header();
  empty.records.push_back(editor::default_weather(data.trigonometry));
  set_mission(std::move(empty));
}
void mission_editor::set_mission(mission source) {
  if(default_mig29_mod && source.showcase == demo_edition::none) source.mig29_mod = true;
  if(source.mig29_mod != scenario.mig29_mod) {
    catalogue = editor_catalog{data.editor_tables(source.mig29_mod)};
  }
  scenario = source.recording.empty() ? simulation::prepare_live_mission(source, data.trigonometry) : std::move(source);
  side_hidden = {};
  show_target_markers = true;
  original = scenario;
}
auto mission_editor::palette() const->std::array<rgb, 256> {
  auto colours{detail::map_palette(data)};
  // The DOS planner loads these into six-bit VGA DAC registers.
  auto dac{[](uint8_t const v){return static_cast<uint8_t>((v & 0xfc) | (v >> 6));}};
  for(auto &c : colours) {
    c = {dac(c.red), dac(c.green), dac(c.blue)};
  }
  return gui::palette(colours);
}
void mission_editor::configure(game_settings *value) {
  settings = value;
}
auto mission_editor::filename() const->std::string {
  return path.empty() ? "Untitled" : path.filename().string();
}
bool mission_editor::allowed(uint32_t const mask) const {
  return (editor::permissions(scenario.header[11]) & mask) != 0;
}
bool mission_editor::route_editable() const {
  if(scenario.aircraft.empty()) {
    return false;
  }
  auto const &a{scenario.aircraft[aircraft]};
  return allowed(0x200) || (a.side == scenario.header[10] && allowed(0x100));
}
void mission_editor::checkpoint() {
  history.push_back(scenario);
  if(history.size() > 32) {
    history.erase(history.begin());
  }
  dirty = true;
  notice.clear();
}
void mission_editor::validate() {
  for(auto &a : scenario.aircraft) {
    editor::validate_route(a, catalogue.aircraft.at(a.type).limits, airports);
  }
  // The native surface writer derives its shape word from the unit catalogue.
  // Type 255 carries an explicit shape instead and must retain that word.
  for(auto &r : scenario.records) {
    if(r.kind == 2 && r.payload[3] < 30) {
      auto const shape{binary_view{data.image.read(0x468b90 + uint32_t{r.payload[3]} * 36, 2)}.read<uint16_t>(0)};
      put(r.payload, 19, shape);
    }
  }
  scenario = simulation::prepare_live_mission(scenario, data.trigonometry);
  form();                                                                      // Preparation replaces record storage; refresh callbacks into it.
}
void mission_editor::add_aircraft() {
  aircraft_definition a;
  a.side = 0;
  a.skills = {1, 1, 1, 1};
  a.sortie = 0;
  a.fuel = catalogue.aircraft[0].fuel_capacity / 2;
  a.start_tick = 0;
  auto p{eye};
  p[1] = 64000;
  a.route = {{p, 444, 0, 0}};
  // Keep a record slot for each flight so removing one cannot reorder other objects.
  while(std::ranges::count(scenario.records, uint16_t{1}, &mission_record::kind) < static_cast<ptrdiff_t>(scenario.aircraft.size())) {
    scenario.records.push_back({1, {}});
  }
  scenario.records.push_back({1, {}});
  scenario.aircraft.push_back(std::move(a));
  aircraft = scenario.aircraft.size() - 1;
  waypoint_index = 0;
}
void mission_editor::erase_aircraft() {
  size_t flight{0};
  for(auto i{scenario.records.begin()}; i != scenario.records.end(); ++i) {
    if(i->kind == 1 && flight++ == aircraft) {
      scenario.records.erase(i);
      break;
    }
  }
  scenario.aircraft.erase(scenario.aircraft.begin() + static_cast<ptrdiff_t>(aircraft));
  aircraft = 0;
  waypoint_index = 0;
}
std::vector<size_t> mission_editor::objects() const {
  std::vector<size_t> result;
  for(size_t j{0}; j < scenario.records.size(); ++j) {
    auto const k{scenario.records[j].kind};
    if(k == 2 || k == 8 || k == 12) {
      result.push_back(j);
    }
  }
  return result;
}
void mission_editor::add_object(uint16_t const kind) {
  mission_record r{kind, bytes(kind == 2 ? 21 : kind == 8 ? 10 : 13)};
  if(kind == 2) {
    r.payload[2] = scenario.header[10];
    r.payload[3] = 0;
    r.payload[18] = 2;
    put(r.payload, 4, eye[0]);
    put(r.payload, 8, flight::terrain_queries{data.terrain}.height(eye));
    put(r.payload, 12, eye[2]);
  }
  if(kind == 8) {
    put(r.payload, 0, uint16_t{1});
    put(r.payload, 2, uint32_t{960});
  }
  if(kind == 12) {
    r.payload[0] = 0;
    put(r.payload, 1, eye[0]);
    put(r.payload, 9, eye[2]);
  }
  scenario.records.push_back(std::move(r));
  object = objects().size() - 1;
}
void mission_editor::button(std::string label, std::function<void()> action, bool const enabled) {
  fields.push_back({std::move(label), "Enter", [action](int){action();}, {}, enabled, true, {}, {}, 0});
}
void mission_editor::number(std::string label, int64_t value, int64_t minimum, int64_t maximum, int64_t step, std::function<void(int64_t)> set, bool enabled) {
  auto apply{[=](int64_t v){
    if(v < minimum || v > maximum) {
      throw format_error{"value must be " + std::to_string(minimum) + " to " + std::to_string(maximum)};
    }
    set(v);
  }};
  fields.push_back({std::move(label), std::to_string(value), [=](int direction){apply(std::clamp(value + direction * step, minimum, maximum));}, [=](std::string const &text){
    int64_t v{0};
    auto const result{std::from_chars(text.data(), text.data() + text.size(), v)};
    if(result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
      throw format_error{"enter a whole number"};
    }
    apply(v);
  }, enabled, true, {}, {}, 0});
}
void mission_editor::choices(std::string label, int value, std::vector<std::string> labels, std::function<void(int)> set, bool enabled) {
  auto display{value >= 0 && static_cast<size_t>(value) < labels.size() ? labels[static_cast<size_t>(value)] : std::to_string(value)};
  auto adjust{[value, labels, set](int direction){
    auto const n{static_cast<int>(labels.size())};
    if(n) {
      set((value + direction + n) % n);
    }
  }};
  fields.push_back({std::move(label), std::move(display), std::move(adjust), {}, enabled, true, std::move(labels), std::move(set), value});
}
void mission_editor::text(std::string label, std::string value, size_t limit, std::function<void(std::string const&)> set, bool enabled) {
  fields.push_back({std::move(label), value, {}, [=](std::string const &v){
    if(v.size() > limit) {
      throw format_error{"text is too long"};
    }
    set(v);
  }, enabled, true, {}, {}, 0});
}
void mission_editor::form() {
  fields.clear();
  auto const full{scenario.header[11] == 0};
  if(page == 0) {
    if(!scenario.aircraft.empty()) {
      aircraft = std::min(aircraft, scenario.aircraft.size() - 1);
      auto &a{scenario.aircraft[aircraft]};
      number("Flight", static_cast<int64_t>(aircraft + 1), 1, static_cast<int64_t>(scenario.aircraft.size()), 1, [this](int64_t v){
        aircraft = static_cast<size_t>(v - 1);
        waypoint_index = 0;
      });
      fields.back().changes_mission = false;
      bool const own{a.side == scenario.header[10]};
      bool const all{allowed(0x200)};
      bool const editable{route_editable()};
      choices("Side", a.side, sides, [&a](int v){a.side = static_cast<uint8_t>(v);}, all);
      std::vector<std::string> types;
      for(auto const &t : catalogue.aircraft) {
        types.push_back(t.name);
      }
      choices("Aircraft", a.type, types, [this, &a](int v){
        a.type = static_cast<uint8_t>(v);
        a.fuel = catalogue.aircraft[a.type].fuel_capacity;
        a.sortie = 0;
        a.payloads.clear();
        if(!player_flyable(a.type) && a.skills[0] == 4) {
          a.skills[0] = 2;
        }
        editor::validate_route(a, catalogue.aircraft[a.type].limits, airports);
      }, all || (own && allowed(0x2000)));
      number("Wing size", a.wing_size_index + 1, 1, 4, 1, [&a](int64_t v){a.wing_size_index = static_cast<uint8_t>(v - 1);}, all || (own && allowed(0x400)));
      choices("Sortie", a.sortie, sorties, [this, &a](int v){
        for(int j{0}; j < 14; ++j) {
          auto const next{(v + j) % 14};
          if(catalogue.aircraft[a.type].sorties & (1 << next)) {
            a.sortie = static_cast<uint8_t>(next);
            return;
          }
        }
      }, all || (own && allowed(0x800)));
      for(size_t j{0}; j < 4; ++j) {
        auto labels{skills};
        if(j || !player_flyable(a.type)) {
          labels.pop_back();
        }
        choices(j ? "Wingman " + std::to_string(j) : "Leader", a.skills[j], labels, [this, &a, j](int v){
          if(v == 4) {
            for(auto &other : scenario.aircraft) {
              if(other.skills[0] == 4) {
                other.skills[0] = 2;
              }
            }
          }
          a.skills[j] = static_cast<uint8_t>(v);
        }, all || (own && allowed(0x400)));
      }
      number("Start time (seconds)", a.start_tick / 16, 0, 99 * 86400, 60, [&a](int64_t v){a.start_tick = static_cast<uint32_t>(v * 16);}, all || (own && allowed(0x1000)));
      choices("Random factor", (a.flags & 64) != 0, {"Off", "On"}, [&a](int v){a.flags = static_cast<uint16_t>((a.flags & ~64U) | (v ? 64 : 0));}, all || (own && allowed(0x4000)));
      number("Fuel (percent)", int64_t{a.fuel} * 100 / catalogue.aircraft[a.type].fuel_capacity, 20, 100, 10, [this, &a](int64_t v){
        a.fuel = static_cast<uint32_t>(catalogue.aircraft[a.type].fuel_capacity * ((v / 10) * 10) / 100);
      }, all || (own && allowed(0x10000)));
      std::vector<std::string> presets{"Custom"};
      std::vector<size_t> indices;
      int preset{0};
      for(size_t j{0}; j < catalogue.aircraft[a.type].presets.size(); ++j) {
        auto const &p{catalogue.aircraft[a.type].presets[j]};
        if(p.sorties & (1 << a.sortie)) {
          presets.push_back(p.name);
          indices.push_back(j);
          if(a.payloads == p.payloads) {
            preset = static_cast<int>(indices.size());
          }
        }
      }
      choices("Payload", preset, presets, [this, &a, indices](int v){
        if(v) {
          a.payloads = catalogue.aircraft[a.type].presets[indices.at(static_cast<size_t>(v - 1))].payloads;
        }
      }, all || (own && allowed(0x8000)));
      if(!a.route.empty()) {
        waypoint_index = std::min(waypoint_index, a.route.size() - 1);
        auto &w{a.route[waypoint_index]};
        number("Waypoint", static_cast<int64_t>(waypoint_index + 1), 1, static_cast<int64_t>(a.route.size()), 1, [this](int64_t v){waypoint_index = static_cast<size_t>(v - 1);});
        fields.back().changes_mission = false;
        auto validate_point{[this, &a]{editor::validate_route(a, catalogue.aircraft[a.type].limits, airports);}};
        choices("Action", w.command, commands, [&w, validate_point](int v){
          w.command = static_cast<uint16_t>(v);
          validate_point();
        }, editable);
        number("Altitude (m)", w.position[1] / 32, 0, 24000, 100, [&w, validate_point](int64_t v){
          w.position[1] = static_cast<int32_t>(v * 32);
          validate_point();
        }, editable);
        number("Speed (km/h)", int64_t{w.speed} * 18 / 10, 0, 5000, 50, [&w, validate_point](int64_t v){
          w.speed = static_cast<int16_t>(v * 10 / 18);
          validate_point();
        }, editable);
        number("Command argument", w.argument, 0, 65535, 1, [&w](int64_t v){w.argument = static_cast<uint16_t>(v);}, editable);
        number("Initial waypoint", a.initial_waypoint, 1, std::max<int64_t>(1, static_cast<int64_t>(a.route.size()) - 1), 1, [&a](int64_t v){a.initial_waypoint = static_cast<uint16_t>(v);}, editable);
        button("Delete waypoint", [this, &a]{
          a.route.erase(a.route.begin() + static_cast<ptrdiff_t>(waypoint_index));
          waypoint_index = 0;
          editor::validate_route(a, catalogue.aircraft[a.type].limits, airports);
        }, editable && a.route.size() > 1);
      }
      button("Delete flight", [this]{erase_aircraft();}, editable);
    }
    button("Add flight", [this]{add_aircraft();}, allowed(0x20));
  } else if(page == 1) {
    auto list{objects()};
    if(!list.empty()) {
      object = std::min(object, list.size() - 1);
      auto &r{scenario.records[list[object]]};
      number("Object", static_cast<int64_t>(object + 1), 1, static_cast<int64_t>(list.size()), 1, [this](int64_t v){object = static_cast<size_t>(v - 1);});
      fields.back().changes_mission = false;
      binary_view const raw{r.payload};
      bool editable{full};
      if(r.kind == 2) {
        editable = !(raw.read<uint16_t>(0) & 0x10) && (full || (scenario.header[11] == 4 && r.payload[2] == scenario.header[10]));
        std::vector<std::string> types;
        std::vector<int> indices;
        int current{0};
        auto const shape{raw.read<uint16_t>(19)};
        int category{r.payload[3] == 255 ? 16 : 0};
        if(!category) {
          for(auto const &unit : catalogue.objects) {
            if((unit.flags & 7) && unit.type == r.payload[3]) {
              category = unit.flags & 7;
              break;
            }
          }
        }
        for(size_t j{1}; j < catalogue.objects.size(); ++j) {
          auto const &unit{catalogue.objects[j]};
          if(!(unit.flags & category)) {
            continue;
          }
          if(category == 16 ? j == shape : unit.type == r.payload[3]) {
            current = static_cast<int>(indices.size());
          }
          types.push_back(unit.name);
          indices.push_back(static_cast<int>(j));
        }
        choices("Type", current, types, [this, &r, indices, category](int v){
          auto const j{indices.at(static_cast<size_t>(v))};
          r.payload[3] = category == 16 ? 255 : static_cast<uint8_t>(catalogue.objects[static_cast<size_t>(j)].type);
          put(r.payload, 19, static_cast<uint16_t>(j));
        }, editable);
        choices("Random factor", (raw.read<uint16_t>(0) & 64) != 0, {"Off", "On"}, [&r](int v){
          put(r.payload, 0, static_cast<uint16_t>((binary_view{r.payload}.read<uint16_t>(0) & ~64U) | (v ? 64 : 0)));
        }, editable);
        choices("Side", r.payload[2], sides, [&r](int v){r.payload[2] = static_cast<uint8_t>(v);}, full);
        choices("Skill", r.payload[18], {skills.begin(), skills.begin() + 4}, [&r](int v){r.payload[18] = static_cast<uint8_t>(v);}, editable);
        number("Heading (degrees)", raw.read<uint16_t>(16) * 360 / 16384, 0, 359, 15, [&r](int64_t v){put(r.payload, 16, static_cast<uint16_t>(v * 16384 / 360));}, editable);
      } else if(r.kind == 8) {
        editable = allowed(0x10);
        std::array<std::string_view, 15> constexpr failures{"Radar", "", "EOS", "MLWS", "Hydraulics", "Autopilot", "Left engine", "Right engine", "Pitot", "", "Helmet sight", "ACS", "ECM", "HUD", "MFD"};
        for(size_t j{0}; j < failures.size(); ++j) {
          if(!failures[j].empty()) {
            choices(std::string{failures[j]}, (raw.read<uint16_t>(0) >> j) & 1, {"Working", "Failed"}, [&r, j](int v){
              auto const mask{binary_view{r.payload}.read<uint16_t>(0)};
              put(r.payload, 0, static_cast<uint16_t>((mask & ~(1U << j)) | (static_cast<unsigned>(v) << j)));
            }, editable);
          }
        }
        number("Delay (seconds)", raw.read<uint32_t>(2) / 16, 0, 99 * 86400, 60, [&r](int64_t v){put(r.payload, 2, static_cast<uint32_t>(v * 16));}, allowed(0x10));
        number("Random delay (seconds)", raw.read<uint32_t>(6) / 16, 0, 99 * 86400, 60, [&r](int64_t v){put(r.payload, 6, static_cast<uint32_t>(v * 16));}, allowed(0x10));
      } else if(r.kind == 12) {
        choices("Scenery target", r.payload[0], {"Hostile", "Friendly"}, [&r](int v){r.payload[0] = static_cast<uint8_t>(v);}, full);
      }
      button("Delete object", [this, list]{
        scenario.records.erase(scenario.records.begin() + static_cast<ptrdiff_t>(list[object]));
        object = 0;
      }, editable);
    }
    button("Add ground unit", [this]{add_object(2);}, allowed(0x40));
    button("Add system failure", [this]{add_object(8);}, allowed(0x10));
    button("Add scenery target", [this]{add_object(12);}, full);
  } else if(page == 2) {
    text("Title", scenario.title, 120, [this](auto const &v){scenario.title = v;}, full);
    text("Briefing", scenario.briefing, 12000, [this](auto const &v){scenario.briefing = v;}, full);
    choices("Player side", scenario.header[10], sides, [this](int v){scenario.header[10] = static_cast<uint8_t>(v);}, full);
    number("Start time (seconds)", binary_view{scenario.header}.read<uint32_t>(2) / 16, 0, 99 * 86400, 3600, [this](int64_t v){put(scenario.header, 2, static_cast<uint32_t>(v * 16));}, full);
    for(size_t j{0}; j < 4; ++j) {
      std::array<std::string, 4> const labels{"Allow hard landings", "Disable external views", "Permit recovery", "Show all map objects"};
      choices(labels[j], (scenario.header[14] >> j) & 1, {"Off", "On"}, [this, j](int v){
        scenario.header[14] = static_cast<uint8_t>((scenario.header[14] & ~(1U << j)) | (static_cast<unsigned>(v) << j));
      }, j == 0 || scenario.header[11] <= 1);
    }
    choices("Survivability", scenario.header[38], {"Realistic", "Normal", "Good", "High"}, [this](int v){scenario.header[38] = static_cast<uint8_t>(v);});
    choices("Minimum skill", scenario.header[12], {skills.begin(), skills.begin() + 4}, [this](int v){
      scenario.header[12] = static_cast<uint8_t>(v);
      scenario.header[13] = std::max(scenario.header[12], scenario.header[13]);
    });
    choices("Maximum skill", scenario.header[13], {skills.begin(), skills.begin() + 4}, [this](int v){
      scenario.header[13] = static_cast<uint8_t>(v);
      scenario.header[12] = std::min(scenario.header[12], scenario.header[13]);
    });
    fields.push_back({"Classification", std::array<std::string, 5>{"Unclassified", "Training", "Pilot", "Squadron leader", "General"}.at(std::min<size_t>(4, scenario.header[11])), {}, {}, false, true, {}, {}, 0});
    if(!full) {
      text("Declassify (password)", "", 7, [this](auto const &v){
        if(!editor::declassify(scenario, v)) {
          throw format_error{"incorrect mission password"};
        }
      });
    } else {
      choices("Classify as", pending_classification - 1, {"Training", "Pilot", "Squadron leader", "General"}, [this](int v){pending_classification = v + 1;});
      fields.back().changes_mission = false;
      text("Mission password", classification_password, 7, [this](auto const &v){classification_password = v;});
      fields.back().changes_mission = false;
      button("Apply classification", [this]{
        editor::classify(scenario, static_cast<uint8_t>(pending_classification), classification_password);
        classification_password.clear();
      });
    }
  } else {
    auto i{std::ranges::find(scenario.records, uint16_t{10}, &mission_record::kind)};
    if(i == scenario.records.end()) {
      button("Add weather settings", [this]{scenario.records.push_back(editor::default_weather(data.trigonometry));}, allowed(4));
    } else {
      auto &r{*i};
      binary_view const raw{r.payload};
      auto word{[this, &r, &raw](std::string label, size_t at, int low, int high, int step){
        number(label, raw.read<int16_t>(at), low, high, step, [&r, at](int64_t v){put(r.payload, at, static_cast<int16_t>(v));}, allowed(4));
      }};
      word("Temperature (C)", 28, -15, 35, 1);
      word("Pressure (mb)", 30, 867, 1067, 1);
      choices("Clouds", raw.read<int16_t>(48), {"Clear", "Light"}, [&r](int v){put(r.payload, 48, static_cast<int16_t>(v));}, allowed(4));
      number("Cloud base (m)", raw.read<int32_t>(40) / 32, 2000, 4000, 100, [&r](int64_t v){put(r.payload, 40, static_cast<int32_t>(v * 32));}, allowed(4));
      number("50m wind (km/h)", raw.read<int16_t>(36) * 18 / 10, 0, 54, 9, [&r](int64_t v){put(r.payload, 36, static_cast<int16_t>(v * 10 / 18));}, allowed(4));
      word("50m direction (degrees)", 38, 0, 359, 15);
      number("1000m wind (km/h)", raw.read<int16_t>(32) * 18 / 10, 0, 99, 9, [&r](int64_t v){put(r.payload, 32, static_cast<int16_t>(v * 10 / 18));}, allowed(4));
      word("1000m direction (degrees)", 34, 0, 359, 15);
      for(size_t j{0}; j < 3; ++j) {
        auto const at{8 + j * 2};
        std::array<std::string, 3> const names{"Mountain turbulence (m/s)", "2000m turbulence (m/s)", "8000m turbulence (m/s)"};
        std::vector<std::string> strengths;
        for(int n{0}; n <= std::array<int, 3>{30, 20, 15}[j]; ++n) {
          strengths.push_back(std::to_string(n / 2) + (n % 2 ? ".5" : ""));
        }
        choices(names[j], raw.read<int16_t>(at), strengths, [&r, at](int v){put(r.payload, at, static_cast<int16_t>(v));}, allowed(4));
      }
      button("Weather defaults", [this, &r]{r = editor::default_weather(data.trigonometry);}, allowed(4));
    }
  }
  if(!fields.empty()) {
    selected = std::min(selected, fields.size() - 1);
  }
  if(selected < scroll) {
    scroll = selected;
  }
  if(selected >= scroll + 12) {
    scroll = selected - 11;
  }
}
} // namespace flanker
