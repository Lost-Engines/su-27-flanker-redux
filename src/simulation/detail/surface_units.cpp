#include "surface_units.h"
#include <algorithm>
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/temporary_state.h"

namespace flanker::simulation::detail {

void place_surface(world_state &e, uint32_t const a, std::span<uint8_t const> const descriptor, sine_table const &sine) {
  if(descriptor.size() != 21) {
    throw format_error{"invalid surface placement descriptor"};
  }
  binary_view const d{descriptor};
  auto basis{identity_basis()};
  rotate(basis, 1, d.read<uint16_t>(16), sine);
  e.set_basis(a + 0x13, basis);
  vector3i position;
  for(uint32_t j{0}; j < 3; ++j) {
    position[j] = d.read<int32_t>(4 + j * 4);
  }
  e.set_vector(a + 0x25, position);
  e.put(a + 0x8d, d.read<int16_t>(16));
  auto const model{e.get<uint32_t>(a + 0x7f) & 511};
  e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | (e.get<uint16_t>(0x47e9b2 + model * 18) & 0x8fff) | 0x8800);
  e.put(a + 0x83, e.get<uint16_t>(0x47e9b4 + model * 18));
  e.put<uint8_t>(a + 0x12, descriptor[2]);
  basis3i fine;
  for(size_t j{0}; j < 3; ++j) {
    for(size_t k{0}; k < 3; ++k) {
      fine[j][k] = basis[j][k] * 8;
    }
  }
  e.set_basis(a + 0x4f, fine);
  e.set_basis(a + 0x31, basis);
  e.set_vector(a + 0x43, position);
  for(auto &v : position) {
    v = shift_left(v, 3);
  }
  e.set_vector(a + 0x73, position);
}
void construct_surface_base(world_state &e, scenery_store &scenery, uint32_t const a, uint32_t const definition, int32_t const skill, std::span<uint8_t const> const descriptor) {
  scenery.construct(a, e.get<uint16_t>(definition), descriptor);
  e.put<uint32_t>(a + 0xbf, definition);
  e.put(a + 0xc3, skill);
  e.put<uint32_t>(a, 0x45e2a8);
  e.put<uint8_t>(a + 0xa1, 255);
  e.put(a + 0xc7, shift_left(skill, 5));
}
int surface_unit::mounts() const {
  auto const n{e.get(a + 0xdf)};
  if(n < 0 || n > 17) {
    throw format_error{"surface mount count outside definition"};
  }
  return n;
}
int surface_unit::trackers() const {
  auto const n{e.get(a + 0xeb)};
  if(n < 0 || n > 7) {
    throw format_error{"surface tracker count outside definition"};
  }
  return n;
}
uint32_t surface_unit::mount(int const index) const {
  if(index < 0 || index >= mounts()) {
    throw format_error{"surface mount outside array"};
  }
  return e.get<uint32_t>(a + 0xe3) + static_cast<uint32_t>(index) * 56;
}
uint32_t surface_unit::tracker(int const index) const {
  if(index < 0 || index >= trackers()) {
    throw format_error{"surface tracker outside array"};
  }
  return e.get<uint32_t>(a + 0xef) + static_cast<uint32_t>(index) * 204;
}
int surface_unit::mounts() const {
  auto const n{e.get(a + 0xdf)};
  if(n < 0 || n > 17) { throw format_error{"surface mount count outside definition"}; }
  return n;
}
int surface_unit::trackers() const {
  auto const n{e.get(a + 0xeb)};
  if(n < 0 || n > 7) { throw format_error{"surface tracker count outside definition"}; }
  return n;
}
uint32_t surface_unit::mount(int const index) const {
  if(index < 0 || index >= mounts()) { throw format_error{"surface mount outside array"}; }
  return e.get<uint32_t>(a + 0xe3) + static_cast<uint32_t>(index) * 56;
}
uint32_t surface_unit::tracker(int const index) const {
  if(index < 0 || index >= trackers()) { throw format_error{"surface tracker outside array"}; }
  return e.get<uint32_t>(a + 0xef) + static_cast<uint32_t>(index) * 204;
}
void surface_unit::initialise(uint32_t const d, std::span<uint8_t const> const descriptor) {
  // Unlike the separate battery components, this constructor passes skill zero.
  construct_surface_base(e, scenery, a, d, 0, descriptor);
  e.put<uint32_t>(a, 0x45e2f8);
  sensors.initialise_search(a + 0xcb, e.get<uint32_t>(d + 20), a);
  e.put(a + 0xdf, e.get<uint16_t>(d + 24));
  auto const mount_bytes{static_cast<size_t>(mounts()) * 56};
  auto const mount_array{e.allocate(std::max(size_t{1}, mount_bytes))};
  e.put<uint32_t>(a + 0xe3, mount_array);
  auto storage{e.mutable_bytes(mount_array, mount_bytes)};
  std::fill(storage.begin(), storage.end(), 0);
  for(int j{0}; j < mounts(); ++j) {
    weapons.initialise(mount(j), e.get<uint32_t>(d + 26) + static_cast<uint32_t>(j) * 18, a);
  }
  e.put(a + 0xe7, 0);
  e.put(a + 0xeb, e.get<uint16_t>(d + 30));
  auto const tracker_bytes{static_cast<size_t>(trackers()) * 204};
  auto const tracker_array{e.allocate(std::max(size_t{1}, tracker_bytes))};
  e.put<uint32_t>(a + 0xef, tracker_array);
  storage = e.mutable_bytes(tracker_array, tracker_bytes);
  std::fill(storage.begin(), storage.end(), 0);
  for(int j{0}; j < trackers(); ++j) {
    sensors.initialise_tracker(tracker(j), e.get<uint32_t>(e.get<uint32_t>(d + 32) + static_cast<uint32_t>(j) * 4), a);
  }
  place_surface(e, a, descriptor, sine);
  e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x2000);
}
void surface_unit::begin_channels() {
  e.put(a + 0xf3, 0);
  e.put(a + 0xf7, -1);
}
void surface_unit::begin_channels() {
  e.put(a + 0xf3, 0);
  e.put(a + 0xf7, -1);
}
uint32_t surface_unit::next_channel() {
  e.put(a + 0xf7, int64_t{e.get(a + 0xf7)} + 1);
  while(e.get(a + 0xf3) < trackers()) {
    auto const t{tracker(e.get(a + 0xf3))};
    auto const n{e.get(t + 16)};
    if(n < 0 || n > 6) {
      throw format_error{"invalid surface channel count"};
    }
    while(e.get(a + 0xf7) < n) {
      auto const index{e.get(a + 0xf7)};
      if(index < 0) {
        throw format_error{"negative surface channel index"};
      }
      auto const slot{t + 20 + static_cast<uint32_t>(index) * 30};
      if(e.get<uint32_t>(slot + 8)) {
        return slot;
      }
      e.put(a + 0xf7, index + 1);
    }
    e.put(a + 0xf7, 0);
    e.put(a + 0xf3, int64_t{e.get(a + 0xf3)} + 1);
  }
  return 0;
}
uint32_t surface_unit::current_tracker() const {
  return e.get(a + 0xf3) < trackers() ? tracker(e.get(a + 0xf3)) : 0;
}
void surface_unit::scan_and_assign() {
  temporary_state scratch{e, 244};
  auto const output{scratch.address()};
  auto const count{output + 240};
  e.put(count, 0);
  if(!sensors.search(a + 0xcb, output, count) || !e.get(count)) {
    return;
  }
  begin_channels();
  while(auto const slot = next_channel()) {
    if(e.get(slot + 26) < 0) {
      auto const index{e.get(slot + 16)};
      if(index >= 0 && (e.get<int16_t>(slot + 20) == e.get<int16_t>(a + 0x10) || e.get(0x4643f8) < 0x32314d46)) {
        weapons.assign(mount(index), 0);
      }
      sensors.channel(slot, 0);
    } else {
      for(int j{0}; j < e.get(count); ++j) {
        auto const entry{output + static_cast<uint32_t>(j) * 12};
        if(e.get<uint32_t>(entry) == e.get<uint32_t>(slot + 8)) {
          e.put<uint32_t>(entry, 0);
        }
      }
    }
  }
  for(int j{0}; j < e.get(count); ++j) {
    auto const entry{output + static_cast<uint32_t>(j) * 12};
    auto const target{e.get<uint32_t>(entry)};
    if(!target || (sensors.random(static_cast<uint16_t>(e.get<uint32_t>(a + 0xc3) + 1)) & 65535)) {
      continue;
    }
    auto const distance_class{e.get(entry + 4) >> 7};
    int const n{trackers()};
    int selected{n};
    int index{0};
    while(index < n) {
      auto const t{tracker(index)};
      if(sensors.free_channel(t)) {
        selected = index;
        if((e.get(e.get<uint32_t>(t + 200) + 54) & ~1) > distance_class) {
          break;
        }
      }
      ++index;
    }
    if(index == n) {
      if(selected == n || e.get<uint32_t>(tracker(selected) + 200) != e.get<uint32_t>(tracker(n - 1) + 200) || narrow32(int64_t{e.get(e.get<uint32_t>(tracker(n - 1) + 200) + 54)} * 2) <= distance_class) {
        selected = n;
      }
    }
    if(selected < n) {
      sensors.acquire(tracker(selected), target);
    }
  }
}
int surface_unit::choose_mount(uint32_t const slot, uint32_t const tracking) const {
  auto delta{ai_difference(e.vector<int32_t>(e.get<uint32_t>(slot + 8) + 0x25), e.vector<int32_t>(a + 0x25))};
  auto const distance_class{narrow16(approximate_distance(delta) >> 15)}; auto const tracking_definition{e.get<uint32_t>(tracking + 200)};
  auto const layout{[&](int j){ return e.get<uint32_t>(mount(j) + 44); }};
  auto const eligible{[&](int j){ return weapons.available(mount(j)) && e.get<uint32_t>(layout(j) + 14) == tracking_definition; }};
  auto const priority{[&](int j){ return e.get(e.get<uint32_t>(layout(j))); }};
  int const n{mounts()}; int index{0}; while(index < n && !(eligible(index) && (priority(index) & ~1) > distance_class)) { ++index; }
  int first{-1};
  if(index == n) {
    --index;
    while(index >= 0) {
      if(eligible(index)) {
        auto const rank{priority(index)};
        if(distance_class < narrow32(int64_t{rank} * 2)) {
          first = index;
          while(first >= 0 && priority(first) == rank) {
            --first;
          }
          ++first;
          ++index;
        }
        break;
      }
      --index;
    }
  } else {
    first = index;
    while(index < n && priority(index) == priority(first)) {
      ++index;
    }
  }
  if(first < 0) {
    return -1;
  }
  int32_t nearest{3200000};
  int selected{-1};
  for(int j{first}; j < index; ++j) {
    if(eligible(j)) {
      auto const offset{mount_transform(e.basis(a + 0x13), e.vector(layout(j) + 4))};
      // Successive mount offsets accumulate in the original comparison vector.
      for(size_t k{0}; k < 3; ++k) {
        delta[k] = narrow32(int64_t{delta[k]} - offset[k]);
      }
      auto const length{approximate_distance(delta)};
      if(length < nearest) {
        nearest = length;
        selected = j;
      }
    }
  }
  return selected;
}
int32_t surface_unit::tick() {
  if(e.get(a + 0x83) < 1) {
    return 0;
  }
  scan_and_assign();
  for(int j{0}; j < trackers(); ++j) {
    sensors.tracking_tick(tracker(j));
  }
  begin_channels();
  if(e.get(a + 0xe7) >= 0) {
    e.put(a + 0xe7, int64_t{e.get(a + 0xe7)} - 1);
  }
  temporary_state scratch{e, 4};
  auto const result{scratch.address()};
  e.put<uint32_t>(result, 0);
  while(auto const slot = next_channel()) {
    auto index{e.get(slot + 16)};
    if(!e.get(slot + 4)) {
      if(index >= 0 && (e.get<int16_t>(slot + 20) == e.get<int16_t>(a + 0x10) || e.get(0x4643f8) < 0x35314d46)) {
        weapons.assign(mount(index), 0);
      }
      sensors.channel(slot, 0);
      continue;
    }
    if(e.get(0x4643f8) > 0x32314d46 && index >= 0 && e.get<int16_t>(slot + 20) != e.get<int16_t>(a + 0x10)) {
      continue;
    }
    auto const phase{e.get(slot + 22)};
    if(phase == 0) {
      e.put(slot + 26, 0); index = choose_mount(slot, current_tracker());
      if(index < 0) { sensors.channel(slot, 0); } else { e.put(slot + 16, index); e.put<int16_t>(slot + 20, e.get<int16_t>(a + 0x10)); weapons.assign(mount(index), e.get<uint32_t>(slot + 8)); e.put(slot + 22, 1); }
    } else if(phase == 1) {
      auto const delay{weapons.update(mount(index), result, a + 0xe7, 0)};
      if(delay) { e.put(slot + 22, 2); e.put(slot + 26, delay); e.reference(slot + 12, e.get<uint32_t>(result)); } else { e.put(slot + 26, int64_t{e.get(slot + 26)} + 1); if(e.get(slot + 26) > 160) { e.put(slot + 22, 3); e.put(slot + 26, 0); } }
    } else if(phase == 2 || phase == 3) { e.put(slot + 26, int64_t{e.get(slot + 26)} - 1); }
  }
  return 0;
}

} // namespace flanker::simulation::detail
