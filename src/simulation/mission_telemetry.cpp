#include <algorithm>
#include "flight/detail/player_state.h"
#include "mission_runtime.h"
#include "simulation/detail/mission_runtime_state.h"

namespace flanker::simulation {

flight::player_telemetry mission_runtime::telemetry() const {
  auto &e{state->e};
  uint32_t constexpr a{detail::player_aircraft::address};
  flight::detail::player_state p;
  auto const bytes{e.mutable_bytes(a, p.data.size())};
  std::copy(bytes.begin(), bytes.end(), p.data.begin());
  auto &route{state->display_route};
  route.clear();
  auto const count{p.get<int16_t>(0x101)};
  auto const address{p.get<uint32_t>(0x103)};
  if(count < 0 || count > 32) {
    throw format_error{"invalid player display route"};
  }
  for(uint32_t i{0}; i < static_cast<uint32_t>(count); ++i) {
    auto const w{address + i * 18};
    route.push_back({e.vector<int32_t>(w), e.get<int16_t>(w + 12), e.get<uint16_t>(w + 14), e.get<uint16_t>(w + 16)});
  }
  flight::navigation_telemetry nav{e.get(0x481d28), e.get<int8_t>(0x48209c), e.get<uint32_t>(0x481d30), e.get<uint16_t>(0x482090),
    e.get<int16_t>(0x48209d), e.get<int16_t>(0x48209f), e.get<int16_t>(0x4820a1), e.get<int16_t>(0x4820a3), e.get<uint16_t>(0x4820a5),
    e.get(0x4820a7), e.get(0x4820af), e.get<int16_t>(0x4820b3), e.get<int16_t>(0x4820b7), e.get<int16_t>(0x4820b9),
    e.get<int16_t>(0x481b62), e.get(0x481b78), p.get<int16_t>(0xff), route};
  if(auto const approach{e.get<uint32_t>(0x482094)}) {
    nav.airport_centre = e.vector<int32_t>(approach);
    nav.approach_point = e.vector<int32_t>(approach + 0x1c);
  }
  std::array<int16_t, 7> actuators;
  for(uint32_t i{0}; i < actuators.size(); ++i) {
    actuators[i] = p.get<int16_t>(0x10f + i * 2);
  }
  std::vector<int16_t> stores;
  if(auto const layout{p.get<uint32_t>(0x125)}) {
    auto const slots{e.get<int16_t>(layout)};
    if(slots < 0 || slots > 12) {
      throw format_error{"invalid player pylon layout"};
    }
    for(uint32_t i{1}; i < static_cast<uint32_t>(slots); ++i) {
      auto const weapon{p.get<uint32_t>(0x12b + i * 6)};
      stores.push_back(weapon ? narrow16(e.get(weapon + 35)) : 0);
    }
  }
  return {p.vector<int32_t>(0x25), p.basis(0x13), p.get(0x91), p.get(0x300), p.get(0x1ba), p.get(0x8d), p.get(0x1b2), p.get(0x1b6),
    e.get(0x463c80), p.get<int16_t>(0xf1), p.get<int16_t>(0x2f6), {e.get(0x463c84), e.get(0x463c88)}, actuators, p.get(0x1d8),
    p.get<uint16_t>(0x7f), e.get<uint32_t>(0x481d34), e.get(0x47bac0) != 0, p.get<int16_t>(0xef), p.get<int16_t>(0xeb), p.get<int16_t>(0xed),
    p.vector(0x95), p.vector(0xf3), p.vector(0x2fa), p.basis(0x21c), {e.get(0x463c8c), e.get(0x463c90)}, p.get(0x304), p.get(0x1c2),
    e.get<uint16_t>(0x481d10), p.get(0x33a), p.get<int16_t>(0x2f8), p.vector(0x2dc), p.basis(0x23a), nav,
    e.get(0x462b70), e.get(0x4657a0), e.get(0x465798),
    binary_view{state->scenario.header}.read<uint32_t>(6),
    {p.get<uint32_t>(0x87), p.get<uint16_t>(0xf9), p.get<uint16_t>(0x107), p.get<uint8_t>(0x12), p.get<uint8_t>(0xea),
      {e.get<int16_t>(0x481b72), e.get<int16_t>(0x481b70), e.get<int16_t>(0x481b74)}, e.get(0x463824),
      (e.get<uint16_t>(0x463820) & 32768) != 0, std::move(stores)}};
}

} // namespace flanker::simulation
