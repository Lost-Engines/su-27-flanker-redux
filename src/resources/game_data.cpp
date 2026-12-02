#include "game_data.h"
#include <charconv>
#include <sstream>

namespace flanker {
namespace {
// Vladimir Kazakov's retail 1.5 conversion. Both patched aircraft definitions
// are byte-for-byte copies of the existing MiG-29 row in their respective tables.
void apply_mig29_mod(data_tables &flight, data_tables &editor) {
  flight.write(0x4663e0, flight.read(0x466443, 99));
  editor.write(0x458560, editor.read(0x459358, 44));
  for(uint32_t address : {0x452860U, 0x452870U, 0x452880U, 0x452890U}) {
    editor.write(address, {'M', 'i', 'G', '2', '9'});
  }

  // Two editor presets are edited in place, including the one shared with AI MiGs.
  editor.write(0x4585da, {'2', '3', 'r', 0, 0, 0, 0, 0});
  editor.write(0x4585ec, {0x58, 0, 0x18, 0, 0x04, 0x01, 0x2e});
  editor.write(0x4585f6, {2});
  editor.write(0x4585fa, {2});
  editor.write(0x4593d4, {',', 'R', '-', '6', '0'});
  editor.write(0x4593fe, {2});
  editor.write(0x459402, {2});

  // HUD mode abbreviations in the original CP866 font.
  flight.write(0x462918, {0xad, 0xa0, 0xa2, 0});
  flight.write(0x462921, {0xa2});
  flight.write(0x462929, {0xa2});
  flight.write(0x462938, {0xe4, 0xa8});
  flight.write(0x462940, {0xe8, 0xab, 0xa5, 0xac});
  flight.write(0x462948, {0xad, 0xa0, 0xa2});
  flight.write(0x462950, {0xac, 0xa0, 0xe0, 0xe8});
  flight.write(0x462958, {0xa2, 0xae, 0xa7, 0xa2});
  flight.write(0x462960, {0xaf, 0xae, 0xe1});
}
}

game_data::game_data(std::filesystem::path const &directory, bool const legacy_terrain, bool const alternate_terrain)
  : demo_flight_model{read_file(directory / "demo_dos/flight.bin")},
    demo_world_tables{read_file(directory / "demo_dos/world.bin")},
    windows_world_tables{read_file(directory / "demo_win/world.bin")},
    demo_cockpit_resources{directory / "demo_dos/cockpit"},
    windows_demo_colours{directory / "demo_win/colours"},
    image{directory / "tables/flight.tbl"},
    editor_image{directory / "tables/editor.tbl"},
    editor_ui{read_file(directory / "editor/ui.bin")},
    model_resources{directory / "models"},
    terrain_resources{directory / (legacy_terrain ? "terrain_legacy" : "terrain")},
    cockpit_resources{directory / "cockpit"},
    mig29_flight{image},
    mig29_editor{editor_image},
    windows_demo_small_font{read_file(directory / "demo_win/font8x8.fnt")},
    asset_root{directory},
    legacy_terrain{legacy_terrain},
    alternate_terrain{alternate_terrain} {
  apply_mig29_mod(mig29_flight, mig29_editor);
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
  load_terrain(terrain_resources, alternate_terrain);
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
  auto const windows{read_file(directory / "demo_win/palette.rgb")};
  if(windows.size() != 236 * 3) {
    throw format_error{"incorrect Windows demo display palette size"};
  }
  std::copy(windows.begin(), windows.end(), windows_display_palette.begin());
  map_colours = palette;
  auto const map_rgb{read_file(directory / "tables/map_palette.rgb")};
  if(map_rgb.size() != 76 * 3) {
    throw format_error{"incorrect map palette size"};
  }
  for(size_t i{0}; i < 76; ++i) {
    map_colours[160 + i] = {map_rgb[i * 3], map_rgb[i * 3 + 1], map_rgb[i * 3 + 2]};
  }
}

bytes const &game_data::small_flight_font() const {
  return showcase == demo_edition::windows ? windows_demo_small_font : cockpit_resources.at("font8x8.fnt");
}

void game_data::load_terrain(resource_bank const &bank, bool const alternate) {
  std::map<std::string, terrain_tile> decoded;
  std::set<std::pair<int, int>> roots;
  for(auto const &[name, raw] : bank.members()) {
    if(!name.ends_with(".map")) {
      continue;
    }
    decoded.emplace(name, decode_terrain(raw, name, alternate));
    // The first six hex digits encode the signed east and north tile indices.
    if(name.size() < 10) {
      continue;
    }
    uint32_t cell{};
    auto const [end, error]{std::from_chars(name.data(), name.data() + 6, cell, 16)};
    if(error == std::errc{} && end == name.data() + 6) {
      roots.emplace(narrow16((cell & 4095) << 4), narrow16((cell >> 12) << 4));
    }
  }
  terrain = std::move(decoded);
  terrain_roots = std::move(roots);
}

void game_data::select_terrain(bool const legacy, bool const alternate, demo_edition const edition) {
  if(legacy == legacy_terrain && alternate == alternate_terrain && edition == showcase) {
    return;
  }
  resource_bank replacement{asset_root / (edition != demo_edition::none ? "demo_dos/terrain" : legacy ? "terrain_legacy" : "terrain")};
  load_terrain(replacement, alternate);
  terrain_resources = std::move(replacement);
  legacy_terrain = legacy;
  alternate_terrain = alternate;
  showcase = edition;
}

} // namespace flanker
