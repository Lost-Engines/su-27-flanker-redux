#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include "platform/user_files.h"
#include "editor/defaults.h"
#include "editor/mission_rules.h"
#include "mission_editor.h"

namespace flanker {
namespace {
template<typename T, typename B> void put(B &bytes, size_t const at, T const value) {
  auto const bits{static_cast<std::make_unsigned_t<T>>(value)};
  for(size_t j{0}; j < sizeof(T); ++j) {
    bytes.at(at + j) = static_cast<uint8_t>(bits >> (j * 8));
  }
}
auto integer(std::string const &value, int const low, int const high)->int {
  int n{0};
  auto const result{std::from_chars(value.data(), value.data() + value.size(), n)};
  if(result.ec != std::errc{} || result.ptr != value.data() + value.size() || n < low || n > high) {
    throw format_error{"Enter a number from " + std::to_string(low) + " to " + std::to_string(high)};
  }
  return n;
}
std::array<int, 13> constexpr failures{0, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14};
std::array<int, 13> constexpr failure_controls{2000, 2010, 2015, 2020, 2025, 2030, 2035, 2040, 2050, 2055, 2060, 2065, 2070};
std::array<std::string_view, 5> constexpr sides{"Unknown", "Russia", "Ukraine", "USA", "Turkey"};
std::array<int, 9> constexpr visibility_controls{3002, 3003, 3004, 3005, 3010, 3011, 3009, 3014, 3015};
// The Side list starts with All and ends with Unknown (mission side 0).
std::array<int, 6> constexpr visibility_sides{-1, 1, 2, 3, 4, 0};
} // anonymous namespace
void mission_editor::bind(int const id, int const source_page, std::string const &label) {
  page = source_page;
  form();
  auto const found{std::ranges::find(fields, label, &field::label)};
  if(found == fields.end()) {
    dialog->get(id).enabled = false;
    return;
  }
  auto &c{dialog->get(id)};
  c.value = c.definition.type == "#128" ? c.definition.text : found->value;
  c.items = found->options;
  c.selection = found->selection;
  c.checked = c.selection != 0;
  c.enabled = found->enabled;
  c.modified = false;
  if(id == 902 && dialog->id == 101) {
    c.items = {"1", "2", "3", "4"};
    c.selection = std::clamp(std::stoi(c.value) - 1, 0, 3);
  }
  bindings.push_back({id, source_page, label});
}
void mission_editor::populate_times(uint32_t const ticks, std::array<int, 4> const ids) {
  auto seconds{ticks / 16};
  std::array<unsigned, 4> const values{seconds / 86400 + 1, seconds / 3600 % 24, seconds / 60 % 60, seconds % 60};
  for(size_t i{0}; i < ids.size(); ++i) {
    dialog->get(ids[i]).value = std::format("{:02}", values[i]);
  }
}
auto mission_editor::read_times(std::array<int, 4> const ids) const->uint32_t {
  unsigned const day{static_cast<unsigned>(integer(dialog->get(ids[0]).value, 1, 100) - 1)};
  unsigned const hour{static_cast<unsigned>(integer(dialog->get(ids[1]).value, 0, 23))};
  unsigned const minute{static_cast<unsigned>(integer(dialog->get(ids[2]).value, 0, 59))};
  unsigned const second{static_cast<unsigned>(integer(dialog->get(ids[3]).value, 0, 59))};
  return ((day * 24 + hour) * 3600 + minute * 60 + second) * 16;
}
auto mission_editor::modeless(int const id)->bool {
  return id == 101 || id == 108 || id == 113 || id == 114 || id == 130 || id == 133;
}
void mission_editor::update_visibility_controls(bool const reload) {
  auto &d{*dialog};
  std::array<bool, 5> shown{}, hidden{};
  int const side{visibility_sides.at(static_cast<size_t>(hidden_side))};
  auto count_unit{[&](uint8_t country, size_t group, uint16_t flags){
    size_t const index{std::min<size_t>(4, country)};
    if(side < 0 || static_cast<size_t>(side) == index) {
      (unit_hidden(country, group, flags) ? hidden : shown)[group] = true;
    }
  }};
  for(auto const &a : scenario.aircraft) {
    if(!(a.flags & 32)) {
      count_unit(a.side, 0, a.flags);
    }
  }
  bool targets{false};
  for(auto const &r : scenario.records) {
    if(r.kind == 2 && !(binary_view{r.payload}.read<uint16_t>(0) & (32 | 128))) {
      count_unit(r.payload[2], unit_filter(r), r.payload[0]);
    } else if(r.kind == 12) {
      targets = true;
    }
  }
  bool pending{false};
  auto check{[&](int id, bool enabled, bool checked, bool mixed = false){
    auto &c{d.get(id)};
    if(reload) {
      c.enabled = enabled;
      c.checked = checked;
      c.mixed = mixed;
    }
    c.modified = enabled && (c.checked != checked || c.mixed != mixed);
    pending |= c.modified;
  }};
  for(size_t j{0}; j < shown.size(); ++j) {
    check(visibility_controls[j], shown[j] || hidden[j], shown[j] && !hidden[j], shown[j] && hidden[j]);
  }
  check(3011, targets, targets && show_target_markers);
  check(3009, true, show_airfields);
  check(3014, true, show_range_rings[0]);
  check(3015, true, show_range_rings[1]);
  d.get(1071).enabled = pending;
}
void mission_editor::park_dialog() {
  if(!dialog || !modeless(dialog->id)) {
    return;
  }
  apply_dialog();
  panels.push_back(std::move(*dialog));
  dialog.reset();
  bindings.clear();
  dialog_before.reset();
}
void mission_editor::refresh_panels() {
  auto old{std::move(panels)};
  panels.clear();
  for(auto const &p : old) {
    if((p.id == 101 || p.id == 113 || p.id == 114 || p.id == 133) && scenario.aircraft.empty()) {
      continue;
    }
    if((p.id == 108 || p.id == 130) && objects().empty()) {
      continue;
    }
    show_dialog(p.id);
    dialog->move(p.area.x, p.area.y);
    panels.push_back(std::move(*dialog));
    dialog.reset();
    bindings.clear();
    dialog_before.reset();
  }
}
void mission_editor::show_dialog(int const id) {
  if(dialog && dialog->id != id && modeless(dialog->id)) {
    park_dialog();
  }
  std::erase_if(panels, [id](auto const &p){return p.id == id;});
  bindings.clear();
  dialog.emplace(data.editor_ui, id);
  menus.close();
  dialog_before = scenario;
  dirty_before = dirty;
  auto &d{*dialog};
  if(id == 101) {
    // DOS MAPEWIN.RES gives the left column more label space than SCE's
    // proportional-font template. Keep its bounds with our DOS bitmap font.
    for(auto &c : d.controls) {
      auto &b{c.definition.bounds};
      if(c.definition.type == "#130" && b.x == 5) {
        bool const wing{b.y == 40};
        b.x = wing ? 6 : 9;
        b.width = wing ? 38 : 35;
      }
    }
    for(int const key : {900, 901, 902, 903}) {
      d.get(key).definition.bounds.x = 46;
    }
    // Retain SCE's day field alongside the three DOS clock fields.
    std::array<int, 4> const clock_fields{1002, 904, 909, 910};
    for(size_t i{0}; i < clock_fields.size(); ++i) {
      d.get(clock_fields[i]).definition.bounds.x = 46 + static_cast<int>(i) * 16;
    }
    for(auto const &[control, label] : std::initializer_list<std::pair<int, std::string>>{{900, "Side"}, {901, "Aircraft"}, {902, "Wing size"}, {903, "Sortie"}, {905, "Leader"}, {906, "Wingman 1"}, {907, "Wingman 2"}, {908, "Wingman 3"}, {1014, "Random factor"}}) {
      bind(control, 0, label);
    }
    if(scenario.aircraft.empty()) {
      return;
    }
    auto const &a{scenario.aircraft[aircraft]};
    populate_times(a.start_tick + binary_view{scenario.header}.read<uint32_t>(2), {1002, 904, 909, 910});
    bool const editable{allowed(0x200) || (a.side == scenario.header[10] && allowed(0x1000))};
    for(auto const key : {1002, 904, 909, 910}) {
      d.get(key).enabled = editable;
    }
    for(int j{0}; j < 3; ++j) {
      d.get(906 + j).enabled &= j < a.wing_size_index;
    }
    d.move(36, 60);
  } else if(id == 102) {
    bind(1011, 2, "Title");
    bind(1012, 2, "Briefing");
    bind(1100, 2, "Player side");
    populate_times(binary_view{scenario.header}.read<uint32_t>(2), {1002, 1005, 1013, 1014});
    for(auto const key : {1002, 1005, 1013, 1014}) {
      d.get(key).enabled = scenario.header[11] == 0;
    }
    d.get(32740).enabled = false;
  } else if(id == 107) {
    for(auto const &[control, label] : std::initializer_list<std::pair<int, std::string>>{{1100, "Pressure (mb)"}, {1002, "Temperature (C)"}, {1004, "Clouds"}, {1007, "Cloud base (m)"}, {1017, "50m wind (km/h)"}, {1021, "50m direction (degrees)"}, {1018, "1000m wind (km/h)"}, {1022, "1000m direction (degrees)"}, {1025, "Mountain turbulence (m/s)"}, {1026, "2000m turbulence (m/s)"}, {1027, "8000m turbulence (m/s)"}}) {
      bind(control, 3, label);
    }
    d.get(1040).enabled = allowed(4);
  } else if(id == 108) {
    for(auto const &[control, label] : std::initializer_list<std::pair<int, std::string>>{{3200, "Side"}, {3201, "Type"}, {3203, "Skill"}, {1099, "Random factor"}, {3065, "Heading (degrees)"}}) {
      bind(control, 1, label);
    }
    d.move(36, 60);
  } else if(id == 113) {
    bind(3120, 0, "Action");
    bind(3121, 0, "Altitude (m)");
    bind(3123, 0, "Speed (km/h)");
    auto const &point{scenario.aircraft.at(aircraft).route.at(waypoint_index)};
    int const speed{settings ? settings->units[0] : 1};
    int const altitude{settings ? settings->units[2] : 0};
    d.get(1098).value = altitude ? "ft" : "m";
    d.get(1038).value = std::array<std::string, 5>{"m/sec", "km/h", "ikm/h", "knots", "iknots"}.at(static_cast<size_t>(speed));
    d.get(3121).value = std::to_string(static_cast<int>(point.position[1] / 32.0 * (altitude ? 3.280839895 : 1)));
    double const density{std::sqrt((25000. - std::clamp(point.position[1] / 32, 0, 24000)) / (25000. + std::clamp(point.position[1] / 32, 0, 24000)))};
    double const factor{speed == 0 ? .5 : speed <= 2 ? 1.8 : 1800. / 1853};
    int const velocity{static_cast<int>(point.speed * factor * ((speed == 2 || speed == 4) ? density : 1))};
    d.get(3123).value = std::to_string(speed ? velocity + (velocity & 1) : velocity);
    d.definition.title = "Waypoint " + std::to_string(waypoint_index) + ": " + catalogue.aircraft.at(scenario.aircraft.at(aircraft).type).name;
    for(int key : {3125, 3126, 1113}) {
      d.get(key).enabled = route_editable();
    }
    // SU27.EXE 0x414014: locked routes run directly from point zero to
    // initial_waypoint; take-off and landing add fixed time allowances.
    auto const &a{scenario.aircraft.at(aircraft)};
    uint32_t ticks{a.start_tick + binary_view{scenario.header}.read<uint32_t>(2)};
    if(waypoint_index) {
      if(a.route.front().command == 1) {
        ticks += 960;
      }
      for(size_t j{a.initial_waypoint}; j <= waypoint_index && j < a.route.size(); ++j) {
        auto const &from{a.route[j == a.initial_waypoint ? 0 : j - 1]};
        auto const &to{a.route[j]};
        auto const distance{static_cast<uint32_t>(std::hypot(static_cast<double>(to.position[0]) - from.position[0], static_cast<double>(to.position[2]) - from.position[2]))};
        ticks += distance / static_cast<uint32_t>(to.speed < 190 ? 300 : to.speed);
      }
    }
    if(point.command == 2) {
      ticks += 3840;
    }
    populate_times(ticks, {1002, 1085, 1086, 1087});
    if(waypoint_index && waypoint_index < a.initial_waypoint) {
      for(int id : {1002, 1085, 1086, 1087}) {
        d.get(id).value = "--";
      }
    }
    if(selection_kind != 1) {
      d.definition.title = "No selected waypoint";
      bindings.clear();
      for(auto &c : d.controls) {
        if(c.definition.type == "#129" || c.definition.type == "#133" || (c.definition.type == "#128" && (c.definition.style & 15) != 7)) {
          c.enabled = false;
        }
      }
    }
    d.move(430, 60);
  } else if(id == 114) {
    bind(3140, 0, "Payload");
    bind(3141, 0, "Fuel (percent)");
    d.get(3141).items.clear();
    for(int i{20}; i <= 100; i += 10) {
      d.get(3141).items.push_back(std::to_string(i) + "%");
    }
    auto const &a{scenario.aircraft.at(aircraft)};
    d.get(3141).selection = std::clamp(static_cast<int>(a.fuel * 100 / catalogue.aircraft[a.type].fuel_capacity) / 10 - 2, 0, 8);
    std::map<uint16_t, unsigned> totals;
    for(auto const &[quantity, weapon] : a.payloads) {
      if(quantity && weapon) {
        totals[weapon] += quantity;
      }
    }
    int64_t weight{0};
    for(auto const &[weapon, quantity] : totals) {
      auto const raw{data.editor_image.read(0x451ca0 + weapon * 20U, 20)};
      binary_view const item{raw};
      d.get(3142).items.push_back(std::format("{} {}", quantity, item.terminated_string(0)));
      weight += int64_t{item.read<int16_t>(16)} * quantity;
    }
    auto const empty{catalogue.aircraft[a.type].empty_mass};
    auto mass{[&](int64_t kg){
      bool const pounds{settings && settings->units[1]};
      return std::to_string(static_cast<int64_t>(static_cast<double>(kg) * (pounds ? 2.20462262 : 1))) + (pounds ? " lb" : " kg");
    }};
    d.get(3143).value = mass(weight);
    d.get(3144).value = mass(a.fuel);
    d.get(3145).value = mass(empty);
    d.get(3146).value = mass(weight + empty + a.fuel);
    d.move(36, 265);
  } else if(id == 119) {
    d.get(1052).value = scenario.title;
    d.get(1053).selection = scenario.header[11];
    d.set_focus(1053);
  } else if(id == 122) {
    d.set_focus(1059);
  } else if(id == 125) {
    bind(3090, 2, "Minimum skill");
    bind(3091, 2, "Maximum skill");
    bind(3096, 2, "Allow hard landings");
    bind(3097, 2, "Disable external views");
    bind(1014, 2, "Permit recovery");
    bind(3098, 2, "Show all map objects");
    for(int j{0}; j < 4; ++j) {
      d.get(3092 + j).checked = scenario.header[38] == j;
    }
  } else if(id == 112) {
    for(size_t j{0}; j < failures.size(); ++j) {
      int const control{failure_controls[j]};
      auto &box{d.get(control)};
      box.enabled = allowed(0x10);
      uint32_t start{0};
      uint32_t random{0};
      for(auto const &r : scenario.records) {
        if(r.kind == 8 && (binary_view{r.payload}.read<uint16_t>(0) & (1 << failures[j]))) {
          box.checked = true;
          start = binary_view{r.payload}.read<uint32_t>(2) / 16;
          random = binary_view{r.payload}.read<uint32_t>(6) / 16;
          break;
        }
      }
      d.get(control + 1).value = std::to_string(start / 3600);
      d.get(control + 2).value = std::to_string(start / 60 % 60);
      d.get(control + 3).value = std::to_string(random / 3600);
      d.get(control + 4).value = std::to_string(random / 60 % 60);
      for(int i{1}; i <= 4; ++i) {
        d.get(control + i).enabled = box.enabled && box.checked;
      }
    }
    d.get(1021).enabled = allowed(0x10);
  } else if(id == 104) {
    d.get(3000).items = {"All", "Russia", "Ukraine", "USA", "Turkey", "Unknown"};
    d.get(3000).selection = hidden_side;
    update_visibility_controls(true);
  } else if(id == 130) {
    auto const list{objects()};
    if(object < list.size()) {
      bool const defend{scenario.records[list[object]].payload[0] != 0};
      d.get(3040).checked = !defend;
      d.get(3041).checked = defend;
    }
  } else if(id == 133) {
    auto const &a{scenario.aircraft.at(aircraft)};
    populate_times(a.start_tick + binary_view{scenario.header}.read<uint32_t>(2), {1002, 3050, 3051, 3052});
    // SU27.EXE 0x41cb71: route time includes take-off/landing allowances;
    // the fuel percentage is the original range/weight estimate, not a simulation.
    int64_t distance{0};
    int64_t ticks{0};
    int manoeuvres{0};
    if(!a.route.empty() && a.route.front().command == 1) {
      ticks += 960;
      ++manoeuvres;
    }
    for(size_t j{1}; j < a.route.size(); ++j) {
      auto const &from{a.route[j - 1]};
      auto const &to{a.route[j]};
      auto const length{static_cast<int64_t>(std::hypot(static_cast<double>(to.position[0]) - from.position[0], static_cast<double>(to.position[2]) - from.position[2]))};
      distance += length;
      ticks += length / (to.speed < 190 ? 300 : to.speed);
      if(to.command == 6) {
        ++manoeuvres;
      }
    }
    if(!a.route.empty() && a.route.back().command == 2) {
      ticks += 3840;
      ++manoeuvres;
    }
    d.get(3053).value = std::to_string(ticks / 57600);
    d.get(3054).value = std::to_string(ticks / 960 % 60);
    d.get(3055).value = std::to_string(ticks / 16 % 60);
    bool const nautical{settings && settings->units[3]};
    d.get(3056).value = std::to_string(distance / (nautical ? 59296 : 32000)) + (nautical ? " nm" : " km");
    auto average{ticks ? distance / ticks : 0};
    average += average & 1;
    int const unit{settings ? settings->units[0] : 1};
    average = unit == 0 ? average / 2 : unit <= 2 ? average * 18 / 10 : average * 1800 / 1853;
    if(unit) {
      average += average & 1;
    }
    d.get(3057).value = std::to_string(average) + std::array<std::string, 5>{" m/sec", " km/h", " ikm/h", " knots", " iknots"}.at(static_cast<size_t>(unit));
    auto const &specs{catalogue.aircraft[a.type]};
    int64_t const empty{specs.empty_mass};
    int64_t const range{int64_t{specs.range} * 3200};
    int64_t weapons{0};
    for(auto const &[quantity, weapon] : a.payloads) {
      if(quantity && weapon) {
        weapons += int64_t{binary_view{data.editor_image.read(0x451cb0 + uint32_t{weapon} * 20, 2)}.read<int16_t>(0)} * quantity;
      }
    }
    if(range > 0 && empty > weapons) {
      auto const portions{(distance - 1 + range) / range};
      d.get(3059).value = std::to_string(((empty * portions / (empty - weapons) + manoeuvres / 2) * 5 + 5) * 2) + "%";
    }
    d.move(360, 265);
  } else if(id == 103) {
    populate_preview();
  } else if(id == 199 && settings) {
    settings_before = *settings;
    auto &devices{d.get(1065)};
    devices.items.clear();
    joystick_devices.clear();
    int remembered{-1};
    for(int j{GLFW_JOYSTICK_1}; j <= GLFW_JOYSTICK_LAST; ++j) {
      if(!glfwJoystickPresent(j)) {
        continue;
      }
      auto const *name{glfwGetJoystickName(j)};
      auto const *guid{glfwGetJoystickGUID(j)};
      if(!name || !guid) {
        continue;
      }
      devices.items.emplace_back(name);
      joystick_devices.push_back(j);
      if(settings->device_guid == guid && settings->device_name == name && (remembered < 0 || settings->device_index == j)) {
        remembered = static_cast<int>(joystick_devices.size()) - 1;
      }
    }
    if(joystick_devices.empty()) {
      message("Joystick not present", "Joystick is not detected in the system.\nFirst, install your joystick, then calibrate it from within Flanker.");
      return;
    }
    devices.selection = std::max(0, remembered);
    d.get(3070).checked = settings->joystick;
    d.get(3071).checked = settings->axes[3] >= 0;
    d.get(3072).checked = settings->axes[2] >= 0;
    d.controls.push_back({{0x50010000, {217, 123, 91, 14}, 9000, "#128", "Axes and buttons..."}, "Axes and buttons...", {}});
    // Preview the selected hardware immediately; the Use checkbox controls flight.
    joystick_options(false);
  } else if(id == 117) {
    d.definition.title = saving ? "Save As" : "Open";
    d.get(561).visible = !saving;
    d.get(3177).items = {"Missions", "New missions", "My missions", "Saved situations", "Recordings", "Debriefings"};
    d.get(3177).selection = saving ? 2 : 0;
    d.get(3170).value = saving ? filename() + (path.empty() ? ".mis" : "") : "*.mis;*.trk";
    for(auto &c : d.controls) {
      if(c.definition.id == 65535 && c.value == "&Drives:") {
        c.value = "&Folder:";
      }
    }
    file_directory = saving ? user_data_directory() / "missions" : directory / "mission";
    refresh_files();
    d.set_focus(saving ? 3170 : 3171);
  }
}
void mission_editor::apply_dialog() {
  if(!dialog) {
    return;
  }
  auto &d{*dialog};
  auto const before{scenario};
  try {
    for(auto const &binding : bindings) {
      auto const c{d.get(binding.control)};
      if(!c.modified || !c.enabled) {
        continue;
      }
      page = binding.page;
      form();
      auto const found{std::ranges::find(fields, binding.label, &field::label)};
      if(found == fields.end() || !found->enabled) {
        continue;
      }
      auto const f{*found};
      if(d.id == 114 && binding.control == 3141) {
        f.edit(std::to_string(20 + c.selection * 10));
      } else if(c.definition.type == "#128" && f.pick) {
        f.pick(c.checked ? 1 : 0);
      } else if(c.definition.type == "#133" && f.pick) {
        f.pick(c.selection);
      } else if(d.id == 113 && settings && (binding.control == 3121 || binding.control == 3123)) {
        double v{static_cast<double>(integer(c.value, 0, 100000))};
        if(binding.control == 3121) {
          if(settings->units[2]) {
            v /= 3.280839895;
          }
        } else {
          int const unit{settings->units[0]};
          if(unit == 0) {
            v *= 3.6;
          }
          if(unit >= 3) {
            v *= 1.853;
          }
          if(unit == 2 || unit == 4) {
            int const h{std::clamp(scenario.aircraft.at(aircraft).route.at(waypoint_index).position[1] / 32, 0, 24000)};
            v /= std::sqrt((25000. - h) / (25000. + h));
          }
        }
        f.edit(std::to_string(static_cast<int64_t>(std::lround(v))));
      } else if(f.edit) {
        f.edit(c.definition.type == "#133" && !c.items.empty() ? c.items.at(static_cast<size_t>(c.selection)) : c.value);
      } else if(f.pick && !f.options.empty()) {
        auto const choice{std::ranges::find(f.options, c.value)};
        if(choice == f.options.end()) {
          throw format_error{"Choose a valid value for " + f.label};
        }
        f.pick(static_cast<int>(choice - f.options.begin()));
      }
    }
    if(d.id == 101 && d.get(904).enabled) {
      auto const clock{binary_view{scenario.header}.read<uint32_t>(2)};
      auto const time{read_times({1002, 904, 909, 910})};
      if(time < clock) {
        throw format_error{"Aircraft start precedes the mission start"};
      }
      scenario.aircraft.at(aircraft).start_tick = time - clock;
    }
    if(d.id == 102 && scenario.header[11] == 0) {
      put(scenario.header, 2, read_times({1002, 1005, 1013, 1014}));
    }
    if(d.id == 119) {
      editor::classify(scenario, static_cast<uint8_t>(d.get(1053).selection), d.get(1059).value);
    }
    if(d.id == 122 && !editor::declassify(scenario, d.get(1059).value)) {
      throw format_error{"Incorrect mission password"};
    }
    if(d.id == 125) {
      for(int j{0}; j < 4; ++j) {
        if(d.get(3092 + j).checked) {
          scenario.header[38] = static_cast<uint8_t>(j);
        }
      }
    }
    if(d.id == 112 && allowed(0x10)) {
      uint16_t mask{0};
      for(int bit : failures) {
        mask = static_cast<uint16_t>(mask | (1 << bit));
      }
      for(auto &r : scenario.records) {
        if(r.kind == 8) {
          put(r.payload, 0, static_cast<uint16_t>(binary_view{r.payload}.read<uint16_t>(0) & ~mask));
        }
      }
      std::erase_if(scenario.records, [](auto const &r){return r.kind == 8 && !binary_view{r.payload}.template read<uint16_t>(0);});
      for(size_t j{0}; j < failures.size(); ++j) {
        int const c{failure_controls[j]};
        if(!d.get(c).checked) {
          continue;
        }
        uint32_t const start{static_cast<uint32_t>(integer(d.get(c + 1).value, 0, 2376) * 3600 + integer(d.get(c + 2).value, 0, 59) * 60)};
        uint32_t const random{static_cast<uint32_t>(integer(d.get(c + 3).value, 0, 2376) * 3600 + integer(d.get(c + 4).value, 0, 59) * 60)};
        mission_record r{8, bytes(10)};
        put(r.payload, 0, static_cast<uint16_t>(1 << failures[j]));
        put(r.payload, 2, start * 16);
        put(r.payload, 6, random * 16);
        scenario.records.push_back(std::move(r));
      }
    }
    if(d.id == 130 && scenario.header[11] == 0) {
      scenario.records.at(objects().at(object)).payload[0] = d.get(3041).checked ? 1 : 0;
    }
    if(d.id == 199 && settings) {
      joystick_options(true);
    }
    if(encode_mission(before) != encode_mission(scenario)) {
      history.push_back(before);
      dirty = true;
    }
    for(auto &c : d.controls) {
      c.modified = false;
    }
    form();
  } catch(...) {
    scenario = before;
    form();
    throw;
  }
}
void mission_editor::close_dialog(bool const cancel) {
  if(cancel && dialog_before) {
    scenario = *dialog_before;
    dirty = dirty_before;
  }
  if(cancel && settings_before && settings) {
    *settings = *settings_before;
  }
  dialog.reset();
  dialog_before.reset();
  settings_before.reset();
  bindings.clear();
  form();
}
void mission_editor::handle_dialog(gui::dialog_event const e) {
  if(!dialog) {
    return;
  }
  int const id{dialog->id};
  if(id == 117) {
    if(e.changed == 3177) {
      int const location{dialog->get(3177).selection};
      file_directory = location == 0 ? directory / "mission" : location == 1 ? directory / "mission/bonus" : user_data_directory() / (location == 2 ? "missions" : location == 3 ? "saves" : location == 4 ? "recordings" : "debriefs");
      refresh_files();
    }
    if(e.changed == 3173) {
      refresh_files();
    }
    if(e.changed == 3170) {
      overwrite_pending = false;
      dialog->notice.clear();
    }
    if(e.changed == 3171) {
      file_preview();
    }
    if(e.activated == 2) {
      close_dialog(true);
      deferred_command = 0;
      return;
    }
    if(e.activated == 1 || e.activated == 561) {
      std::filesystem::path selected{dialog->get(3170).value};
      if(!dialog->get(3170).modified && !files.empty()) {
        selected = files.at(static_cast<size_t>(dialog->get(3171).selection)).path;
      }
      if(selected.is_relative()) {
        selected = file_directory / selected;
      }
      if(std::filesystem::is_directory(selected)) {
        file_directory = selected;
        refresh_files();
        return;
      }
      if(saving) {
        if(selected.extension().empty()) {
          selected += ".mis";
        }
        if(std::filesystem::exists(selected) && !overwrite_pending) {
          overwrite_pending = true;
          dialog->notice = "File exists. Press OK again to replace it, or Cancel.";
          return;
        }
        save_as(selected);
        close_dialog(false);
        int const pending{deferred_command};
        deferred_command = 0;
        if(pending) {
          command(pending);
        }
      } else {
        auto const bytes{read_file(selected)};
        try {
          opened_debrief = decode_debrief(bytes);
          close_dialog(false);
          next = action::debrief;
          return;
        } catch(format_error const &) {}
        auto loaded{decode_mission(bytes)};
        close_dialog(false);
        open(selected, std::move(loaded));
        if(e.activated == 561) {
          command(32720);
        }
      }
    }
    return;
  }
  if(id == 120 || id == 138) {
    if(e.activated == 2) {
      close_dialog(false);
      deferred_command = 0;
    } else if(e.activated == 1) {
      close_dialog(false);
      dirty = false;
      int const pending{deferred_command};
      deferred_command = 0;
      command(pending);
    } else if(e.activated == 1054) {
      close_dialog(false);
      save();
      if(!dialog) {
        int const pending{deferred_command};
        deferred_command = 0;
        command(pending);
      }
    }
    return;
  }
  if(id == 112 && (e.changed || e.activated == 1021)) {
    for(int const control : failure_controls) {
      if(e.activated == 1021) {
        dialog->get(control).checked = false;
      }
      for(int i{1}; i <= 4; ++i) {
        dialog->get(control + i).enabled = allowed(0x10) && dialog->get(control).checked;
      }
    }
  }
  if(id == 125 && e.changed >= 3092 && e.changed <= 3095) {
    for(int j{3092}; j <= 3095; ++j) {
      dialog->get(j).checked = e.changed == j;
    }
  }
  if(id == 130 && (e.activated == 1022 || e.activated == 1023)) {
    auto const &record{scenario.records.at(objects().at(object))};
    binary_view const b{record.payload};
    previous_eye = eye;
    eye = {b.read<int32_t>(1), e.activated == 1022 ? 320000 : 16000, b.read<int32_t>(9)};
    cached = false;
  }
  if(id == 130 && (e.changed == 3040 || e.changed == 3041)) {
    dialog->get(3040).checked = e.changed == 3040;
    dialog->get(3041).checked = e.changed == 3041;
  }
  if(id == 104) {
    // The native Side selection carries the map-wide overlays into the new view.
    if(e.changed == 3000 || e.activated == 1071) {
      show_airfields = dialog->get(3009).checked;
      show_range_rings = {dialog->get(3014).checked, dialog->get(3015).checked};
    }
    if(e.changed == 3000) {
      hidden_side = dialog->get(3000).selection;
      update_visibility_controls(true);
      return;
    }
    if(e.activated == 3007 || e.activated == 3013) {
      for(int const control : visibility_controls) {
        auto &c{dialog->get(control)};
        if(c.enabled) {
          c.checked = e.activated == 3007;
          c.mixed = false;
        }
      }
    }
    if(e.activated == 2) {
      close_dialog(false);
    } else if(e.activated == 1071) {
      int const side{visibility_sides.at(static_cast<size_t>(hidden_side))};
      for(size_t j{0}; j < side_hidden.front().size(); ++j) {
        auto const &c{dialog->get(visibility_controls[j])};
        if(c.modified) {
          if(side < 0) {
            for(auto &country : side_hidden) {
              country[j] = !c.checked;
            }
          } else {
            side_hidden.at(static_cast<size_t>(side))[j] = !c.checked;
          }
        }
      }
      if(dialog->get(3011).enabled) {
        show_target_markers = dialog->get(3011).checked;
      }
      update_visibility_controls(true);
    } else if(e.changed || e.activated) {
      update_visibility_controls(false);
    }
    return;
  }
  if(id == 107 && e.activated == 1040) {
    auto const before{dialog_before};
    bool const was_dirty{dirty_before};
    auto found{std::ranges::find(scenario.records, uint16_t{10}, &mission_record::kind)};
    if(found != scenario.records.end()) {
      *found = editor::default_weather(data.trigonometry);
    } else {
      scenario.records.push_back(editor::default_weather(data.trigonometry));
    }
    show_dialog(107);
    dialog_before = before;
    dirty_before = was_dirty;
    dirty = true;
    return;
  }
  if(id == 101 && (e.changed == 901 || e.changed == 902 || e.changed == 903 || e.changed == 900)) {
    auto const before{dialog_before};
    bool const was_dirty{dirty_before};
    apply_dialog();
    show_dialog(101);
    dialog_before = before;
    dirty_before = was_dirty;
    return;
  }
  if(id == 101 && (e.activated == 630 || e.activated == 631 || e.activated == 632)) {
    apply_dialog();
    show_dialog(e.activated == 630 ? 133 : e.activated == 631 ? 113 : 114);
    return;
  }
  if(id == 114 && (e.changed == 3140 || e.changed == 3141)) {
    apply_dialog();
    show_dialog(114);
    return;
  }
  if(id == 113 && e.activated >= 3125 && e.activated <= 3128) {
    apply_dialog();
    auto &a{scenario.aircraft.at(aircraft)};
    if(e.activated == 3125 && route_editable() && a.route.size() < 32) {
      checkpoint();
      a.route.insert(a.route.begin() + static_cast<ptrdiff_t>(waypoint_index), a.route.at(waypoint_index));
    }
    if(e.activated == 3126 && route_editable() && a.route.size() > 1) {
      checkpoint();
      a.route.erase(a.route.begin() + static_cast<ptrdiff_t>(waypoint_index));
    }
    if(e.activated == 3127 && waypoint_index + 1 < a.route.size()) {
      ++waypoint_index;
    }
    if(e.activated == 3128 && waypoint_index) {
      --waypoint_index;
    }
    waypoint_index = std::min(waypoint_index, a.route.size() - 1);
    show_dialog(113);
    return;
  }
  if(id == 113 && e.activated == 1113 && route_editable()) {
    apply_dialog();
    checkpoint();
    auto &a{scenario.aircraft.at(aircraft)};
    a.initial_waypoint = static_cast<uint16_t>(waypoint_index);
  }
  if(id == 199 && settings) {
    if(e.changed == 1065 || e.changed == 3070 || e.changed == 3071 || e.changed == 3072) {
      joystick_options(false);
    }
    if(e.activated == 3076) {
      joystick_options(false);
      dialog->notice = calibrate_joystick(*settings) ? "Joystick centred" : "Select a connected joystick first";
    }
    if(e.activated == 3077 || e.activated == 3078) {
      joystick_options(false);
      auto s{*settings};
      s.joystick = true;
      auto sample{sample_joystick(s)};
      if(sample && settings->axes[3] >= 0 && std::abs(int{sample->axes[3]}) > 1000) {
        settings->invert[3] = settings->invert[3] != ((sample->axes[3] > 0) != (e.activated == 3077));
        dialog->notice = "Thrust lever direction calibrated";
      } else {
        dialog->notice = "Move the thrust lever to the requested end of its travel";
      }
    }
    if(e.activated == 9000) {
      joystick_options(false);
      gui::dialog_definition def;
      def.title = "Joystick axes and buttons";
      def.bounds = {0, 0, 280, 186};
      std::array<std::string, 4> const labels{"Roll", "Pitch", "Rudder", "Thrust"};
      for(int j{0}; j < 4; ++j) {
        def.controls.push_back({0x50000000, {8, 10 + j * 22, 45, 10}, 65535, "#130", labels[static_cast<size_t>(j)]});
        def.controls.push_back({0x50010003, {58, 8 + j * 22, 75, 90}, 9100 + j, "#133", ""});
        def.controls.push_back({0x50010003, {143, 10 + j * 22, 50, 10}, 9200 + j, "#128", "Invert"});
        def.controls.push_back({0x50010003, {199, 8 + j * 22, 75, 90}, 9300 + j, "#133", ""});
      }
      def.controls.push_back({0x50000000, {8, 103, 120, 10}, 65535, "#130", "Dead zone (percent):"});
      def.controls.push_back({0x50010000, {130, 101, 35, 13}, 9400, "#129", ""});
      def.controls.push_back({0x50000000, {8, 124, 264, 22}, 65535, "#130", "The right column assigns joystick buttons 1 through 4."});
      def.controls.push_back({0x50010001, {160, 164, 50, 14}, 1, "#128", "OK"});
      def.controls.push_back({0x50010000, {220, 164, 50, 14}, 2, "#128", "Cancel"});
      dialog.emplace(std::move(def));
      dialog->id = 20001;
      bindings.clear();
      int count{0};
      if(settings->device_index >= 0) {
        glfwGetJoystickAxes(settings->device_index, &count);
      }
      for(int j{0}; j < 4; ++j) {
        auto &axis{dialog->get(9100 + j)};
        axis.items = {"Unused"};
        for(int k{0}; k < std::max(count, 8); ++k) {
          axis.items.push_back("Axis " + std::to_string(k + 1));
        }
        axis.selection = settings->axes[static_cast<size_t>(j)] + 1;
        dialog->get(9200 + j).checked = settings->invert[static_cast<size_t>(j)];
        auto &button{dialog->get(9300 + j)};
        button.items = {"Unused", "Fire", "Lock", "Weapon", "Centre"};
        auto const mask{settings->buttons[static_cast<size_t>(j)]};
        button.selection = mask == 1 ? 1 : mask == 16 ? 2 : mask == 2 ? 3 : mask == 32 ? 4 : 0;
      }
      dialog->get(9400).value = std::to_string(settings->dead_zone);
      return;
    }
  }
  if(id == 20001 && (e.activated == 1 || e.activated == 2)) {
    if(e.activated == 1) {
      auto updated{*settings};
      updated.dead_zone = integer(dialog->get(9400).value, 0, 20);
      for(size_t j{0}; j < 4; ++j) {
        updated.axes[j] = dialog->get(9100 + static_cast<int>(j)).selection - 1;
        updated.invert[j] = dialog->get(9200 + static_cast<int>(j)).checked;
        updated.buttons[j] = std::array<uint16_t, 5>{0, 1, 16, 2, 32}.at(static_cast<size_t>(dialog->get(9300 + static_cast<int>(j)).selection));
      }
      *settings = updated;
    }
    auto const before{settings_before};
    show_dialog(199);
    settings_before = before;
    return;
  }
  if(id == 103) {
    if(e.changed == 920) {
      preview_class = dialog->get(920).selection;
      populate_preview();
    }
    if(e.changed == 1013) {
      preview_index = dialog->get(1013).selection;
    }
    if(e.activated == 1009) {
      preview_yaw -= 512;
    }
    if(e.activated == 1010) {
      preview_yaw += 512;
    }
    if(e.activated == 1012) {
      preview_pitch -= 256;
    }
    if(e.activated == 1014) {
      preview_pitch += 256;
    }
    if(e.activated == 1016) {
      preview_play = true;
    }
    if(e.activated == 1015) {
      preview_play = false;
    }
    dialog->get(1015).enabled = preview_play;
    dialog->get(1016).enabled = !preview_play;
    if(e.activated == 1018) {
      preview_zoom = std::min(1.25, preview_zoom * 1.25);
    }
    if(e.activated == 1017) {
      preview_zoom = std::max(.1, preview_zoom / 1.25);
    }
  }
  if(e.activated == 1 || e.activated == 2) {
    if(e.activated == 1 || modeless(id)) {
      apply_dialog();
      close_dialog(false);
    } else {
      close_dialog(true);
    }
  }
}
void mission_editor::message(std::string const &title, std::string const &text) {
  gui::dialog_definition definition;
  definition.title = title;
  definition.bounds = {0, 0, 250, 85};
  definition.controls = {{0x50000000, {8, 8, 234, 48}, 65535, "#130", text}, {0x50010001, {100, 62, 50, 14}, 1, "#128", "OK"}};
  bindings.clear();
  dialog.emplace(std::move(definition));
}
void mission_editor::joystick_options(bool const save) {
  if(!settings || !dialog || dialog->id != 199) {
    return;
  }
  auto &d{*dialog};
  settings->device_index = joystick_devices.at(static_cast<size_t>(d.get(1065).selection));
  settings->joystick = d.get(3070).checked && settings->device_index >= 0;
  settings->axes[2] = d.get(3072).checked ? std::max(0, settings->axes[2] < 0 ? 2 : settings->axes[2]) : -1;
  settings->axes[3] = d.get(3071).checked ? std::max(0, settings->axes[3] < 0 ? 3 : settings->axes[3]) : -1;
  if(settings->device_index >= 0 && glfwJoystickPresent(settings->device_index)) {
    settings->device_name = glfwGetJoystickName(settings->device_index);
    settings->device_guid = glfwGetJoystickGUID(settings->device_index);
  }
  if(save) {
    save_settings(*settings);
  }
}
void mission_editor::draw_joystick(gui::painter &p) {
  if(!settings) {
    return;
  }
  auto s{*settings};
  s.joystick = true;
  auto const value{sample_joystick(s)};
  std::array<int16_t, 4> const axes{value ? value->axes : std::array<int16_t, 4>{}};
  for(auto const &[id, axis, negative, vertical] : std::initializer_list<std::tuple<int, int, bool, bool>>{{3080, 0, true, false}, {3081, 0, false, false}, {3082, 1, true, true}, {3083, 1, false, true}, {3084, 2, true, false}, {3085, 2, false, false}, {3087, 3, false, true}}) {
    auto r{dialog->rect(dialog->get(id))};
    p.fill(r, gui::white);
    p.edge(r, true);
    r.x += 2;
    r.y += 2;
    r.width -= 4;
    r.height -= 4;
    int const v{id == 3087 ? (axes[3] + 16384) / 2 : std::max(0, int{axes[static_cast<size_t>(axis)]} * (negative ? -1 : 1))};
    if(vertical) {
      int const length{r.height * v / 16384};
      if(negative || id == 3087) {
        r.y += r.height - length;
      }
      r.height = length;
    } else {
      int const length{r.width * v / 16384};
      if(negative) {
        r.x += r.width - length;
      }
      r.width = length;
    }
    p.fill(r, gui::navy);
  }
}
} // namespace flanker
