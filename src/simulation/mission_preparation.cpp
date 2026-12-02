#include "mission_preparation.h"
#include <algorithm>
#include "flight/atmosphere.h"
#include "resources/editor_catalog.h"

namespace flanker::simulation {
bool select_f15_flight(mission &scenario, data_tables const &editor_tables) {
  aircraft_definition *flight{nullptr};
  for(auto &candidate : scenario.aircraft) {
    // A single waypoint only launches for a ground-alert intercept (GAI).
    if(candidate.route.empty() || (candidate.route.size() == 1 && candidate.sortie != 4)) continue;
    if(candidate.skills[0] == 4 && player_flyable(candidate.type)) {
      flight = &candidate;
      break;
    }
    if(candidate.type == f15_aircraft_type && (!flight || candidate.start_tick < flight->start_tick)) {
      flight = &candidate;
    }
  }
  if(!flight) return false;
  if(flight->type != f15_aircraft_type) {
    auto const previous_capacity{read_editor_aircraft(editor_tables, flight->type).fuel_capacity};
    auto const f15{read_editor_aircraft(editor_tables, f15_aircraft_type)};
    auto const external_stores{[](std::span<std::array<uint16_t, 2> const> slots){
      return slots.size() > 1 && std::ranges::any_of(slots.subspan(1), [](auto const &p){return p[0] && p[1];});
    }};
    bool const armed{external_stores(flight->payloads)};
    auto const preset{std::ranges::find_if(f15.presets, [&](payload_preset const &p){return external_stores(p.payloads) == armed;})};
    if(!previous_capacity || preset == f15.presets.end()) throw format_error{"missing aircraft capacity or F-15 loadout"};
    flight->fuel = static_cast<uint32_t>(uint64_t{std::min(flight->fuel, previous_capacity)} * f15.fuel_capacity / previous_capacity);
    flight->payloads = preset->payloads;
    flight->type = f15_aircraft_type;
  }
  flight->skills[0] = 4;
  scenario.header[10] = flight->side;
  return true;
}

mission prepare_live_mission(mission const &source, sine_table const &table) {
  auto result{source};
  result.format = "FM15";
  result.recording_source.clear();
  result.recording.clear();
  result.network_slot.reset();
  for(auto &record : result.records) {
    if(record.kind != 10) {
      continue;
    }
    binary_view const raw{record.payload};
    raw.require(record.payload.size() == 52, "invalid mission weather record");
    flight::weather_words words;
    for(size_t j{0}; j < words.size(); ++j) {
      words[j] = raw.read<int16_t>(j * 2);
    }
    words = flight::derive_weather(words, table);
    auto const put{[&](size_t at, auto value){
      using T = decltype(value);
      auto const bits{static_cast<std::make_unsigned_t<T>>(value)};
      for(size_t j{0}; j < sizeof(T); ++j) {
        record.payload[at + j] = static_cast<uint8_t>(bits >> (8 * j));
      }
    }};
    for(size_t j{0}; j < words.size(); ++j) {
      put(j * 2, words[j]);
    }
    // Editor read 0x411eb3 and write 0x411f62. Old mission files can carry a
    // visibility value in the later cloud-selection slot; the editor clears it.
    put(40, std::clamp(raw.read<int32_t>(40), 64000, 128000));
    auto const cloud{raw.read<int16_t>(48)};
    put(48, int16_t{cloud == 1 || cloud == 2 ? cloud : int16_t{0}});
  }
  return result;
}
} // namespace flanker::simulation
