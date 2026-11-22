#include "animation.h"
#include <algorithm>
#include <cstdlib>

namespace flanker {

model_animation::model_animation(game_data const &data) : trigonometry{data.trigonometry} {
  auto const raw{data.image.read(0x465918, 64)};
  binary_view const table{raw};
  for(size_t i{0}; i < 8; ++i) {
    first_colours[i] = table.read<uint16_t>(i * 2);
    second_colours[i] = table.read<uint16_t>(16 + i * 2);
  }
  for(size_t i{0}; i < 7; ++i) {
    limits[i] = table.read<int16_t>(48 + i * 2);
  }
}

void model_animation::common(aircraft_appearance &a, shape_pose &pose) const {
  auto &p{pose.parameters};
  p[0] = narrow16(a.flags);
  a.flags &= ~uint16_t{32};
  if(a.actuators.desired & 8) {
    p[0] |= 4;
  }
  for(size_t i : {size_t{0}, size_t{1}, size_t{2}}) {
    p[4 + i] = narrow16(divide(a.actuators.values[i] * 16384, limits[i]));
  }
  // Actuators 3–5 have separate display fields.
  p[9] = narrow16(divide(a.actuators.values[6] * 16384, limits[6]));
  p[10] = narrow16(first_colours.at(a.side));
  p[11] = narrow16(second_colours.at(a.side));
  p[12] = narrow16(a.exhaust + 104);
  if(a.stores.size() > 11) {
    throw format_error{"too many visible aircraft stores"};
  }
  for(size_t i{0}; i < a.stores.size(); ++i) {
    p[18 + i] = a.stores[i];
  }
  pose.count = 28;
}

void model_animation::ai(aircraft_appearance &a, shape_pose &pose, int32_t const tick) const {
  a.actuators.update(tick, limits);
  common(a, pose);
  auto &p{pose.parameters};
  if(a.speed) {
    p[0] |= 16;
  }
  p[0] = narrow16(p[0] | (a.damaged ? 0x102 : 1));
  p[1] = narrow16(a.angular_rates[0] * -8);
  p[2] = narrow16(-a.angular_rates[2] * 32);
  p[3] = narrow16(a.angular_rates[1] * 32);
  p[13] = narrow16(divide(a.actuators.values[5] * 500, limits[5]) + 4000);
  p[16] = narrow16(divide(a.actuators.values[4] * 16384, limits[4]));
  p[14] = a.speed < 91 ? 0 : a.alpha;
  p[15] = a.alpha;
  p[17] = a.mach;
  if(a.alpha) {
    rotate(pose.transform.basis, 2, a.alpha, trigonometry);
  }
}

void model_animation::player(aircraft_appearance &a, shape_pose &pose, player_appearance &input) const {
  common(a, pose);
  auto &p{pose.parameters};
  p[0] = narrow16(p[0] | (input.damaged ? 0x112 : 17));
  for(size_t i{0}; i < 3; ++i) {
    p[1 + i] = narrow16(input.controls[i] * 4);
  }
  p[16] = narrow16(divide(shift_left(input.nozzle, 14), 546));
  p[13] = narrow16(input.rpm);
  p[14] = a.speed < 41 ? 0 : input.indicated_alpha;
  p[15] = a.airborne ? 1024 : a.alpha;
  p[17] = a.mach;
  if(input.cache) {
    if(input.cache_valid) {
      pose.transform.basis = input.cache->basis;
      pose.transform.position = input.cache->position;
    } else {
      input.cache->basis = pose.transform.basis;
      input.cache->position = pose.transform.position;
      input.cache_valid = true;
    }
  }
}

void effect_pose(shape_pose &pose, int16_t const age, std::optional<int16_t> const scale) {
  pose.count = 2;
  pose.parameters[0] = 0;
  pose.parameters[1] = age;
  if(scale) {
    for(auto &column : pose.transform.basis) {
      for(auto &v : column) {
        v = narrow16(v * *scale >> 14);
      }
    }
  }
}

void slew_mount(mount_pose &mount, shape_pose &pose, int32_t const tick, int16_t const yaw, int16_t const pitch, bool const target) {
  int const maximum{std::min(127, static_cast<int>(static_cast<uint16_t>(int64_t{tick} - mount.tick))) * 256};
  auto const turn{[&](int16_t &current, int16_t desired, bool wrap){
    int32_t delta{narrow16(desired - current)};
    if(wrap) {
      delta &= 16383;
      if(delta > 8192) {
        delta -= 16384;
      }
    }
    current = narrow16(current + (narrow16(std::abs(delta)) < maximum ? delta : delta < 0 ? -maximum : maximum));
  }};
  turn(mount.yaw, yaw, true);
  turn(mount.pitch, pitch, false);
  mount.tick = narrow16(tick);
  mount.flags = target ? mount.flags | 1 : mount.flags & ~uint16_t{0x201};
  if(pose.count < 0 || pose.count > 125) {
    throw format_error{"mount parameters exceed model storage"};
  }
  for(auto v : {narrow16(mount.flags), mount.yaw, mount.pitch}) {
    pose.parameters[static_cast<size_t>(pose.count++)] = v;
  }
  mount.flags &= ~uint16_t{0x200};
}

} // namespace flanker
