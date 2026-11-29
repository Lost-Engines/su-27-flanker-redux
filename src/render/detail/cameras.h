#pragma once
#include <functional>
#include <optional>
#include "io/address_space.h"
#include "resources/game_data.h"

namespace flanker::detail {

class camera_state : public address_space {
public:
  explicit camera_state(game_data const &data);
  game_data const &data;
  bool inspect_crash{false};
  std::function<uint32_t(uint32_t)> actor_class = [](uint32_t){return 0;};
  std::function<uint32_t(int16_t)> lookup = [](int16_t){return 0;};
  std::function<std::optional<vector3i>(vector3i const &)> tower_position;
  std::function<uint32_t(vector3i const &, int32_t, uint16_t)> nearby = [](vector3i const &, int32_t, uint16_t){return 0;};
  std::function<void()> draw_world = []{};

  void reference(uint32_t address, uint32_t value);
  bool accepts_subject(uint32_t controller, uint32_t actor_flags) const;
  void next(uint32_t controller, std::function<void(int)> const &command);
  int initialise(uint32_t controller, std::function<void(int)> const &command, uint32_t subject = 0);
  void outside_key(uint32_t controller, int key);
  void chase_key(uint32_t controller, int key);
  void outside_frame(uint32_t controller);
  void chase_frame(uint32_t controller);
  void tower_key(uint32_t controller, int key);
  void tower_location(uint32_t controller);
  void tower_frame(uint32_t controller);
  std::array<std::array<int, 3>, 8> launch_clock(uint32_t ticks);

private:
  std::optional<int32_t> crash_tick;
  int16_t crash_distance{64};
  bool crash_manual{false};
  int16_t h(uint32_t address) const {
    return get<int16_t>(address);
  }
  uint32_t u(uint32_t address) const {
    return get<uint32_t>(address);
  }
  void hput(uint32_t address, int64_t value) {
    put<int16_t>(address, value);
  }
  vector3i position(uint32_t address) const {
    return vector<int32_t>(address);
  }
  vector3s transform(uint32_t basis, vector3s const &vector, bool transpose = false) const;
  std::array<int32_t, 12> chase_target(uint32_t controller) const;
  void dos_chase_frame(std::array<int32_t, 12> const &target);
  void commit(vector3i const &position, vector3s forward, vector3s up);
  void handoff(uint32_t controller, std::function<void(int)> const &command);
};


} // namespace flanker::detail
