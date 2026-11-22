#include "font.h"

namespace flanker {

bitmap_font::bitmap_font(std::span<uint8_t const> const data) {
  binary_view const source{data, "font"};
  if(source.read<uint8_t>(0) == 0) {
    height = source.read<uint16_t>(1);
    source.require((height == 8 || height == 16) && data.size() == 3 + 256U * static_cast<size_t>(height), "invalid row-major font");
    for(size_t code{0}; code < 256; ++code) {
      for(int row{0}; row < height; ++row) {
        glyphs.push_back(source.read<uint8_t>(3 + static_cast<size_t>(row) * 256 + code));
      }
    }
  } else {
    source.require(source.read<uint16_t>(0) == 1, "unsupported font format");
    width = source.read<uint16_t>(2);
    height = source.read<uint16_t>(4);
    source.require(width > 0 && width <= 8 && (height == 8 || height == 16) && data.size() == 6 + 256U * static_cast<size_t>(height), "invalid glyph-major font");
    glyphs.assign(data.begin() + 6, data.end());
  }
}

void bitmap_font::draw(framebuffer &target, int x, int y, std::string_view const text, uint8_t const colour) const {
  int const start{x};
  for(char const character : text) {
    if(character == '\n') {
      x = start;
      y += height;
      continue;
    }
    size_t const code{static_cast<uint8_t>(character)};
    for(int row{0}; row < height; ++row) {
      if(y + row < 0 || y + row >= target.height) {
        continue;
      }
      auto const bits{glyphs[code * static_cast<size_t>(height) + static_cast<size_t>(row)]};
      for(int column{0}; column < width; ++column) {
        if(x + column >= 0 && x + column < target.width && (bits & (128 >> column))) {
          target.write(static_cast<size_t>((y + row) * target.width + x + column), colour);
        }
      }
    }
    x += width;
  }
}

} // namespace flanker
