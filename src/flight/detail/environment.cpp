#include "environment.h"

namespace flanker::flight::detail {

environment::environment(data_tables const &image)
  : motion{image},
    tables{image},
    blocks{owned_blocks} {
  /// Retain original record boundaries privately for differential testing of state writes.
  std::array<std::array<uint32_t, 2>, 14> const ranges{{
    {0x462a30, 24}, {0x4623e0, 16}, {0x462b70, 4}, {0x47e8d8, 4}, {0x46244c, 8},
    {0x463824, 12}, {0x463b70, 384}, {0x4643f8, 12}, {0x465770, 52},
    {0x465964, 4}, {0x481b70, 16}, {0x481d18, 56}, {0x4820e0, 4}, {0x47bac0, 4}
  }};
  for(auto const &[address, size] : ranges) {
    blocks.emplace(address, image.read(address, size));
  }
  ground_invalid = [](player_state const &){return false;};
  landing_surface = [](player_state const &){return 0;};
  terrain_bound = [](player_state const &){return 0;};
}

environment::environment(data_tables const &image, std::map<uint32_t, bytes> &shared_blocks)
  : motion{image},
    tables{image},
    blocks{shared_blocks} {
  ground_invalid = [](player_state const &){return false;};
  landing_surface = [](player_state const &){return 0;};
  terrain_bound = [](player_state const &){return 0;};
}

int32_t environment::impact() {
  put(0x47bac0, 2);
  return 2;
}

int32_t mul(int32_t const a, int32_t const b) {
  return narrow32(int64_t{a} * b);
}

int32_t scaled(int32_t const a, int32_t const b, unsigned const shift) {
  return mul(a, b) >> shift;
}

} // namespace flanker::flight::detail
