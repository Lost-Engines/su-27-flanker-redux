#pragma once
#include <array>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <utility>
#include "math/fixed.h"
#include "gui/resources.h"
#include "resources/data_tables.h"
#include "resources/demo_edition.h"
#include "resources/image.h"
#include "resources/resource_bank.h"
#include "resources/shape.h"
#include "resources/terrain.h"

namespace flanker {

class game_data {
public:
  explicit game_data(std::filesystem::path const &directory, bool legacy_terrain = false, bool alternate_terrain = false);
  data_tables const &flight_tables(bool mig29_mod) const { return mig29_mod ? mig29_flight : image; }
  data_tables const &editor_tables(bool mig29_mod) const { return mig29_mod ? mig29_editor : editor_image; }
  void select_terrain(bool legacy, bool alternate = false, demo_edition edition = demo_edition::none);
  bytes const &small_flight_font() const;
  bool uses_legacy_terrain() const {
    return legacy_terrain;
  }
  bool uses_dos_demo_assets() const {
    return showcase == demo_edition::dos;
  }
  demo_edition selected_demo() const {
    return showcase;
  }
  struct model_metadata {
    vector3s extents{};
    int16_t radius{0};
    int16_t field_02{0};
    int16_t maximum_distance{0};
    uint16_t flags{0};
    std::array<uint8_t, 6> remaining{};
  };
  bytes demo_flight_model;
  bytes demo_world_tables;
  bytes windows_world_tables;
  resource_bank demo_cockpit_resources;
  resource_bank windows_demo_colours;
  std::array<uint8_t, 256 * 3> dos_day_palette{};
  std::array<uint8_t, 256 * 3> windows_display_palette{};
  data_tables image;
  data_tables editor_image;
  gui::resources editor_ui;
  std::map<int, std::string> editor_information;
  resource_bank model_resources;
  resource_bank terrain_resources;
  resource_bank cockpit_resources;
  std::map<std::string, terrain_tile> terrain;
  // Coarse tile origins in (north, east) draw order, including roots with only fine maps.
  std::set<std::pair<int, int>> terrain_roots;
  std::array<model_metadata, 512> metadata;
  std::map<std::string, shape> models;
  std::map<uint16_t, std::string> registry;
  sine_table trigonometry;
  std::array<rgb, 256> palette;
  std::array<rgb, 256> map_colours;
private:
  data_tables mig29_flight;
  data_tables mig29_editor;
  void load_terrain(resource_bank const &bank, bool alternate);
  bytes windows_demo_small_font;
  std::filesystem::path asset_root;
  bool legacy_terrain{false};
  bool alternate_terrain{false};
  demo_edition showcase{demo_edition::none};
};

} // namespace flanker
