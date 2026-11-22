#include "atmosphere.h"
#include <algorithm>

namespace flanker::flight {

weather_words derive_weather(weather_words words, sine_table const &table) {
  for(auto const &indices : std::array<std::array<size_t, 3>, 2>{{{18, 19, 11}, {16, 17, 8}}}) {
    auto const [speed, direction, destination]{indices};
    auto const angle{narrow16(divide(words[direction] * 2048, 45) + 8192)};
    words[destination] = narrow16(words[speed] * sine(angle + 4096, table) >> 14);
    words[destination + 1] = 0;
    words[destination + 2] = narrow16(words[speed] * sine(angle, table) >> 14);
  }
  words[7] = 0;
  words[14] = narrow16(std::clamp(int{words[14]}, -15, 35));
  int32_t const temperature{divide((words[14] - 15) * 16384, 288)};
  int32_t const pressure{divide(words[15] * 16384, 1013)};
  words[1] = narrow16(divide(temperature, 2) + 16384);
  words[0] = narrow16(pressure - temperature);
  words[3] = words[0];
  words[2] = narrow16(divide(pressure * words[1], words[3]));
  return words;
}

std::pair<int16_t, int32_t> air_data(weather_words const &weather, int32_t const altitude_metres, int32_t const speed_half_ms) {
  int32_t const speed_of_sound{altitude_metres >= 11000 ? 565 : ((4096 - (altitude_metres >> 4)) * 680) >> 12};
  int16_t const mach{narrow16(divide(shift_left(speed_half_ms, 12), weather[1] * speed_of_sound >> 14))};
  int32_t const density{divide(narrow32(int64_t{25000 - altitude_metres} * 4096), altitude_metres + 25000)};
  return {mach, narrow32(int64_t{weather[0]} * density) >> 14};
}

std::pair<int16_t, vector3s> wind_at(weather_words const &weather, int32_t const altitude) {
  int16_t turbulence{0};
  if(altitude > 0x40d80 && altitude <= 0x42680) {
    turbulence = weather[6];
  } else if(altitude > 0x11300 && altitude <= 0x14500) {
    turbulence = weather[5];
  } else if(altitude > 0x140 && altitude <= 0x640) {
    turbulence = weather[7];
  }
  vector3s wind;
  for(size_t i{0}; i < wind.size(); ++i) {
    int16_t const low{weather[11 + i]};
    int16_t const high{weather[8 + i]};
    if(altitude > 0x8500) {
      wind[i] = high;
    } else if(altitude > 0x800) {
      wind[i] = narrow16(low + (narrow16(high - low) * narrow16(altitude >> 1) >> 14));
    } else if(altitude < 0x201) {
      wind[i] = narrow16(low * narrow16(shift_left(altitude, 3)) >> 14);
    } else {
      wind[i] = low;
    }
  }
  return {turbulence, wind};
}

} // namespace flanker::flight
