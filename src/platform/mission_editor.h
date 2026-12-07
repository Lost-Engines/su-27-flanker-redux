#pragma once
#include <functional>
#include "platform/settings.h"
#include "flight/airports.h"
#include "gui/widgets.h"
#include "render/world.h"
#include "resources/debrief.h"
#include "resources/editor_catalog.h"

namespace flanker {
class mission_editor {
public:
  enum class action {
    none,
    quit,
    fly,
    replay,
    network,
    debrief,
    record
  };
  mission_editor(game_data const &data, mission source, bool fresh = false, std::filesystem::path directory = {}, bool default_mig29_mod = false);
  auto update(window const &input)->action;
  auto update(gui::input const &input)->action;
  void draw(framebuffer &target);
  auto value() const->mission const & {
    return scenario;
  }
  auto palette() const->std::array<rgb, 256>;
  void command(int id);
  void open(std::filesystem::path const &path);
  void open(std::filesystem::path const &path, mission source);
  void configure(game_settings *settings);
  auto active_dialog()->gui::dialog * {
    return dialog ? &*dialog : nullptr;
  }
  auto modified() const->bool {
    return dirty;
  }
  auto filename() const->std::string;
  bool debrief_available{false};
  std::optional<debrief_log> opened_debrief;
private:
  struct field {
    std::string label;
    std::string value;
    std::function<void(int)> adjust;
    std::function<void(std::string const &)> edit;
    bool enabled{true};
    bool changes_mission{true};
    std::vector<std::string> options;
    std::function<void(int)> pick;
    int selection{0};
  };
  struct binding {
    int control;
    int page;
    std::string label;
  };
  struct file_entry {
    std::filesystem::path path;
    std::optional<mission> value;
    std::optional<debrief_log> debrief;
  };
  game_data const &data;
  bool const default_mig29_mod;
  editor_catalog catalogue;
  std::array<vector3i, 6> airports;
  bitmap_font font;
  world_renderer terrain;
  framebuffer map{640, 464};
  mission scenario;
  mission original;
  std::vector<mission> history;
  std::vector<field> fields;
  size_t aircraft{0};
  size_t waypoint_index{0};
  size_t object{0};
  size_t selected{0};
  size_t scroll{0};
  int page{0};
  int pending_classification{1};
  std::string classification_password;
  vector3i eye{0, 16000000, 0};
  vector3i previous_eye{eye};
  bool dirty{false};
  bool cached{false};
  std::string notice;
  std::filesystem::path directory;
  std::filesystem::path path;
  std::filesystem::path file_directory;
  std::vector<file_entry> files;
  bool saving{false};
  bool overwrite_pending{false};
  int deferred_command{0};
  int tool{0};
  int selection_kind{0};
  int preferences_tab{129};
  bool planning_toolbar{true};
  bool standard_toolbar{true};
  bool status_bar{true};
  std::array<std::array<std::optional<bool>, 5>, 5> side_hidden{};
  bool show_target_markers{true};
  bool show_airfields{false};
  std::array<bool, 2> show_range_rings{};
  auto unit_filter(mission_record const &record) const->size_t;
  auto unit_hidden(uint8_t side, size_t group, uint16_t flags) const->bool;
  auto hidden_object(mission_record const &record) const->bool;
  void update_visibility_controls(bool reload);
  std::optional<std::array<int, 2>> pan_from;
  std::optional<std::array<int, 2>> map_cursor;
  std::optional<std::array<int, 2>> drag_from;
  std::optional<mission> dialog_before;
  bool dirty_before{false};
  std::optional<gui::dialog> dialog;
  std::vector<gui::dialog> panels;
  static auto modeless(int id)->bool;
  void park_dialog();
  void refresh_panels();
  std::vector<binding> bindings;
  std::vector<uint16_t> preview_models;
  int object_group{0};
  int hidden_side{0};
  bool grid{false};
  bool drag_object{false};
  bool placing_aircraft{false};
  bool aircraft_placed{false};
  std::optional<mission> placement_before;
  bool placement_dirty{false};
  void finish_placement();
  void select_player();
  void new_mission();
  void set_mission(mission source);
  std::vector<int> joystick_devices;
  void joystick_options(bool save);
  void draw_joystick(gui::painter &paint);
  gui::menu_bar menus;
  action next{action::none};
  game_settings *settings{nullptr};
  std::optional<game_settings> settings_before;
  double last_click{-1};
  int preview_index{0};
  int preview_class{0};
  double preview_yaw{-7736};
  double preview_pitch{-455};
  double preview_zoom{1};
  double preview_time{0.0};
  bool preview_play{false};
  void form();
  void checkpoint();
  void validate();
  void add_aircraft();
  void erase_aircraft();
  void add_object(uint16_t kind);
  void save();
  void save_as(std::filesystem::path const &target);
  auto allowed(uint32_t mask) const->bool;
  auto route_editable() const->bool;
  auto objects() const->std::vector<size_t>;
  auto project(vector3i position) const->point2s;
  auto unproject(int x, int y) const->vector3i;
  void button(std::string label, std::function<void()> action, bool enabled = true);
  void number(std::string label, int64_t value, int64_t minimum, int64_t maximum, int64_t step, std::function<void(int64_t)> set, bool enabled = true);
  void choices(std::string label, int value, std::vector<std::string> labels, std::function<void(int)> set, bool enabled = true);
  void text(std::string label, std::string value, size_t limit, std::function<void(std::string const &)> set, bool enabled = true);
  auto enabled(int command) const->bool;
  void show_dialog(int id);
  void bind(int control, int page, std::string const &label);
  void apply_dialog();
  void close_dialog(bool cancel);
  void handle_dialog(gui::dialog_event event);
  void refresh_files(bool reset = true);
  void file_preview();
  void populate_times(uint32_t ticks, std::array<int, 4> ids);
  auto read_times(std::array<int, 4> ids) const->uint32_t;
  void message(std::string const &title, std::string const &text);
  void draw_map(framebuffer &target);
  void draw_preview(framebuffer &target);
  void populate_preview();
  void preferences(int tab);
};
} // namespace flanker
