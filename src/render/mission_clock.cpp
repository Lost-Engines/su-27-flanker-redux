#include "mission_clock.h"
#include "math/fixed.h"

namespace flanker {
mission_clock::mission_clock(game_data const &data) : data{data} {
  // The original blitter uses this embedded, bottom-up 8-bit BMP directly;
  // palette index 255 is transparent; Windows reserves its first ten entries.
  auto const clock_bytes{data.image.read(0x47bb6a, 0x2176)};
  binary_view const clock{clock_bytes};
  face.width = static_cast<uint16_t>(clock.read<uint32_t>(18));
  face.height = static_cast<uint16_t>(clock.read<uint32_t>(22));
  auto const stride{(face.width + 7U) & ~7U};
  face.pixels.resize(size_t{face.width} * face.height);
  face.coverage.resize(face.pixels.size());
  for(unsigned y{0}; y < face.height; ++y) {
    for(unsigned x{0}; x < face.width; ++x) {
      auto const colour{clock.read<uint8_t>(0x436 + (face.height - 1 - y) * stride + x)};
      size_t const at{y * face.width + x};
      face.pixels[at] = colour >= 10 && colour <= 245 ? static_cast<uint8_t>(colour - 10) : 0;
      face.coverage[at] = colour == 255 ? 0 : 255;
    }
  }
}
void mission_clock::draw(framebuffer &target, uint32_t const ticks, bool const centred) const {
  int const x{centred ? 269 : 534};
  int const y{centred ? 204 : 408};
  target.image(face, {x - target.origin[0], y - target.origin[1]});
  auto const seconds{ticks >> 4};
  auto const day{seconds / 86400 + 1};
  auto const hour{seconds / 3600 % 24};
  auto const minute{seconds / 60 % 60};
  std::array<uint32_t, 8> const digits{day / 10, day % 10, hour / 10, hour % 10, minute / 10, minute % 10, seconds / 10 % 6, seconds % 10};
  std::array<int, 8> constexpr dx{72, 85, 12, 25, 42, 55, 72, 85};
  for(size_t j{0}; j < digits.size(); ++j) {
    // The original assumes a two-digit day. Keep long-running flights bounded.
    auto const pointer{binary_view{data.image.read(0x468ff0 + digits[j] % 10 * 4, 4)}.read<uint32_t>(0)};
    target.bitmap(data.image.read(pointer, 1024), {narrow16(x + dx[j] - target.origin[0]), narrow16(y + (j < 2 ? 16 : 44) - target.origin[1])}, 15);
  }
}
} // namespace flanker
