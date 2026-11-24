#include "game_data.h"
#include <sstream>

namespace flanker {
game_data::game_data(std::filesystem::path const &directory, bool const legacy_terrain, bool const alternate_terrain)
  : demo_flight_model{read_file(directory / "demo_dos/flight.bin")},
    demo_world_tables{read_file(directory / "demo_dos/world.bin")},
    demo_cockpit_resources{directory / "demo_dos/cockpit"},
    windows_demo_colours{directory / "demo_win/colours"},
    image{directory / "tables/flight.tbl"},
    editor_image{directory / "tables/editor.tbl"},
    editor_ui{read_file(directory / "editor/ui.bin")},
    model_resources{directory / "models"},
    terrain_resources{directory / (legacy_terrain ? "terrain_legacy" : "terrain")},
    cockpit_resources{directory / "cockpit"},
    asset_root{directory},
    legacy_terrain{legacy_terrain},
    alternate_terrain{alternate_terrain} {
  auto const text{read_file(directory / "editor/tech.dat")};
  std::istringstream information{std::string{text.begin(), text.end()}};
  std::string line;
  int index{0};
  while(std::getline(information, line)) {
    if(!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if(line.starts_with('#')) {
      std::istringstream header{line.substr(1)};
      header >> index;
    } else if(index > 0 && index < 363) {
      for(char c : line) {
        editor_information[index] += c == '\t' ? "  " : std::string(1, c);
      }
      editor_information[index] += '\n';
    }
  }
  for(auto const &[name, data] : model_resources.members()) {
    if(name.ends_with(".ssh")) {
      models.emplace(name.substr(0, name.size() - 4), shape{data, name});
    }
  }
  for(auto const &[name, data] : terrain_resources.members()) {
    if(name.ends_with(".map")) {
      terrain.emplace(name, decode_terrain(data, name, alternate_terrain));
    }
  }
  auto const &raw{model_resources.at("shplib.bin")};
  binary_view const records{raw, "shape registry"};
  records.require(raw.size() % 29 == 0, "incomplete registry record");
  for(size_t i{0}; i < raw.size() / 29; ++i) {
    auto name{records.string(i * 29, 9)};
    if(auto const end{name.find('\0')}; end != std::string::npos) {
      name.resize(end);
    }
    name = lower_ascii(name);
    if(models.contains(name)) {
      registry.emplace(static_cast<uint16_t>(i + 1), name);
      auto &entry{metadata.at(i + 1)};
      for(size_t j{0}; j < 3; ++j) {
        entry.extents[j] = records.read<int16_t>(i * 29 + 9 + j * 2);
      }
      entry.radius = records.read<int16_t>(i * 29 + 15);
      entry.field_02 = records.read<int16_t>(i * 29 + 17);
      entry.maximum_distance = records.read<int16_t>(i * 29 + 19);
      entry.flags = records.read<uint16_t>(i * 29 + 21);
      for(size_t j{0}; j < 6; ++j) {
        entry.remaining[j] = records.read<uint8_t>(i * 29 + 23 + j);
      }
    }
  }
  auto const sine_bytes{image.read(0x462454, trigonometry.size() * 2)};
  binary_view const table{sine_bytes};
  for(size_t i{0}; i < trigonometry.size(); ++i) {
    trigonometry[i] = table.read<uint16_t>(i * 2);
  }
  auto const colours{image.read(0x47e380, 236 * 3)};
  for(size_t i{0}; i < 236; ++i) {
    palette[i] = {colours[i * 3], colours[i * 3 + 1], colours[i * 3 + 2]};
  }
  // The DOS loader skips the 18-byte DAY.PAL header and sends all 256
  // entries to the six-bit VGA DAC. Expand those six bits for RGB output.
  auto const &day{demo_cockpit_resources.at("day.pal")};
  if(day.size() != 18 + dos_day_palette.size()) {
    throw format_error{"incorrect DOS daylight palette size"};
  }
  for(size_t i{0}; i < dos_day_palette.size(); ++i) {
    uint8_t const v{day[18 + i]};
    dos_day_palette[i] = static_cast<uint8_t>((v & 252) | (v >> 6));
  }
  map_colours = palette;
  auto const map_rgb{read_file(directory / "tables/map_palette.rgb")};
  if(map_rgb.size() != 76 * 3) {
    throw format_error{"incorrect map palette size"};
  }
  for(size_t i{0}; i < 76; ++i) {
    map_colours[160 + i] = {map_rgb[i * 3], map_rgb[i * 3 + 1], map_rgb[i * 3 + 2]};
  }
}

void game_data::select_terrain(bool const legacy, bool const alternate, bool const dos_demo) {
  if(legacy == legacy_terrain && alternate == alternate_terrain && dos_demo == demo_terrain) {
    return;
  }
  resource_bank replacement{asset_root / (dos_demo ? "demo_dos/terrain" : legacy ? "terrain_legacy" : "terrain")};
  std::map<std::string, terrain_tile> decoded;
  for(auto const &[name, raw] : replacement.members()) {
    if(name.ends_with(".map")) {
      // OpenGL needs convex land polygons in every map bank, including the DOS demo.
      decoded.emplace(name, decode_terrain(raw, name, alternate));
    }
  }
  terrain_resources = std::move(replacement);
  terrain = std::move(decoded);
  legacy_terrain = legacy;
  alternate_terrain = alternate;
  demo_terrain = dos_demo;
}

} // namespace flanker
