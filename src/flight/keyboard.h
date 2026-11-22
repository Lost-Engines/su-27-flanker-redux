#pragma once
#include <functional>
#include <utility>
#include "io/address_space.h"

namespace flanker::flight {

/// Original 1.5 key dispatcher. Codes are the game's translated scan codes,
/// including bit 7 for release; platform events are translated separately.
class keyboard {
public:
  explicit keyboard(address_space &memory) : e{memory} {}
  std::function<void(uint32_t)> system_key = [](uint32_t){};
  std::function<void()> reload_payload = []{};
  std::function<std::pair<uint16_t, int16_t>()> jettison = []{ return std::pair<uint16_t, int16_t>{}; };
  std::function<void()> refill_countermeasures = []{};
  std::function<void()> sound_options = []{};
  std::function<void()> calibrate = []{};
  std::function<void()> smoke = []{};
  std::function<void()> switch_camera = []{};
  std::function<void(uint32_t)> next_camera = [](uint32_t){};
  std::function<void(uint32_t, uint8_t)> camera_key = [](uint32_t, uint8_t){};
  std::function<void(uint8_t)> lower_view = [](uint8_t){};
  void event(uint32_t code);
  void latch();
  void release_all();
private:
  address_space &e;
  void modifier(uint32_t mask);
  void stores();
};

} // namespace flanker::flight
