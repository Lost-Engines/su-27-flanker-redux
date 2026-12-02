#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "io/binary.h"
#include "flight/model.h"
#include "resources/demo_edition.h"

namespace flanker {

inline constexpr uint8_t f15_aircraft_type{3};

constexpr bool player_flyable(uint8_t type) {
  return type == 0 || type == f15_aircraft_type || (type >= 14 && type < 40);
}

struct waypoint {
  std::array<int32_t, 3> position{};
  int16_t speed{0};
  uint16_t command{0};
  uint16_t argument{0};
};

struct aircraft_definition {
  uint16_t flags{0};
  uint8_t side{0};
  uint8_t type{0};
  uint8_t wing_size_index{0};
  uint8_t sortie{0};
  std::array<uint8_t, 4> skills{};
  uint32_t fuel{0};
  uint32_t start_tick{0};
  uint16_t initial_waypoint{1};
  std::vector<std::array<uint16_t, 2>> payloads;
  std::vector<waypoint> route;
};

struct mission_record {
  uint16_t kind{0};
  bytes payload;
};

struct mission {
  flight::model flight_model{flight::model::retail};
  demo_edition showcase{demo_edition::none};
  bool mig29_mod{false};
  std::optional<flight::waypoint_steering> steering_override;                  // Explicit launch option.
  std::string format;
  std::string recording_source;
  std::optional<uint8_t> network_slot;                                         // F=12 network recording wrapper.
  std::array<uint8_t, 39> header{};
  std::string title;
  std::string briefing;
  std::vector<aircraft_definition> aircraft;
  std::vector<mission_record> records;
  bytes recording;
};

mission load_demo(std::filesystem::path const &directory, demo_edition edition);
mission load_dos_demo(std::filesystem::path const &directory);
mission decode_mission(std::span<uint8_t const> data);
bytes encode_mission(mission const &value);

} // namespace flanker
