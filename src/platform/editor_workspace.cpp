#include <algorithm>
#include <cmath>
#include <format>
#include <utility>
#include "math/attitude.h"
#include "platform/user_files.h"
#include "editor/aircraft_rules.h"
#include "mission_editor.h"
#include "render/clip.h"
#include "render/geometry.h"
#include "render/models.h"
#include "resources/recording.h"

namespace flanker {
namespace {
// DOS toolbox: nine rows, with the file/flight actions above the planning tools.
struct tool_button {
  int command;
  int strip;
  int index;
  bool standard;
};
std::array<tool_button, 18> constexpr toolbox{{
  {57600, 150, 0, true}, {32720, 150, 7, true},
  {57601, 150, 1, true}, {32719, 150, 4, true},
  {57603, 150, 2, true}, {32724, 150, 5, true},
  {601, 161, 5, false}, {57643, 150, 6, true},
  {603, 161, 6, false}, {607, 161, 0, false},
  {602, 161, 7, false}, {608, 161, 1, false},
  {604, 161, 8, false}, {609, 161, 2, false},
  {605, 161, 9, false}, {610, 161, 3, false},
  {606, 161, 10, false}, {611, 161, 4, false},
}};
auto tool_rect(size_t const index)->gui::rectangle {
  return {1 + static_cast<int>(index % 2) * 27, 35 + static_cast<int>(index / 2) * 27, 26, 26};
}
int constexpr map_x{0}, map_y{16};
// SU27.EXE 0x41b6b7 / 0x43ca42: map frustum and Q14 projection scales.
vector3s constexpr map_frustum{16384, 11878, 31465};
int constexpr map_scale_x{11878}, map_scale_y{16384}, map_scale_z{6184};
void draw_route_segments(gui::painter &p, std::span<waypoint const> route, vector3i const &eye, uint8_t ink) {
  if(route.size() < 2) {
    return;
  }
  // The editor projects each polyline at a shared 14-bit scale. Its waypoint
  // icons use the full coordinates, so a line can end one pixel off its icon.
  std::vector<clip_point> vertices;
  vertices.reserve(route.size());
  uint8_t shift{0};
  for(auto const &w : route) {
    vector3i const v{
      narrow32(((int64_t{w.position[2]} - eye[2]) * map_scale_x) >> 14),
      narrow32(((int64_t{eye[0]} - w.position[0]) * map_scale_y) >> 14),
      narrow32((int64_t{eye[1]} * map_scale_z) >> 14)
    };
    shift = std::max(shift, scale_shift(v));
    vertices.push_back({v[0], v[1], v[2], 0});
  }
  for(auto &v : vertices) {
    v[0] >>= shift;
    v[1] >>= shift;
    v[2] >>= shift;
    v[3] = outcode(v[0], v[1], v[2]);
  }
  auto const points{clip_project(vertices, {321, 233}, false)};
  for(size_t j{1}; j < points.size(); ++j) {
    p.line(map_x + 320 + points[j - 1][0], map_y + 232 + points[j - 1][1],
           map_x + 320 + points[j][0], map_y + 232 + points[j][1], ink);
  }
}
auto map_coordinates(vector3i const position)->std::string {
  // 0x4190e7: the planner's local east/north origin and geographic conversion.
  int const north{(position[0] >> 5) + 0x4c5a03};
  int const east{(position[2] >> 5) + 0x28c99f};
  return std::format("X,Y: {:.1f},{:.1f} km  {}\xf8{:02}'{:02}\" N {}\xf8{:02}'{:02}\" E",
    position[2] / 32000.0, position[0] / 32000.0, north / 111180, (north % 111180) / 1853, (north % 1853) * 60 / 1853,
    east / 78600, (east % 78600) / 1310, (east % 1310) * 60 / 1310);
}
template<typename T, typename B> void put(B &bytes, size_t const at, T const value) {
  auto const bits{static_cast<std::make_unsigned_t<T>>(value)};
  for(size_t j{0}; j < sizeof(T); ++j) {
    bytes.at(at + j) = static_cast<uint8_t>(bits >> (j * 8));
  }
}
auto native_key(int const key)->int {
  if(key >= 0x70 && key <= 0x7b) {
    return GLFW_KEY_F1 + key - 0x70;
  }
  switch(key) {
  case 8:
    return GLFW_KEY_BACKSPACE;
  case 13:
    return GLFW_KEY_ENTER;
  case 45:
    return GLFW_KEY_INSERT;
  case 46:
    return GLFW_KEY_DELETE;
  case 107:
    return GLFW_KEY_KP_ADD;
  case 109:
    return GLFW_KEY_KP_SUBTRACT;
  default:
    return key;
  }
}
} // anonymous namespace
auto mission_editor::enabled(int const id) const->bool {
  switch(id) {
  case 0:
    return false;
  case 57643:
    return !history.empty();
  case 32711:
    return dirty;
  case 32713:
    return scenario.header[11] == 0;
  case 32712:
    return scenario.header[11] != 0;
  case 32715:
    return selection_kind != 0;
  case 613:
    return selection_kind == 1 ? route_editable() : selection_kind == 2 && allowed(0x200);
  case 601:
    return allowed(0x20);
  case 602:
  case 603:
  case 604:
  case 605:
    return allowed(0x40);
  case 606:
    return allowed(0x200);
  case 32722:
    return !scenario.recording.empty();
  case 32724:
    return debrief_available;
  case 32720:
  case 32721:
    return !scenario.recording.empty() || !scenario.aircraft.empty() ||
      std::ranges::any_of(scenario.records, [](auto const &r){return r.kind == 2;});
  case 32855:
    return std::ranges::any_of(scenario.aircraft, [](auto const &a){
      return a.skills[0] == 4;
    });
    // OS printing and the separately installed video/manual applications have no portable implementation yet.
  case 57607:
  case 32843:
  case 32723:
  case 32845:
  case 32853:
  case 32852:
  case 32851:
  case 32850:
  case 57616:
    return false;
  default:
    return true;
  }
}
void mission_editor::select_player() {
  selection_kind = 0;
  aircraft = waypoint_index = 0;
  for(size_t j{0}; j < scenario.aircraft.size(); ++j) {
    if(scenario.aircraft[j].skills[0] == 4) {
      aircraft = j;
      break;
    }
  }
}
void mission_editor::open(std::filesystem::path const &file) {
  open(file, decode_mission(read_file(file)));
}
void mission_editor::open(std::filesystem::path const &file, mission source) {
  set_mission(std::move(source));
  path = file;
  panels.clear();
  dialog.reset();
  dirty = false;
  history.clear();
  aircraft = object = waypoint_index = 0;
  select_player();
  form();
}
void mission_editor::save_as(std::filesystem::path const &target) {
  auto const normal{std::filesystem::weakly_canonical(target)};
  if(!directory.empty()) {
    auto const assets{std::filesystem::weakly_canonical(directory)};
    auto const relative{normal.lexically_relative(assets)};
    if(!relative.empty() && *relative.begin() != "..") {
      throw format_error{"Bundled missions are read-only. Select My missions."};
    }
  }
  validate();
  save_file(normal, encode_mission(scenario));
  path = normal;
  original = scenario;
  dirty = false;
  notice = "Saved " + path.filename().string();
}
void mission_editor::save() {
  bool const bundled{path.empty() || (!directory.empty() && !std::filesystem::weakly_canonical(path).lexically_relative(std::filesystem::weakly_canonical(directory)).empty() && *std::filesystem::weakly_canonical(path).lexically_relative(std::filesystem::weakly_canonical(directory)).begin() != "..")};
  if(bundled) {
    saving = true;
    overwrite_pending = false;
    show_dialog(117);
  } else {
    save_as(path);
  }
}
void mission_editor::refresh_files(bool const reset) {
  auto &d{*dialog};
  files.clear();
  if(file_directory.has_parent_path()) {
    files.push_back({file_directory.parent_path(), {}, {}});
  }
  int const filter{d.get(3173).selection};
  if(std::filesystem::is_directory(file_directory)) {
    for(auto const &entry : std::filesystem::directory_iterator{file_directory}) {
      if(entry.is_directory()) {
        files.push_back({entry.path(), {}, {}});
      } else if(entry.is_regular_file() && (lower_ascii(entry.path().extension().string()) == ".mis" || lower_ascii(entry.path().extension().string()) == ".trk")) {
        try {
          auto m{decode_mission(read_file(entry.path()))};
          bool const match{filter == 0 || (filter == 1 && !m.recording.empty()) || (filter >= 2 && filter <= 5 && m.header[11] == filter - 1)};
          if(match || saving) {
            files.push_back({entry.path(), std::move(m), {}});
          }
        } catch(format_error const&) {
          if(filter == 0 || filter == 6) {
            try {
              files.push_back({entry.path(), {}, decode_debrief(read_file(entry.path()))});
            } catch(format_error const&) {}
          }
        }
      }
    }
  }
  size_t const first{file_directory.has_parent_path() ? 1U : 0U};
  std::sort(files.begin() + static_cast<ptrdiff_t>(first), files.end(), [](auto const &a, auto const &b){
    return bool(a.value || a.debrief) != bool(b.value || b.debrief) ? !(a.value || a.debrief) : lower_ascii(a.path.filename().string()) < lower_ascii(b.path.filename().string());
  });
  auto &list{d.get(3171)};
  list.items.clear();
  for(size_t i{0}; i < files.size(); ++i) {
    auto const &entry{files[i]};
    list.items.push_back(entry.value || entry.debrief ? entry.path.filename().string() : "[" + (i == 0 && first ? ".." : entry.path.filename().string()) + "]");
  }
  if(reset) {
    list.selection = 0;
    list.scroll = 0;
  }
  if(!saving) {
    d.get(3170).value = "*.mis;*.trk";
  }
  d.get(3170).modified = saving;
  overwrite_pending = false;
  d.get(3175).value.clear();
  d.get(3176).value.clear();
}
void mission_editor::file_preview() {
  auto &d{*dialog};
  int const index{d.get(3171).selection};
  if(index < 0 || index >= static_cast<int>(files.size())) {
    return;
  }
  auto const &entry{files[static_cast<size_t>(index)]};
  d.get(3170).value = entry.value || entry.debrief ? entry.path.filename().string() : entry.path.string();
  d.get(3170).modified = false;
  d.get(3175).value = entry.value ? entry.value->title : entry.debrief ? entry.debrief->title : "";
  d.get(3176).value = entry.value ? entry.value->briefing : "";
  d.get(3176).scroll = 0;
  overwrite_pending = false;
}
void mission_editor::command(int const id) {
  if(!id || !enabled(id)) {
    return;
  }
  if(id == 57665 && dialog && !modeless(dialog->id)) {
    // A desktop close applies to the application, including its startup Open
    // dialog. Cancel the child dialog, then retain the mission's save prompt.
    if(dialog->id == 120) {
      return;
    }
    close_dialog(true);
    deferred_command = 0;
  }
  if(placing_aircraft && id != 32715 && id != 615) {
    finish_placement();
  }
  if(dialog && modeless(dialog->id)) {
    park_dialog();
  }
  if((id == 57600 || id == 57601 || id == 57665) && dialog) {
    return;
  }
  if((id == 57600 || id == 57601 || id == 57665) && dirty) {
    deferred_command = id;
    show_dialog(120);
    return;
  }
  switch(id) {
  case 57600:
    panels.clear();
    new_mission();
    path.clear();
    history.clear();
    dirty = false;
    aircraft = object = waypoint_index = 0;
    selection_kind = tool = 0;
    form();
    break;
  case 57601:
    saving = false;
    show_dialog(117);
    break;
  case 57603:
    save();
    break;
  case 57604:
    saving = true;
    overwrite_pending = false;
    show_dialog(117);
    break;
  case 57665:
    next = action::quit;
    break;
  case 57643:
    if(!history.empty()) {
      panels.clear();
      scenario = history.back();
      history.pop_back();
      dirty = true;
      aircraft = waypoint_index = object = 0;
      selection_kind = 0;
      form();
    }
    break;
  case 32711:
    panels.clear();
    checkpoint();
    scenario = original;
    dirty = false;
    selection_kind = 0;
    form();
    break;
  case 32713:
    show_dialog(119);
    break;
  case 32712:
    show_dialog(122);
    break;
  case 32719:
    show_dialog(102);
    break;
  case 32726:
    show_dialog(112);
    break;
  case 32736:
    show_dialog(125);
    break;
  case 32737:
    show_dialog(107);
    break;
  case 32718:
    show_dialog(104);
    break;
  case 32704:
    show_dialog(199);
    break;
  case 32841:
    settings_before = settings ? std::optional{*settings} : std::nullopt;
    preferences(129);
    break;
  case 32715:
    if(selection_kind == 1) {
      show_dialog(101);
    } else if(selection_kind == 2 && object < objects().size()) {
      show_dialog(scenario.records[objects()[object]].kind == 12 ? 130 : 108);
    }
    break;
  case 613:
    panels.clear();
    checkpoint();
    if(selection_kind == 1) {
      erase_aircraft();
    } else if(selection_kind == 2) {
      auto const list{objects()};
      if(object < list.size()) {
        scenario.records.erase(scenario.records.begin() + static_cast<ptrdiff_t>(list[object]));
      }
    }
    selection_kind = 0;
    form();
    break;
  case 32720:
  case 32721:
    if(id == 32720 && !scenario.recording.empty()) {
      command(32722);
      break;
    }
    validate();
    next = id == 32721 ? action::record : action::fly;
    break;
  case 32722:
    decode_recording(scenario.recording);
    next = action::replay;
    break;
  case 32855:
    next = action::network;
    break;
  case 32724:
    opened_debrief.reset();
    next = action::debrief;
    break;
  case 59392:
    planning_toolbar = !planning_toolbar;
    break;
  case 32717:
    standard_toolbar = !standard_toolbar;
    break;
  case 59393:
    status_bar = !status_bar;
    break;
  case 607:
    tool = tool == 607 ? 0 : 607;
    break;
  case 608:
    previous_eye = eye;
    eye[1] = std::max(3200, eye[1] / 2);
    cached = false;
    break;
  case 609:
    previous_eye = eye;
    eye[1] = std::min(16000000, eye[1] * 2);
    cached = false;
    break;
  case 610:
    std::swap(eye, previous_eye);
    cached = false;
    break;
  case 611:
    previous_eye = eye;
    eye = {0, 16000000, 0};
    cached = false;
    break;
  case 601:
    placement_before = scenario;
    placement_dirty = dirty;
    add_aircraft();
    placing_aircraft = true;
    aircraft_placed = false;
    tool = id;
    selection_kind = 1;
    show_dialog(101);
    show_dialog(113);
    show_dialog(114);
    park_dialog();
    show_dialog(101);
    break;
  case 602:
  case 603:
  case 604:
  case 605:
  case 606:
    tool = id;
    break;
  case 32716:
    grid = !grid;
    break;
  case 615:
    show_dialog(103);
    break;
  case 57664:
    show_dialog(100);
    break;

  default:
    break;
  }
}
void mission_editor::finish_placement() {
  if(!placing_aircraft) {
    return;
  }
  if(dialog && modeless(dialog->id)) {
    park_dialog();
  }
  placing_aircraft = false;
  tool = 0;
  if(!aircraft_placed && placement_before) {
    scenario = *placement_before;
    dirty = placement_dirty;
    panels.clear();
    selection_kind = 0;
  } else if(placement_before) {
    history.push_back(*placement_before);
  }
  placement_before.reset();
  form();
}
auto mission_editor::project(vector3i const p) const->point2s {
  int64_t const height{std::max(1, eye[1])};
  return {narrow16(std::clamp<int64_t>(320 + int64_t{p[2] - eye[2]} * map_scale_x * 321 / (height * map_scale_z), -32000, 32000)), narrow16(std::clamp<int64_t>(232 - int64_t{p[0] - eye[0]} * map_scale_y * 233 / (height * map_scale_z), -32000, 32000))};
}
auto mission_editor::unproject(int const x, int const y) const->vector3i {
  return {narrow32(int64_t{eye[0]} - (int64_t{y} - 232) * eye[1] * map_scale_z / (233 * map_scale_y)), 0, narrow32(int64_t{eye[2]} + (int64_t{x} - 320) * eye[1] * map_scale_z / (321 * map_scale_x))};
}
auto mission_editor::update(window const &source)->action {
  return update(gui::input::read(source));
}
auto mission_editor::update(gui::input const &e)->action {
  if(next != action::none) {
    return std::exchange(next, action::none);
  }
  try {
    bool const over_map{gui::rectangle{map_x, map_y, map.width, map.height}.contains(e.x, e.y)
      && !((standard_toolbar || planning_toolbar) && gui::rectangle{0, 16, 55, 262}.contains(e.x, e.y))
      && !(dialog && dialog->area.contains(e.x, e.y))
      && std::ranges::none_of(panels, [&](auto const &p){return p.area.contains(e.x, e.y);})};
    map_cursor = over_map ? std::optional{std::array{e.x - map_x, e.y - map_y}} : std::nullopt;
    // Finish map drags before routing input to the modeless waypoint window.
    if(drag_object) {
      if(e.down) {
        if(drag_from && (*drag_from != std::array{e.x, e.y})) {
          if(dialog && modeless(dialog->id)) {
            park_dialog();
          }
          checkpoint();
          drag_from.reset();
        }
        if(!drag_from) {
          auto const position{unproject(e.x - map_x, e.y - map_y)};
          if(selection_kind == 1 && route_editable()) {
            auto &w{scenario.aircraft.at(aircraft).route.at(waypoint_index)};
            w.position[0] = position[0];
            w.position[2] = position[2];
          }
          if(selection_kind == 2 && allowed(0x200)) {
            auto &r{scenario.records.at(objects().at(object))};
            size_t const at{r.kind == 12 ? 1U : 4U};
            put(r.payload, at, position[0]);
            put(r.payload, at + 8, position[2]);
          }
          refresh_panels();
        }
        return action::none;
      }
      drag_object = false;
      drag_from.reset();
      if(selection_kind == 1) {
        show_dialog(113);
      }
    }
    if(placing_aircraft && (e.right || e.pressed(GLFW_KEY_ESCAPE))) {
      if(dialog && modeless(dialog->id)) {
        park_dialog();
      }
      finish_placement();
      return action::none;
    }
    if(dialog && modeless(dialog->id) && ((e.clicked && !dialog->area.contains(e.x, e.y)) || (e.ctrl && !e.keys.empty() && !e.pressed(GLFW_KEY_A)) || e.alt)) {
      park_dialog();
    }
    if(!dialog && e.clicked) {
      for(auto it{panels.rbegin()}; it != panels.rend(); ++it) {
        if(it->area.contains(e.x, e.y)) {
          auto const id{it->id};
          auto const area{it->area};
          show_dialog(id);
          dialog->move(area.x, area.y);
          break;
        }
      }
    }
    if(dialog) {
      if(dialog->id == 103) {
        if(preview_play && preview_time) {
          preview_yaw = std::fmod(preview_yaw + std::clamp(e.time - preview_time, 0.0, .1) * 400, 16384);
        }
        preview_time = e.time;
      }
      auto const result{dialog->update(e)};
      if(dialog->id >= 10000 && dialog->id < 20000) {
        if(result.activated == 10129 || result.activated == 10132 || result.activated == 10115 || result.activated == 10134 || result.activated == 10135) {
          preferences(result.activated - 10000);
        } else if(result.activated == 1 || result.activated == 2) {
          if(result.activated == 1 && settings) {
            save_settings(*settings);
          }
          close_dialog(result.activated == 2);
        } else if(result.changed && settings) {
          int const id{result.changed};
          if(preferences_tab == 115) {
            std::array<int, 4> constexpr ids{1004, 1001, 1002, 1003};
            for(size_t j{0}; j < ids.size(); ++j) {
              if(id == ids[j]) {
                settings->units[j] = dialog->get(id).selection;
              }
            }
          }
          if(preferences_tab == 134 && id == 1500) {
            settings->side_colours.at(static_cast<size_t>(dialog->get(1000).selection)) = static_cast<uint8_t>(220 + dialog->get(id).selection);
          }
          if(preferences_tab == 134 && id == 1000) {
            dialog->get(1500).selection = settings->side_colours.at(static_cast<size_t>(dialog->get(id).selection)) - 220;
          }
          if(id == 1510) {
            auto const &c{dialog->get(id)};
            auto const &text{c.items.at(static_cast<size_t>(c.selection))};
            settings->detail_distance = parse_detail_distance(std::string_view{text}.substr(0, text.find('x')));
          }
          if(id == 1101) {
            settings->mirrors = dialog->get(id).checked;
          }
          if(id == 3097) {
            settings->smooth = dialog->get(id).checked;
          }
          if(id >= 1070 && id <= 1073) {
            settings->detail = id == 1070 ? 0 : id == 1073 ? 1 : id == 1071 ? 2 : 3;
            preferences(129);
          }
          if(id >= 1200 && id <= 1202) {
            settings->sound = id == 1200 ? 0 : id == 1202 ? 1 : 2;
            preferences(132);
          }
        }
      } else {
        handle_dialog(result);
      }
      return std::exchange(next, action::none);
    }
    bool const menu_active{menus.active()};
    int const selected_menu{menus.update(e)};
    if(selected_menu) {
      command(selected_menu);
      return std::exchange(next, action::none);
    }
    if(menu_active || menus.active()) {
      return std::exchange(next, action::none);
    }
    for(auto const &a : data.editor_ui.shortcuts) {
      if(e.ctrl == bool(a.flags & 8) && e.shift == bool(a.flags & 4) && e.alt == bool(a.flags & 16) && e.pressed(native_key(a.key))) {
        command(a.command);
        return std::exchange(next, action::none);
      }
    }
    if(e.pressed(GLFW_KEY_ESCAPE)) {
      tool = 0;
    }
    if(e.clicked && (standard_toolbar || planning_toolbar) && gui::rectangle{40, 19, 12, 11}.contains(e.x, e.y)) {
      standard_toolbar = planning_toolbar = false;
      return action::none;
    }
    if(e.clicked) {
      for(size_t i{0}; i < toolbox.size(); ++i) {
        auto const &button{toolbox[i]};
        if((button.standard ? standard_toolbar : planning_toolbar) && tool_rect(i).contains(e.x, e.y)) {
          command(button.command);
          return std::exchange(next, action::none);
        }
      }
    }
    if((standard_toolbar || planning_toolbar) && gui::rectangle{0, 16, 55, 262}.contains(e.x, e.y)) {
      return action::none;
    }
    if(!gui::rectangle{map_x, map_y, map.width, map.height}.contains(e.x, e.y)) {
      pan_from.reset();
      return std::exchange(next, action::none);
    }
    int const x{e.x - map_x};
    int const y{e.y - map_y};
    if(e.wheel) {
      previous_eye = eye;
      eye[1] = static_cast<int32_t>(std::clamp(eye[1] * std::pow(1.3, -e.wheel), 3200.0, 16000000.0));
      cached = false;
    }
    if(e.right || (tool == 607 && e.down)) {
      if(pan_from) {
        auto const a{unproject((*pan_from)[0], (*pan_from)[1])};
        auto const b{unproject(x, y)};
        eye[0] += a[0] - b[0];
        eye[2] += a[2] - b[2];
        cached = false;
      }
      pan_from = {{x, y}};
      return std::exchange(next, action::none);
    }
    pan_from.reset();
    auto const position{unproject(x, y)};
    if(!e.clicked) {
      return std::exchange(next, action::none);
    }
    if(placing_aircraft) {
      auto &a{scenario.aircraft.at(aircraft)};
      if(!aircraft_placed) {
        a.route.front().position[0] = position[0];
        a.route.front().position[2] = position[2];
        aircraft_placed = true;
        dirty = true;
      } else if(a.route.size() < 32) {
        auto w{a.route.back()};
        w.position[0] = position[0];
        w.position[2] = position[2];
        w.command = 0;
        a.route.push_back(w);
        waypoint_index = a.route.size() - 1;
      }
      refresh_panels();
      return action::none;
    }
    if(tool >= 602 && tool <= 606) {
      checkpoint();
      auto const old_eye{eye};
      eye[0] = position[0];
      eye[2] = position[2];
      {
        object_group = tool == 602 ? 1 : tool == 603 ? 2 : tool == 604 ? 4 : 16;
        add_object(tool == 606 ? 12 : 2);
        selection_kind = 2;
        if(tool != 606) {
          auto &r{scenario.records.at(objects().at(object))};
          for(size_t j{1}; j < catalogue.objects.size(); ++j) {
            auto const &unit{catalogue.objects[j]};
            if(unit.flags & object_group) {
              r.payload[3] = object_group == 16 ? 255 : static_cast<uint8_t>(unit.type);
              put(r.payload, 19, static_cast<uint16_t>(j));
              break;
            }
          }
        }
      }
      eye = old_eye;
      tool = 0;
      form();
      command(32715);
      return std::exchange(next, action::none);
    }
    if(selection_kind == 1 && e.shift && route_editable()) {
      auto &a{scenario.aircraft.at(aircraft)};
      if(a.route.size() < 32) {
        checkpoint();
        auto point{a.route.at(std::min(waypoint_index, a.route.size() - 1))};
        point.position[0] = position[0];
        point.position[2] = position[2];
        point.command = 0;
        a.route.push_back(point);
        waypoint_index = a.route.size() - 1;
      }
      return std::exchange(next, action::none);
    }
    if(e.ctrl && selection_kind) {
      if(selection_kind == 1 && route_editable()) {
        checkpoint();
        auto &point{scenario.aircraft.at(aircraft).route.at(waypoint_index)};
        point.position[0] = position[0];
        point.position[2] = position[2];
      }
      if(selection_kind == 2 && allowed(0x200)) {
        checkpoint();
        auto &r{scenario.records.at(objects().at(object))};
        size_t const at{r.kind == 12 ? 1U : 4U};
        put(r.payload, at, position[0]);
        put(r.payload, at + 8, position[2]);
      }
      form();
      return std::exchange(next, action::none);
    }
    int nearest{15};
    bool hit{false};
    for(size_t i{0}; i < scenario.aircraft.size(); ++i) {
      auto const &a{scenario.aircraft[i]};
      if((a.flags & 32) || unit_hidden(a.side, 0, a.flags)) {
        continue;
      }
      for(size_t j{0}; j < a.route.size(); ++j) {
        auto const p{project(a.route[j].position)};
        int const distance{std::abs(p[0] - x) + std::abs(p[1] - y)};
        if(distance < nearest) {
          nearest = distance;
          aircraft = i;
          waypoint_index = j;
          selection_kind = 1;
          hit = true;
        }
      }
    }
    auto const list{objects()};
    for(size_t j{0}; j < list.size(); ++j) {
      auto const &r{scenario.records[list[j]]};
      if(r.kind != 2 && r.kind != 12) {
        continue;
      }
      if(hidden_object(r)) {
        continue;
      }
      size_t const at{r.kind == 12 ? 1U : 4U};
      binary_view const b{r.payload};
      auto const p{project({b.read<int32_t>(at), 0, b.read<int32_t>(at + 8)})};
      int const distance{std::abs(p[0] - x) + std::abs(p[1] - y)};
      if(distance < nearest) {
        nearest = distance;
        object = j;
        selection_kind = 2;
        hit = true;
      }
    }
    if(!hit) {
      selection_kind = 0;
      form();
      refresh_panels();
    } else {
      form();
      refresh_panels();
      if(selection_kind == 1) {
        show_dialog(113);
      } else if(e.time - last_click < .4) {
        command(32715);
      }
      if(e.down && ((selection_kind == 1 && route_editable()) || (selection_kind == 2 && allowed(0x200)))) {
        drag_object = true;
        drag_from = {{e.x, e.y}};
      }
      last_click = e.time;
    }
    form();
  } catch(std::exception const &error) {
    if(dialog) {
      dialog->notice = error.what();
    } else {
      message("Flanker", error.what());
    }
  }
  return std::exchange(next, action::none);
}
auto mission_editor::unit_hidden(uint8_t const side, size_t const group, uint16_t const flags) const->bool {
  return side_hidden.at(std::min<size_t>(4, side))[group].value_or((flags & 1) != 0);
}
auto mission_editor::unit_filter(mission_record const &r) const->size_t {
  if(r.payload[3] != 255) {
    for(auto const &unit : catalogue.objects) {
      if((unit.flags & 7) && unit.type == r.payload[3]) {
        return unit.flags & 1 ? 1U : unit.flags & 2 ? 2U : 3U;
      }
    }
  }
  return 4;
}
auto mission_editor::hidden_object(mission_record const &r) const->bool {
  if(r.kind == 12) {
    return !show_target_markers;
  }
  if(r.kind != 2 || (binary_view{r.payload}.read<uint16_t>(0) & (32 | 128))) {
    return true;
  }
  return unit_hidden(r.payload[2], unit_filter(r), r.payload[0]);
}
void mission_editor::draw_map(framebuffer &target) {
  if(!cached) {
    map.clear(8);
    view_context view;
    view.flags = 0xb21b;
    set_projection(view, {640, 464}, map_frustum);
    auto const camera{camera_transform(view, eye, basis3s{{{0, 0, 16384}, {-16384, 0, 0}, {0, -16384, 0}}}, {0, 12000, -10000})};
    terrain.draw(view, camera, map);
    cached = true;
  }
  for(int y{0}; y < map.height; ++y) {
    target.copy_span(static_cast<size_t>((y + map_y) * 640 + map_x), map, static_cast<size_t>(y * map.width), static_cast<size_t>(map.width));
  }
  gui::painter p{target};
  if(grid) {
    int constexpr step{3200000};
    auto const nw{unproject(0, 0)};
    auto const se{unproject(map.width, map.height)};
    for(int64_t z{int64_t{nw[2]} / step * step}; z <= se[2]; z += step) {
      auto q{project({eye[0], 0, narrow32(z)})};
      if(q[0] >= 0 && q[0] < map.width) {
        p.line(q[0] + map_x, map_y, q[0] + map_x, map_y + map.height - 1, gui::shadow);
      }
    }
    for(int64_t n{int64_t{se[0]} / step * step}; n <= nw[0]; n += step) {
      auto q{project({narrow32(n), 0, eye[2]})};
      if(q[1] >= 0 && q[1] < map.height) {
        p.line(map_x, q[1] + map_y, map_x + map.width - 1, q[1] + map_y, gui::shadow);
      }
    }
  }
  // The monochrome resource masks replace black source pixels with the
  // route colour (native ROP 0xb8074a); white pixels leave the map intact.
  auto symbol{[&](point2s const point, int const resource, uint8_t const colour){
    auto const &art{data.editor_ui.bitmaps.at(std::to_string(resource))};
    for(int row{0}; row < art.height; ++row) {
      for(int col{0}; col < art.width; ++col) {
        int const x{point[0] - 10 + col};
        int const y{point[1] - 10 + row};
        if(x < 0 || x >= map.width || y < 0 || y >= map.height) {
          continue;
        }
        if(art.pixels[static_cast<size_t>(row * art.width + col) * 3] == 0) {
          p.fill({x + map_x, y + map_y, 1, 1}, colour);
        }
      }
    }
  }};
  auto boxed_symbol{[&](point2s point, int resource, uint8_t ink){
    symbol(point, 197, ink);
    symbol(point, 194, gui::black);
    symbol(point, resource, gui::black);
  }};
  if(show_airfields) {
    for(auto const &airfield : airports) {
      boxed_symbol(project(airfield), catalogue.map_bitmaps[2], settings ? settings->side_colours[7] : 233);
    }
  }
  auto draw_flight{[&](size_t i){
    auto const &a{scenario.aircraft[i]};
    if(placing_aircraft && !aircraft_placed && i == aircraft) {
      return;
    }
    if((a.flags & 32) || unit_hidden(a.side, 0, a.flags)) {
      return;
    }
    bool const selected{selection_kind == 1 && i == aircraft};
    uint8_t const colour{static_cast<uint8_t>(settings ? settings->side_colours.at(a.skills[0] == 4 ? 5U : std::min<size_t>(4, a.side)) : 232)};
    uint8_t const route_colour{selected && settings ? settings->side_colours[6] : colour};
    size_t const initial{a.initial_waypoint > 0 && a.initial_waypoint < a.route.size() ? a.initial_waypoint : 1U};
    if(a.route.size() > 1) {
      draw_route_segments(p, std::span{a.route}.subspan(1), eye, route_colour);
      draw_route_segments(p, std::array{a.route.front(), a.route[initial]}, eye, route_colour);
    }
    auto waypoint{[&](size_t const j){
      auto const point{project(a.route[j].position)};
      auto const action{a.route[j].command};
      uint8_t const ink{selected && j == waypoint_index ? route_colour : colour};
      if(action == 1 || action == 2) {
        boxed_symbol(point, action == 1 ? 199 : 204, ink);
      } else if(selected) {
        symbol(point, action >= 3 && action <= 6 ? 196 : 198, ink);
        symbol(point, action >= 3 && action <= 6 ? 175 : 176, gui::black);
        symbol(point, j < 16 ? 177 + static_cast<int>(j) : 523 + static_cast<int>(j) - 16, gui::black);
      } else {
        symbol(point, action >= 3 && action <= 6 ? 174 : 173, ink);
      }
    }};
    // The planner draws the current waypoint last, even on an unselected
    // route. On opening a mission this puts takeoff above a coincident landing.
    size_t const foreground{i == aircraft ? waypoint_index : 0};
    for(size_t j{0}; j < a.route.size(); ++j) {
      if(j != foreground) {
        waypoint(j);
      }
    }
    if(foreground < a.route.size()) {
      waypoint(foreground);
    }
  }};
  auto draw_object{[&](mission_record const &r, size_t j){
    if(hidden_object(r)) {
      return;
    }
    binary_view const b{r.payload};
    bool const selected{selection_kind == 2 && j == object};
    if(r.kind == 12) {
      auto point{project({b.read<int32_t>(1), 0, b.read<int32_t>(9)})};
      // The DOS flag marks the target at the foot of its pole.
      point[0] += 1;
      point[1] -= 8;
      size_t const colour{selected ? 6U : r.payload[0] ? 9U : 8U};
      symbol(point, 195, settings ? settings->side_colours[colour] : 224);
      return;
    }
    auto const centre{project({b.read<int32_t>(4), 0, b.read<int32_t>(12)})};
    size_t const side{std::min<size_t>(4, r.payload[2])};
    uint8_t const ink{settings ? settings->side_colours[selected ? 6U : side] : uint8_t{221}};
    if(r.payload[3] == 255) {
      // Scenery placed by the editor shares one pictogram (symbol 56).
      boxed_symbol(centre, catalogue.map_bitmaps[56], ink);
      return;
    }
    auto const unit{std::ranges::find_if(catalogue.objects, [&](auto const &u){
      return (u.flags & 7) && u.type == r.payload[3];
    })};
    if(unit != catalogue.objects.end()) {
      for(int ring{0}; ring < 2; ++ring) {
        uint32_t const range{ring ? unit->threat : unit->detection};
        if(!range || !show_range_rings[static_cast<size_t>(ring)]) {
          continue;
        }
        double const radius{static_cast<double>(range) * 32 * 321 / std::max(1, eye[1])};
        if(radius > 10000) {
          continue;
        }
        for(int n{0}; n < 180; ++n) {
          double const a{n * 3.141592653589793 / 90};
          int const px{static_cast<int>(centre[0] + radius * std::cos(a))};
          int const py{static_cast<int>(centre[1] + radius * std::sin(a))};
          if(px >= 0 && px < map.width && py >= 0 && py < map.height) {
            p.fill({px + map_x, py + map_y, 1, 1}, ring ? 12 : 14);
          }
        }
      }
      boxed_symbol(centre, catalogue.map_bitmaps.at(unit->symbol), ink);
    }
  }};
  // The DOS planner paints overlapping flights and units in mission-file order.
  size_t flight{0}, object_number{0};
  for(auto const &r : scenario.records) {
    if(r.kind == 1 && flight < scenario.aircraft.size()) {
      draw_flight(flight++);
    } else if(r.kind == 2 || r.kind == 8 || r.kind == 12) {
      draw_object(r, object_number++);
    }
  }
  while(flight < scenario.aircraft.size()) {
    draw_flight(flight++);
  }
}
void mission_editor::draw(framebuffer &target) {
  target.clear(gui::face);
  draw_map(target);
  gui::painter p{target};
  if(standard_toolbar || planning_toolbar) {
    p.frame({0, 16, 55, 262}, "");
    for(size_t i{0}; i < toolbox.size(); ++i) {
      auto const &button{toolbox[i]};
      if(!(button.standard ? standard_toolbar : planning_toolbar)) {
        continue;
      }
      auto const r{tool_rect(i)};
      bool const can{enabled(button.command)};
      int const width{button.strip == 150 ? 16 : 20};
      auto const &a{data.editor_ui.bitmaps.at(std::to_string(button.strip))};
      p.button(r, "", can, tool == button.command);
      p.stencil(a, r.x + (r.width - width) / 2, r.y + (r.height - a.height) / 2, button.index * width, width, can);
    }
  }
  menus.draw(p);
  if(map_cursor && !menus.active() && (!dialog || modeless(dialog->id))) {
    p.fill({0, 0, 640, 16}, gui::face);
    p.edge({0, 0, 640, 16});
    p.raw_text(6, 4, map_coordinates(unproject((*map_cursor)[0], (*map_cursor)[1])), gui::black, 518);
  }
  auto const title{"[" + filename() + (dirty ? " *" : "") + "]"};
  p.text(std::max(420, 604 - gui::painter::width(title)), 4, title, gui::black, 216);
  if(status_bar && !notice.empty()) {
    p.fill({0, 466, 640, 14}, gui::face);
    p.edge({0, 466, 640, 14}, true);
    p.text(3, 469, notice, gui::black, 632);
  }
  for(auto const &panel : panels) {
    panel.draw(p);
  }
  if(dialog && dialog->id == 103 && !preview_models.empty()) {
    preview_index = std::clamp(preview_index, 0, static_cast<int>(preview_models.size()) - 1);
    auto const model{preview_models.at(static_cast<size_t>(preview_index))};
    dialog->get(1011).value = data.editor_information.contains(model) ? data.editor_information.at(model) : "No information available";
  }
  if(dialog) {
    dialog->draw(p);
    if(dialog->id == 103) {
      draw_preview(target);
    }
    if(dialog->id == 199) {
      draw_joystick(p);
    }
  }
}
void mission_editor::preferences(int const tab) {
  preferences_tab = tab;
  auto definition{data.editor_ui.dialogs.at(tab)};
  definition.title = "Preferences";
  definition.bounds = {0, 0, 240, 135};
  for(auto &c : definition.controls) {
    c.bounds.y += 25;
  }
  std::array<std::pair<int, std::string>, 5> const tabs{{{129, "Graphics"}, {132, "Sound"}, {115, "Units"}, {134, "Colours"}, {135, "Other"}}};
  for(size_t j{0}; j < tabs.size(); ++j) {
    definition.controls.push_back({0x50010000, {4 + static_cast<int>(j) * 47, 3, 46, 16}, 10000 + tabs[j].first, "#128", tabs[j].second});
  }
  definition.controls.push_back({0x50010001, {125, 115, 50, 14}, 1, "#128", "OK"});
  definition.controls.push_back({0x50010000, {182, 115, 50, 14}, 2, "#128", "Cancel"});
  if(tab == 129) {
    definition.controls.push_back({0x50000000, {105, 64, 110, 10}, 65535, "#130", "Detail distance:"});
    definition.controls.push_back({0x50210003, {105, 77, 110, 120}, 1510, "#133", ""});
  }
  dialog.emplace(std::move(definition));
  dialog->id = 10000 + tab;
  bindings.clear();
  menus.close();
  if(!settings) {
    return;
  }
  if(tab == 129) {
    std::array<int, 4> const ids{1070, 1073, 1071, 1072};
    for(size_t j{0}; j < ids.size(); ++j) {
      dialog->get(ids[j]).checked = settings->detail == static_cast<int>(j);
    }
    dialog->get(1101).checked = settings->mirrors;
  }
  if(tab == 129) {
    auto &distance{dialog->get(1510)};
    std::vector<double> choices{0.25, 0.5, 1, 2, 3, 4, 6, 8, 10, 12, 16};
    if(std::ranges::find(choices, settings->detail_distance) == choices.end()) {
      choices.push_back(settings->detail_distance);
      std::ranges::sort(choices);
    }
    for(auto value : choices) {
      if(value == settings->detail_distance) {
        distance.selection = static_cast<int>(distance.items.size());
      }
      distance.items.push_back(std::format("{}x{}", value, value == 1 ? " (original)" : value == default_detail_distance ? " (default)" : ""));
    }
  }
  if(tab == 132) {
    dialog->get(1200).checked = settings->sound == 0;
    dialog->get(1202).checked = settings->sound == 1;
    dialog->get(1201).checked = settings->sound == 2;
  }
  if(tab == 135) {
    dialog->get(3097).checked = settings->smooth;
    dialog->get(3098).enabled = false;
    dialog->get(1014).enabled = false;
  }
  if(tab == 115) {
    std::array<int, 4> constexpr ids{1004, 1001, 1002, 1003};
    for(size_t j{0}; j < ids.size(); ++j) {
      auto &c{dialog->get(ids[j])};
      c.items = data.editor_ui.lists.at("115").at(ids[j]);
      c.selection = settings->units[j];
    }
  }
  if(tab == 134) {
    dialog->get(1000).items = {"Unknown", "Russia", "Ukraine", "USA", "Turkey", "My Flanker", "Selected", "Airfields", "Target to attack", "Target to defend"};
    gui::control colour{{0x50010003, {112, 32, 102, 90}, 1500, "#133", ""}, "", {}};
    for(int j{0}; j < 16; ++j) {
      colour.items.push_back(std::array<std::string, 16>{"Pink", "Green", "Sky blue", "Pale yellow", "Magenta", "Cyan", "Pale green", "Orange", "Sea green", "Violet", "Blue", "Grey", "White", "Olive yellow", "Pale pink", "Coral"}[static_cast<size_t>(j)]);
    }
    colour.selection = settings->side_colours[0] - 220;
    dialog->controls.push_back(std::move(colour));
  }
}
void mission_editor::populate_preview() {
  auto &d{*dialog};
  d.get(920).items = {"Aircraft", "Ship", "SAM / AAA", "Radar", "Weapons", "Objects"};
  d.get(920).selection = preview_class;
  auto &names{d.get(1013).items};
  names.clear();
  preview_models.clear();
  std::array<int, 6> constexpr masks{8, 2, 1, 4, 128, 128};
  for(size_t j{1}; j < catalogue.objects.size(); ++j) {
    auto const &item{catalogue.objects[j]};
    bool const category{preview_class < 4 || ((item.affiliation & 64) && bool(item.affiliation & 32) == (preview_class == 4))};
    if((item.flags & masks.at(static_cast<size_t>(preview_class))) && category && data.registry.contains(static_cast<uint16_t>(j))) {
      names.push_back(item.name);
      preview_models.push_back(static_cast<uint16_t>(j));
    }
  }
  // The native list box has LBS_SORT: insertion order is not display order.
  std::ranges::stable_sort(preview_models, [&](uint16_t a, uint16_t b){return lower_ascii(catalogue.objects[a].name) < lower_ascii(catalogue.objects[b].name);});
  names.clear();
  for(auto model : preview_models) {
    names.push_back(catalogue.objects[model].name);
  }
  d.get(1015).enabled = preview_play;
  d.get(1016).enabled = !preview_play;
  preview_index = 0;
  d.get(1013).selection = 0;
  d.get(1013).scroll = 0;
  d.get(1011).definition.style |= 0x800;
}
void mission_editor::draw_preview(framebuffer &target) {
  auto const &names{dialog->get(1013).items};
  if(names.empty()) {
    return;
  }
  preview_index = std::clamp(preview_index, 0, static_cast<int>(names.size()) - 1);
  auto const model{preview_models.at(static_cast<size_t>(preview_index))};
  auto const &name{data.registry.at(model)};
  // The original preview control sits in the right half of dialog 103.
  auto const viewport{dialog->rect(dialog->get(1104))};
  int const x{viewport.x};
  int const y{viewport.y};
  int const width{viewport.width};
  int const height{viewport.height};
  if(width <= 0) {
    return;
  }
  // SU27.EXE 0x425aa5 / 0x42571a: orbit a world-space object with
  // world Y up, screen Y down and the original 60-degree preview frustum.
  auto const affiliation{catalogue.objects[model].affiliation};
  uint8_t const background{static_cast<uint8_t>(affiliation & 8 ? 170 : affiliation & 1 ? 218 : affiliation & 2 ? 162 : affiliation & 4 ? 218 : affiliation & 32 ? 170 : 218)};
  framebuffer preview{width, height};
  preview.clear(background);
  view_context view;
  set_projection(view, {narrow16(width), narrow16(height)}, {1000, narrow16(1000 * height / width), 1730});
  view.flags = 0x3001;
  view.ambient = 0x3000;
  view.diffuse = 0x2000;
  int const yaw{static_cast<int>(preview_yaw) + 4};
  int const pitch{static_cast<int>(preview_pitch) + 10};
  int const cp{-sine(pitch + 4096, data.trigonometry)};
  vector3s direction{narrow16(sine(yaw + 4096, data.trigonometry) * cp >> 14), narrow16(-sine(pitch, data.trigonometry)), narrow16(sine(yaw, data.trigonometry) * cp >> 14)};
  int const size{binary_view{data.editor_image.read(0x453a4eU + model * 27U, 4)}.read<int32_t>(0)};
  int const distance{static_cast<int>(std::max(1, size) * 64 / std::clamp(preview_zoom, .1, 1.25))};
  vector3i eye{0, data.metadata[model].field_02 * 8, 0};
  for(size_t j{0}; j < 3; ++j) {
    eye[j] += narrow32(int64_t{distance} * direction[j] >> 14);
    direction[j] = narrow16(-direction[j]);
  }
  auto const right{normalise14(cross14(vector3s{0, -16384, 0}, direction)).first};
  auto const up{cross14(direction, right)};
  auto transform{camera_transform(view, eye, {right, up, direction}, {0, 11585, 11585})};
  model_renderer renderer{data, view};
  renderer.globals[0] = 1;
  renderer.flags = 1;
  renderer.draw_preview(name, transform, static_cast<uint32_t>(preview_time * 16));
  preview.draw(renderer.commands);
  auto const rgba{preview.rgba(palette())};
  preview.colour_pixels = rgba;
  preview.colour_coverage.assign(rgba.size(), 1);
  for(int row{0}; row < height && row + y < 480; ++row) {
    if(row + y >= 0) {
      target.copy_span(static_cast<size_t>((row + y) * 640 + x), preview, static_cast<size_t>(row * width), static_cast<size_t>(width));
    }
  }
}
} // namespace flanker
