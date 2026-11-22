#include "defaults.h"
#include "simulation/mission_preparation.h"
namespace flanker::editor {
namespace {
template<typename B, typename T> void put(B &bytes, size_t at, T value) {
  auto bits{static_cast<std::make_unsigned_t<T>>(value)};
  for(size_t j{0}; j < sizeof(T); ++j) {
    bytes[at + j] = static_cast<uint8_t>(bits >> (j * 8));
  }
}
}
std::array<uint8_t, 39> default_header() {
  // SU27.EXE 0x425f60: noon, Russia, unrestricted skill range, realistic health.
  std::array<uint8_t, 39> header{};
  put(header, 2, uint32_t{12 * 3600 * 16});
  header[10] = 1;
  header[13] = 3;
  return header;
}
mission_record default_weather(sine_table const &table) {
  // SU27.EXE 0x411db0. The final unused word starts at zero in our storage.
  mission value;
  value.records.push_back({10, bytes(52)});
  auto &b{value.records.back().payload};
  put(b, 28, int16_t{20});
  put(b, 30, int16_t{1013});
  put(b, 32, int16_t{10});
  put(b, 36, int16_t{5});
  put(b, 40, int32_t{64000});
  put(b, 44, int32_t{128000});
  return simulation::prepare_live_mission(value, table).records.front();
}
} // namespace flanker::editor
