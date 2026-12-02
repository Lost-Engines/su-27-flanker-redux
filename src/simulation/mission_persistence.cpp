#include <format>
#include "mission_runtime.h"
#include "simulation/detail/mission_runtime_state.h"
#include "simulation/detail/mission_save.h"

namespace flanker::simulation {
namespace {
void append(bytes &out, uint16_t value) {
  out.push_back(static_cast<uint8_t>(value));
  out.push_back(static_cast<uint8_t>(value >> 8));
}
}
bool mission_runtime::can_recover() const {
  auto const &e{state->e};
  return !replaying() && !state->online && !(e.get<uint8_t>(0x482860) & 4) && e.get<uint16_t>(0x464408) && e.get(0x462428)
    && (!(e.get<uint32_t>(0x481dd7) & 0x8000) || e.get(0x46382c));
}
void mission_runtime::recover() {
  if(!can_recover()) {
    throw format_error{"this mission does not permit aircraft recovery here"};
  }
  state->spawner.recover(detail::player_aircraft::address);
  state->recording_interrupted = true;
  resume();
}
mission mission_runtime::saved_mission() {
  if(replaying()) {
    throw format_error{"finish playback before saving a tactical situation"};
  }
  if(state->online || (state->e.get<uint8_t>(0x482860) & 4)) {
    throw format_error{"tactical saves are unavailable during a network mission"};
  }
  auto &s{*state};
  auto &e{s.e};
  mission result;
  result.format = "FM15";
  result.mig29_mod = s.scenario.mig29_mod;
  std::ranges::copy(e.read_bytes(0x482360, 39), result.header.begin());
  auto const time{e.get<uint32_t>(0x462b70)};
  for(uint32_t j{0}; j < 4; ++j) {
    result.header[2 + j] = static_cast<uint8_t>(time >> (8 * j));
  }
  result.title = s.scenario.title;
  auto const seconds{time >> 4};
  result.briefing = std::format("Saved situation: day {}, {:02}:{:02}:{:02}.\n\n", seconds / 86400 + 1, seconds / 3600 % 24, seconds / 60 % 60, seconds % 60) + s.scenario.briefing;
  if(result.briefing.size() > 65535) {
    result.briefing.resize(65535);
  }
  auto records{s.history.records()};
  for(auto &&r : detail::save_actors(e)) {
    records.push_back(std::move(r));
  }
  for(auto &&r : detail::save_tasks(e)) {
    records.push_back(std::move(r));
  }
  auto p{e.get<uint32_t>(0x464444)};
  for(size_t n{0}; p; p = e.get<uint32_t>(p), ++n) {
    if(n > 65536) {
      throw format_error{"cyclic saved mission target list"};
    }
    records.push_back({12, e.read_bytes(p + 4, 13)});
  }
  if(e.get<uint8_t>(0x464440)) {
    records.push_back({10, e.read_bytes(0x4657a8, 52)});
  }
  // Decode the original record stream once, so structured aircraft and raw
  // records agree before handing it back to the common mission writer/editor.
  auto bytes{encode_mission(result)};
  bytes.resize(bytes.size() - 2);
  for(auto const &r : records) {
    if(r.payload.size() > 65533) {
      throw format_error{"oversized saved mission record"};
    }
    append(bytes, static_cast<uint16_t>(r.payload.size() + 2));
    append(bytes, r.kind);
    bytes.insert(bytes.end(), r.payload.begin(), r.payload.end());
  }
  append(bytes, 0);
  return decode_mission(bytes);
}
} // namespace flanker::simulation
