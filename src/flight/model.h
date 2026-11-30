#pragma once
#include <cstdint>

namespace flanker::flight {

enum class model {
  retail,
  dos_demo,
  windows_demo
};

// On-disk values for the Redux waypoint steering option in recordings.
enum class waypoint_steering : uint8_t { dos = 0, windows = 1 };

} // namespace flanker::flight
