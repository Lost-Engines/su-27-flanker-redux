#pragma once
#include <cstdint>
#include <format>
#include <stdexcept>
#include "simulation/mission_runtime.h"

namespace flanker::demo_reference {
inline constexpr uint64_t initial_hash{14695981039346656037ULL};
inline constexpr uint64_t dos_trajectory{0x67a600da4f510162ULL};
inline constexpr uint64_t windows_trajectory{0x73a42e4c7ce3d6ceULL};

inline void hash_word(uint64_t &hash, uint32_t word) {
  for(int byte{0}; byte < 4; ++byte) {
    hash = (hash ^ (word & 255U)) * 1099511628211ULL;
    word >>= 8;
  }
}
inline void sample_player(simulation::mission_runtime const &run, uint64_t &trajectory) {
  auto const &w{run.world()};
  // FNV-1a over the native little-endian x, y, z and speed at each mission tick.
  for(uint32_t address : {0x481d75U, 0x481d79U, 0x481d7dU, 0x481de1U}) {
    hash_word(trajectory, w.get<uint32_t>(address));
  }
  int const health{run.ticks() < 3845 ? 640 : run.ticks() < 3928 ? 627 : 607};
  if(w.dos_demo() && w.get(0x481dd3) != health) {
    throw std::runtime_error{std::format("DOS player damage differs at tick {}", run.ticks())};
  }
}
} // namespace flanker::demo_reference
