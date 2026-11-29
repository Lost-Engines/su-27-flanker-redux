#include "surface_sensors.h"
#include <algorithm>
#include "simulation/detail/ai_vectors.h"
#include "simulation/sensor_math.h"

namespace flanker::simulation::detail {

int surface_sensors::channels(uint32_t const p) const {
  auto const n{e.get(p + 16)};
  if(n < 0 || n > 6) {
    throw format_error{"surface tracker channel count outside record"};
  }
  return n;
}
void surface_sensors::event(uint32_t const owner, uint32_t const target, int16_t const code, int16_t const value) {
  notify({owner ? e.get<int16_t>(owner + 0x10) : int16_t{0}, e.get<int16_t>(target + 0x10), code, value});
}
void surface_sensors::visibility_cache(uint32_t const p) {
  e.put<int16_t>(p, 510);
  e.put<int16_t>(p + 2, 0);
  e.put<int16_t>(p + 4, 0);
  e.put<int16_t>(p + 6, e.get(0x462b70));
}
int32_t surface_sensors::radar(uint32_t const target, vector3s const &direction, int32_t const range, bool const ignore_ecm) const {
  return radar_range(e, target, direction, range, ignore_ecm);
}
bool surface_sensors::detect(uint32_t const d, uint32_t const owner, uint32_t const target, vector3s &direction,
  int32_t &distance, bool const acquisition, bool const height_gate, bool const ignore_ecm) const {
  auto const geometry{ai_unit(ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(owner + 0x25)))};
  direction = geometry.first;
  distance = geometry.second;
  int32_t maximum{e.get(d + (acquisition ? 6 : 22))};
  int32_t minimum{e.get(d + (acquisition ? 10 : 26))};
  auto const flags{e.get<uint16_t>(d)};
  if(flags & 16) {
    maximum = radar(target, direction, maximum, ignore_ecm);
  } else if(flags & 32) {
    maximum = (e.get<uint8_t>(target + 0x8c) & 63) * 384000;
    if(!maximum) {
      maximum = 256000;
    }
  } else {
    throw format_error{"surface sensor has no range mode"};
  }
  auto const altitude{e.get(target + 0x29)};
  auto const speed{e.get(target + 0x91)};
  // October compares the unscaled height to 125 at 0x43ce7f.
  bool const october{e.showcase == demo_edition::windows};
  if(altitude < (october ? 125 : 32000)) {
    maximum = std::min(maximum, shift_left(narrow32(int64_t{altitude} + 2500), 7));
  }
  if(distance > maximum || distance < minimum || speed < e.get(d + 34) || ((acquisition || october) && speed > e.get(d + 30))) {
    return false;
  }
  auto minimum_altitude{e.get(d + 18)};
  if(distance < 65536) {
    minimum_altitude = narrow32(int64_t{minimum_altitude} * (distance >> 8)) >> 8;
  }
  if(altitude < minimum_altitude || !line_of_sight(owner, target)) {
    return false;
  }
  return !height_gate || (direction[1] <= e.get(d + 50) && altitude <= e.get(d + 14));
}
void surface_sensors::initialise_search(uint32_t const p, uint32_t const d, uint32_t const owner) {
  e.put<uint32_t>(p + 16, d);
  e.put<uint32_t>(p, owner);
  visibility_cache(p + 4);
  e.put(p + 12, e.get(0x4643f8) == 0x30314d46 ? 0 : int64_t{random(80) & 65535} + e.get(d + 38));
}
bool surface_sensors::search(uint32_t const p, uint32_t const output, uint32_t const count) {
  auto const previous{e.get(p + 12)};
  e.put(p + 12, int64_t{previous} - 1);
  if(previous > 0) {
    return false;
  }
  auto const owner{e.get<uint32_t>(p)};
  auto const d{e.get<uint32_t>(p + 16)};
  auto const country{e.get<uint32_t>(0x468fd0 + (e.get<uint8_t>(owner + 0x12) & 7U) * 4)};
  auto const flags{e.get<uint16_t>(d)};
  vector3s last_direction{};
  int32_t last_distance{0};
  e.put(count, 0);
  std::vector<std::array<int32_t, 3>> accepted;
  std::vector<int32_t> scores;
  auto cursor{e.get<uint32_t>(0x482450)};
  size_t guard{0};
  while(auto const target = e.next_actor(cursor, 0x1000)) {
    if(++guard > 65536) {
      throw format_error{"cyclic surface sensor actor list"};
    }
    auto const target_flags{e.get<uint32_t>(target + 0x87)};
    if((target_flags & 10) != 10) {
      continue;
    }
    bool const same{e.get<uint8_t>(target + 0x12) == e.get<uint8_t>(owner + 0x12)};
    if(same && !(flags & 1024)) {
      continue;
    }
    vector3s direction;
    int32_t distance;
    if(!detect(d, owner, target, direction, distance)) {
      continue;
    }
    if((flags & 16) && distance < (e.get(d + 6) >> 1) && !same) {
      event(owner, target, 3, flags & 15);
    }
    auto const delta{narrow32(int64_t{distance} - last_distance)};
    if(delta > -12800 && delta < 12800 && dot14(last_direction, direction) >= 16381) {
      continue;
    }
    last_direction = direction;
    last_distance = distance;
    if(flags & 1024) {
      auto const identified{distance < 4800000 && (target_flags & 0x10000) ? 1 + static_cast<int>(same) : 0};
      report_shared_contact(e, angles, country, target, static_cast<uint16_t>(identified | 8), record_contact);
      continue;
    }
    if(distance < radar(target, direction, e.get(d + 22), false)) {
      auto const display{narrow16(distance >> 8)};
      accepted.push_back({narrow32(target), display, e.get(target + 0x29) >> 8});
      scores.push_back(narrow32(int64_t{divide(narrow32(int64_t{narrow16(dot14(e.vector(target + 0x95), direction))} * display), 2048)} + display));
    }
    if(accepted.size() >= 20) {
      break;
    }
  }
  size_t best{0};
  int32_t score{32767};
  for(size_t j{0}; j < scores.size(); ++j) {
    if(scores[j] < score) {
      score = scores[j];
      best = j;
    }
  }
  if(best) {
    std::swap(accepted[0], accepted[best]);
  }
  for(uint32_t j{0}; j < accepted.size(); ++j) {
    e.set_vector(output + j * 12, accepted[j]);
  }
  e.put(count, static_cast<int64_t>(accepted.size()));
  e.put(p + 12, e.get(d + 38));
  return true;
}
void surface_sensors::channel(uint32_t const p, uint32_t const target, int32_t const active, int32_t const mount, int32_t const timer, int32_t const phase) {
  e.put(p + 16, mount);
  e.put(p + 26, timer);
  e.put<int16_t>(p + 20, 0);
  e.put(p + 22, phase);
  e.reference(p + 8, target);
  auto const missile{e.get<uint32_t>(p + 12)};
  e.put(p + 4, active);
  if(missile) {
    event(0, missile, 2, 0);
  }
  e.reference(p + 12, 0);
  e.put(p, 0);
}
void surface_sensors::initialise_tracker(uint32_t const p, uint32_t const d, uint32_t const owner) {
  e.put<uint32_t>(p, owner);
  e.put<uint32_t>(p + 200, d);
  e.put(p + 4, 0);
  visibility_cache(p + 8);
  e.put(p + 16, e.get(d + 2));
  for(int j{0}; j < channels(p); ++j) {
    channel(p + 20 + static_cast<uint32_t>(j) * 30, 0);
  }
}
int surface_sensors::free_channel(uint32_t const p) const {
  for(int j{0}; j < channels(p); ++j) {
    if(!e.get<uint32_t>(p + 28 + static_cast<uint32_t>(j) * 30)) {
      return j + 1;
    }
  }
  return 0;
}
int surface_sensors::first_channel(uint32_t const p) const {
  for(int j{0}; j < channels(p); ++j) {
    if(e.get<uint32_t>(p + 28 + static_cast<uint32_t>(j) * 30)) {
      return j + 1;
    }
  }
  return 0;
}
std::optional<vector3s> surface_sensors::tracking_direction(uint32_t const p) const {
  auto const first{first_channel(p)};
  if(!first) {
    return {};
  }
  auto const origin{e.vector<int32_t>(e.get<uint32_t>(p) + 0x25)};
  auto const direction{ai_unit(ai_difference(e.vector<int32_t>(e.get<uint32_t>(p + 28 + static_cast<uint32_t>(first - 1) * 30) + 0x25), origin)).first};
  vector3i combined{direction[0], direction[1], direction[2]};
  for(int j{first}; j < channels(p); ++j) {
    auto const target{e.get<uint32_t>(p + 28 + static_cast<uint32_t>(j) * 30)};
    if(!target) {
      continue;
    }
    auto const other{ai_unit(ai_difference(e.vector<int32_t>(target + 0x25), origin)).first};
    if(dot14(direction, other) > 8192) {
      auto const shift{(e.get<uint32_t>(target + 0x87) & 8) ? 1 : 2};
      // The original adds the first direction again, rather than the other target's direction.
      for(size_t axis{0}; axis < 3; ++axis) {
        combined[axis] = narrow32(int64_t{combined[axis]} + (direction[axis] >> shift));
      }
    }
  }
  return ai_unit(combined).first;
}
bool surface_sensors::tracking_tick(uint32_t const p) {
  e.put(p + 4, int64_t{e.get(p + 4)} - 1);
  if(e.get(p + 4) > 0) {
    return false;
  }
  auto const direction{tracking_direction(p)};
  if(direction) {
    auto const owner{e.get<uint32_t>(p)};
    auto const d{e.get<uint32_t>(p + 200)};
    auto const flags{e.get<uint16_t>(d)};
    if((e.get<uint32_t>(0x481dd7) & 32768) && e.get<uint8_t>(owner + 0x12) != e.get<uint8_t>(0x481d62) && (flags & 16)) {
      auto const [v, distance]{ai_unit(ai_difference(e.vector<int32_t>(0x481d75), e.vector<int32_t>(owner + 0x25)))};
      if(distance < (e.get(d + 6) >> 1) && dot14(v, *direction) > 16374) {
        event(owner, 0x481d50, 4, flags & 15);
      }
    }
    for(int j{0}; j < channels(p); ++j) {
      auto const slot{p + 20 + static_cast<uint32_t>(j) * 30};
      auto const target{e.get<uint32_t>(slot + 8)};
      if(!target) {
        continue;
      }
      if(e.get<uint32_t>(target + 0x87) & 8) {
        vector3s v;
        int32_t distance;
        bool const visible{detect(d, owner, target, v, distance, false, false, true)};
        e.put(slot, visible && dot14(v, *direction) >= e.get(d + 46) ? e.get(d + 42) : int64_t{e.get(slot)} - 32);
        auto const missile{e.get<uint32_t>(slot + 12)};
        if(missile && e.get(missile + 0x83) < 0) {
          e.reference(slot + 12, 0);
        }
        if(e.get(slot) > 0) {
          if(flags & 16) {
            event(owner, target, 1, flags & 15);
          }
          continue;
        }
      }
      e.put(slot + 4, 0);
    }
  }
  e.put(p + 4, 32);
  return true;
}
bool surface_sensors::acquire(uint32_t const p, uint32_t const target) {
  auto const free{free_channel(p)};
  auto const direction{tracking_direction(p)};
  auto const owner{e.get<uint32_t>(p)};
  auto const d{e.get<uint32_t>(p + 200)};
  bool accepted{!direction};
  if(direction) {
    vector3s v;
    int32_t distance;
    if(free) {
      bool const visible{detect(d, owner, target, v, distance, false, true, false)};
      accepted = visible && dot14(v, *direction) > e.get(d + 46);
    } else {
      v = ai_unit(ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(owner + 0x25))).first;
    }
    for(int j{0}; j < channels(p); ++j) {
      auto const other{e.get<uint32_t>(p + 28 + static_cast<uint32_t>(j) * 30)};
      if(!other) {
        continue;
      }
      auto const other_direction{ai_unit(ai_difference(e.vector<int32_t>(other + 0x25), e.vector<int32_t>(owner + 0x25))).first};
      if(dot14(other_direction, v) > 16374) {
        accepted = false;
        event(owner, target, 4, e.get<uint16_t>(d) & 15);
      }
    }
  }
  if(accepted) {
    if(!free) {
      throw format_error{"surface acquisition has no free channel"};
    }
    channel(p + 20 + static_cast<uint32_t>(free - 1) * 30, target, 1);
  }
  return accepted;
}

} // namespace flanker::simulation::detail
