#include "lighting.h"
#include <algorithm>
#include <cstdlib>
#include "math/attitude.h"

namespace flanker {

lighting_state::lighting_state(game_data const &data) {
  auto const base{data.image.read(0x47e380, retail_palette_bytes)};
  std::copy(base.begin(), base.end(), palette.begin());
}

time_lighting::time_lighting(game_data const &data, palette_source const source) : data{data}, palette{source} {
  if(palette == palette_source::automatic) {
    switch(data.selected_demo()) {
    case demo_edition::dos: palette = palette_source::dos_demo; break;
    case demo_edition::windows: palette = palette_source::windows_demo; break;
    case demo_edition::none: palette = palette_source::retail; break;
    }
  }
  auto const raw{data.image.read(0x463d30, times.size() * 16)};
  binary_view const table{raw};
  for(size_t i{0}; i < times.size(); ++i) {
    auto name{table.string(i * 16 + 4, 12)};
    name.resize(name.find('\0') == std::string::npos ? name.size() : name.find('\0'));
    times[i] = {table.read<int32_t>(i * 16), std::move(name)};
  }
  auto const flags{data.image.read(0x463e60, 160)};
  binary_view const gates{flags};
  for(size_t i{0}; i < 16; ++i) {
    uint16_t const mask{gates.read<uint16_t>(i * 10 + 8)};
    if(!mask) {
      break;
    }
    intervals.push_back({gates.read<int32_t>(i * 10), gates.read<int32_t>(i * 10 + 4), mask});
  }
  auto const panel{data.image.read(0x463284, 16)};
  for(size_t i{0}; i < daylight.size(); ++i) {
    daylight[i] = binary_view{panel}.read<int32_t>(i * 4);
  }
}

int time_lighting::update(lighting_state &s, int32_t time, std::function<void()> refresh_cockpit) const {
  s.refresh_countdown = 8;
  if(time > day_ticks) {
    time -= ((time - 1) / day_ticks) * day_ticks;
  }
  if(time < s.first.tick || s.last.tick <= time) {
    size_t index{1};
    while(index < times.size() && times[index].tick < time) {
      ++index;
    }
    if(index == times.size()) {
      throw format_error{"clock outside original lighting table"};
    }
    for(auto const &[destination, entry] : std::array<std::pair<colour_keyframe *, endpoint const *>, 2>{{{&s.first, &times[index - 1]}, {&s.last, &times[index]}}}) {
      auto const &scene_bank{data.selected_demo() == demo_edition::windows ? data.windows_demo_colours : data.cockpit_resources};
      auto const &light{scene_bank.at(entry->name)};
      auto const &colours{data.cockpit_resources.at(entry->name)};
      if(light.size() != destination->record.size() || colours.size() != light.size()) {
        throw format_error{"invalid time-of-day colour record"};
      }
      // The scene supplies the first ten lighting bytes even with a palette override.
      std::copy_n(light.begin(), 10, destination->record.begin());
      std::copy(colours.begin() + 10, colours.end(), destination->record.begin() + 10);
      destination->tick = entry->tick;
    }
  }
  int32_t const elapsed{(time - s.first.tick) >> 4};
  int32_t const duration{(s.last.tick - s.first.tick) >> 4};
  auto const interpolate{[&]<typename type>(size_t offset){
    int32_t const a{binary_view{s.first.record}.read<type>(offset)};
    int32_t const b{binary_view{s.last.record}.read<type>(offset)};
    return a + divide(narrow32(int64_t{b - a} * elapsed), duration);
  }};
  s.diffuse = narrow16(interpolate.operator()<int16_t>(2));
  s.ambient = narrow16(interpolate.operator()<int16_t>(4));
  int32_t const azimuth{interpolate.operator()<int16_t>(6)};
  int32_t const elevation{std::max(104, interpolate.operator()<int16_t>(8))};
  int32_t const c{sine(elevation + 4096, data.trigonometry)};
  int32_t const sin{sine(elevation, data.trigonometry)};
  s.sun_strength = std::min(16384, (narrow32(int64_t{sin} * sin) & -8193) >> 13);
  s.direction = normalise14({narrow16(c * sine(azimuth + 4096, data.trigonometry) >> 14), narrow16(sin), narrow16(c * sine(azimuth, data.trigonometry) >> 14)}).first;
  if(refresh_cockpit) {
    refresh_cockpit();
  }
  s.palette_countdown = narrow32(int64_t{s.palette_countdown} - 1);
  if(s.palette_countdown > 0) {
    return 0;
  }
  uint16_t flags{0};
  for(auto const &i : intervals) {
    if(i.start <= time && time <= i.end) {
      flags |= i.flags;
    }
  }
  s.palette_countdown = -1;
  uint16_t const changes{static_cast<uint16_t>((flags ^ s.view_flags) & 511)};
  s.view_flags ^= changes;
  if(changes & 64) {
    s.first_glow = flags & 64 ? 30 : 0;
  }
  if(changes & 128) {
    s.second_glow = flags & 128 ? 31 : 0;
  }
  s.night_colour = 0x46500 < time && time < 0x127500 ? 0 : 7;
  if(palette == palette_source::dos_demo || palette == palette_source::windows_demo) {
    auto const &original{palette == palette_source::dos_demo ? data.dos_day_palette : data.windows_display_palette};
    bool const changed{s.palette != original};
    s.palette = original;
    return changed;
  }
  int changed{0};
  for(size_t i{0}; i < 228; ++i) {
    uint8_t const value{static_cast<uint8_t>(interpolate.operator()<uint8_t>(10 + i))};
    if(s.palette[480 + i] != value) {
      s.palette[480 + i] = value;
      ++changed;
    }
  }
  return changed;
}

int32_t time_lighting::panel_brightness(uint32_t time) const {
  uint32_t const second{(time % static_cast<uint32_t>(day_ticks)) >> 4};
  int32_t brightness{8192};
  if(second <= static_cast<uint32_t>(daylight[3])) {
    if(second > static_cast<uint32_t>(daylight[2])) {
      brightness = divide(narrow32((int64_t{second} - daylight[2]) * 8192), daylight[2] - daylight[3]) + 16384;
    } else if(second > static_cast<uint32_t>(daylight[1])) {
      brightness = 16384;
    } else if(second > static_cast<uint32_t>(daylight[0])) {
      brightness = divide(narrow32((int64_t{second} - daylight[0]) * 8192), daylight[1] - daylight[0]) + 8192;
    }
  }
  return brightness & 0x7f00;
}

game_palette tint_palette(game_palette const &palette, int32_t strength, std::array<int32_t, 3> const &colour) {
  game_palette out;
  for(size_t i{0}; i < out.size(); ++i) {
    out[i] = static_cast<uint8_t>(palette[i] - (narrow32(int64_t{palette[i] - colour[i % 3]} * strength) >> 14));
  }
  return out;
}

int32_t palette_effects::filter_load(int32_t const previous, int16_t const load) {
  if(!load) return 0;
  auto const delta{narrow16(int64_t{load} - previous)};
  int const shift{previous < 1 ? (delta < 0 ? 2 : 4) : (delta < 1 ? 3 : 1)};
  return narrow32(int64_t{previous} + (delta >> shift));
}

void palette_effects::frame(lighting_state &lighting, int16_t g_load, int32_t glare,
  std::function<bool()> refresh, std::function<void(game_palette const &)> upload, std::function<void()> special, bool const advance_load) {
  bool changed{false};
  lighting.refresh_countdown = narrow32(int64_t{lighting.refresh_countdown} - 1);
  if(lighting.refresh_countdown < 0 && refresh()) {
    changed = true;
  }
  if(lighting.view_flags & 0x8000) {
    if(!special_active) {
      special_active = true;
      special();
    }
    return;
  }
  if(special_active) {
    special_active = false;
    if(!changed) {
      upload(lighting.palette);
    }
  }
  if(advance_load) filtered_g = filter_load(filtered_g, g_load);
  int16_t amount{0};
  if(filtered_g > 896) {
    amount = filtered_g < 1153 ? narrow16(divide(narrow16(filtered_g - 896) * 16384, 426)) : 9830;
  } else if(filtered_g < -256) {
    amount = filtered_g > -449 ? narrow16(divide(narrow16(filtered_g + 256) * 16384, 320)) : -9830;
  }
  if(changed || previous_g != amount || previous_glare != glare) {
    previous_glare = narrow16(glare);
    previous_g = amount;
    auto palette{lighting.palette};
    if(glare > 0) {
      palette = tint_palette(palette, glare, {255, 255, 0});
    }
    if(amount) {
      palette = tint_palette(palette, std::abs(int{amount}), amount > 0 ? std::array<int32_t, 3>{0, 0, 0} : std::array<int32_t, 3>{255, 0, 0});
    }
    upload(palette);
  }
}

std::array<rgb, 256> display_palette(game_palette const &palette) {
  std::array<rgb, 256> out{};
  for(size_t i{0}; i < out.size(); ++i) {
    out[i] = {palette[i * 3], palette[i * 3 + 1], palette[i * 3 + 2]};
  }
  return out;
}

} // namespace flanker
