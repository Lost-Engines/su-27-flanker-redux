#pragma once
#include "render/instruments/hud.h"

namespace flanker::instruments {
std::vector<command> control_position(address_space const &values);
std::vector<command> view_direction(state const &values, int y = 6, int width = 120);
struct text_definition {
  point position;
  uint32_t formatter;
  uint8_t colour_slot;
  int16_t previous_length{0};
};
std::pair<std::vector<command>, int16_t> text_field(state const &values, text_definition const &definition);
struct bar_definition {
  point position;
  point size;
  uint32_t source;
  int extent;
  int minimum;
  int span;
  uint8_t flags;
  uint8_t shift;
  uint8_t colour_slot;
};
std::vector<command> bar(state const &values, bar_definition const &definition);
std::vector<command> mini_hud(state &values, sine_table const &sines);
std::vector<command> helmet_cue(state const &values, bool wide_strokes = false);
} // namespace flanker::instruments
