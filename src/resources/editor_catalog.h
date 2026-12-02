#pragma once
#include "resources/data_tables.h"
#include "resources/mission.h"

namespace flanker {
struct aircraft_limits {
  uint16_t minimum_speed{0};
  uint16_t cruising_speed{0};
  uint16_t maximum_speed{0};
  uint16_t maximum_mach{0};
  uint16_t minimum_altitude{0};
  uint16_t cruising_altitude{0};
  uint16_t maximum_altitude{0};
};
struct payload_preset {
  std::string name;
  uint16_t sorties{0};
  uint16_t defaults{0};
  std::vector<std::array<uint16_t, 2>> payloads;
};
struct editor_aircraft {
  std::string name;
  aircraft_limits limits;
  uint16_t sorties{0};
  uint32_t empty_mass{0};
  uint32_t fuel_capacity{0};
  uint32_t range{0};
  std::vector<payload_preset> presets;
};
editor_aircraft read_editor_aircraft(data_tables const &image, uint8_t type);
struct editor_object {
  uint16_t type{0};
  uint16_t symbol{0};
  uint8_t flags{0};
  uint8_t affiliation{0};
  uint32_t detection{0};
  uint32_t threat{0};
  std::string name;
};
class editor_catalog {
public:
  explicit editor_catalog(data_tables const &image);
  std::array<editor_aircraft, 40> aircraft;
  std::array<editor_object, 363> objects;
  std::array<uint32_t, 60> map_bitmaps;
};
} // namespace flanker
