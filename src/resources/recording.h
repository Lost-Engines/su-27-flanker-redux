#pragma once
#include <array>
#include <functional>
#include <optional>
#include "io/binary.h"

namespace flanker {
using recorded_controls = std::array<int16_t, 8>;
struct recorded_packet {
  uint32_t first{0};
  uint32_t second{0};
  bytes payload;
};
struct recording_frame {
  uint32_t tick{0};
  uint8_t flags{0x60};
  bytes keys;
  std::array<std::optional<int16_t>, 8> controls;
  std::optional<recorded_packet> packet;
};
struct recording {
  std::vector<recording_frame> frames;
  uint32_t end_tick{0};
};
recording decode_recording(std::span<uint8_t const> data);
bool recorded_view_key(uint8_t code);

class input_recorder {
public:
  // Exact original writer by default. The corrected option includes both look
  // angles on a Y-only change, avoiding the original bit-six ambiguity.
  explicit input_recorder(bool correct_angles = false) : correct_angles{correct_angles} {}
  void key(uint8_t code, uint32_t modifiers);
  void controls(recorded_controls const &values);
  void packet(recorded_packet const &packet);
  void tick();
  bytes const &output() const {
    return data;
  }
  bytes finish() const;
private:
  bool correct_angles;
  bytes data{13, 0};
  bytes keys;
  bytes changes;
  recorded_controls last{};
  uint8_t delta{0};
  uint8_t tag{0};
  void flush(recorded_packet const *packet = nullptr);
};

class input_playback {
public:
  explicit input_playback(recording source);
  recorded_controls controls{};
  bool manual_camera{false};
  std::function<void(recorded_packet const &)> packet = [](auto const &){ throw format_error{"network recording receiver is not connected"}; };
  bool has_network_packets() const;
  void initial_network_packets(std::function<bool()> const &ready);
  bool apply(uint32_t tick,std::function<void(uint8_t)> const &key);
  uint32_t end_tick() const {
    return source.end_tick;
  }
private:
  recording source;
  size_t cursor{0};
};
} // namespace flanker
