#include "mission_preparation.h"
#include <algorithm>
#include "flight/atmosphere.h"

namespace flanker::simulation {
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
