#include "environment.h"
#include "resources/editor_catalog.h"

namespace flanker::flight::detail {

environment::environment(data_tables const &image)
  : motion{image},
    tables{image},
    blocks{owned_blocks} {
  /// Retain original record boundaries privately for differential testing of state writes.
  std::array<std::array<uint32_t, 2>, 14> const ranges{{
    {0x462a30, 24}, {0x4623e0, 16}, {0x462b70, 4}, {0x47e8d8, 4}, {0x46244c, 8},
    {0x463824, 12}, {0x463b70, 384}, {0x4643f8, 12}, {0x465770, 52},
    {0x465964, 4}, {0x481b70, 16}, {0x481d18, 56}, {0x4820e0, 4}, {0x47bac0, 4}
  }};
  for(auto const &[address, size] : ranges) {
    blocks.emplace(address, image.read(address, size));
  }
  ground_invalid = [](player_state const &){return false;};
  landing_surface = [](player_state const &){return 0;};
  terrain_bound = [](player_state const &){return 0;};
}

environment::environment(data_tables const &image, std::map<uint32_t, bytes> &shared_blocks)
  : motion{image},
    tables{image},
    blocks{shared_blocks} {
  ground_invalid = [](player_state const &){return false;};
  landing_surface = [](player_state const &){return 0;};
  terrain_bound = [](player_state const &){return 0;};
}

void environment::select_model(model const variant, std::span<uint8_t const> raw) {
  motion.flight_model = variant;
  if(variant != model::dos_demo) {
    return;
  }
  binary_view const data{raw};
  data.require(raw.size() == 580 && data.string(0, 8) == "D95FLM01", "invalid DOS demo flight tables");
  binary_reader reader{data};
  reader.take(8);
  for(auto &row : tables.thrust) {
    for(auto &value : row) {
      value = reader.read<int32_t>();
    }
  }
  for(size_t i{0}; i < 13; ++i) {
    for(auto &value : tables.aerodynamic_primary[i]) {
      value = reader.read<int32_t>();
    }
  }
  // The demo has thirteen Mach breakpoints; retain its final sentinel.
  tables.aerodynamic_primary[13] = tables.aerodynamic_primary[12];
  tables.aerodynamic_primary[14] = tables.aerodynamic_primary[12];
  for(uint32_t i{0}; i < 12; ++i) {
    put(0x463868 + i * 4, reader.read<int32_t>());
  }
}

void environment::configure_f15(data_tables const &editor_tables, int32_t standing_height) {
  auto const aircraft{read_editor_aircraft(editor_tables, f15_aircraft_type)};
  put(0x463b70, int64_t{aircraft.empty_mass} * 1024);
  refuelling_limit = static_cast<int32_t>(aircraft.fuel_capacity * 1024);
  motion.mig29_mod = false;
  motion.ground_height = standing_height;
  motion.wheel_offset[1] = narrow16(motion.ground_origin - standing_height);
  put(0x463b84, motion.ground_height);
  put<int16_t>(0x463b8e, motion.wheel_offset[1]);
}

int32_t environment::impact() {
  put(0x47bac0, 2);
  return 2;
}

int32_t mul(int32_t const a, int32_t const b) {
  return narrow32(int64_t{a} * b);
}

int32_t scaled(int32_t const a, int32_t const b, unsigned const shift) {
  return mul(a, b) >> shift;
}

} // namespace flanker::flight::detail
