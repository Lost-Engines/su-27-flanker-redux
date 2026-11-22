#include "scenery.h"
#include <algorithm>
#include "math/attitude.h"
#include "simulation/detail/actor_reference.h"
#include "simulation/detail/object_contact.h"
#include "simulation/detail/temporary_state.h"

namespace flanker::simulation::detail {
namespace {
scenery_cell actor_cell(world_state const &e, uint32_t a) {
  return {e.get<uint16_t>(a + 0xa4), e.get<uint16_t>(a + 0xa6)};
}
scenery_cell position_cell(vector3i const &p) {
  return {static_cast<uint16_t>(p[2] >> 17), static_cast<uint16_t>(p[0] >> 17)};
}
vector3s local_position(vector3i const &p, scenery_cell key) {
  auto const origin{cell_origin(key[0], key[1], 4)};
  return {narrow16(narrow32(int64_t{p[2]} - origin[0]) >> 3), narrow16(narrow32(int64_t{p[0]} - origin[1]) >> 3), narrow16(p[1] >> 3)};
}
uint32_t slot_address(world_state const &e, uint32_t table, int16_t index) {
  if(!table || index < 0 || index >= e.get<int16_t>(table + 6)) {
    throw format_error{"scenery slot outside table"};
  }
  return table + 10 + static_cast<uint32_t>(index) * 16;
}
} // anonymous namespace

scenery_store::scenery_store(world_state &world, game_data const &data, flight::terrain_queries const &terrain)
  : e{world},
    data{data} {
  allocate_actor = [this](size_t size){return e.allocate(size);};
  lookup = [this](scenery_cell key, int mode){return load_cell(key, mode);};
  grow = [this](uint32_t table, size_t size){
    auto const it{e.blocks.find(table)};
    if(it == e.blocks.end()) {
      throw format_error{"scenery table is not an allocation"};
    }
    auto old{it->second};
    auto const result{e.allocate(size)};
    auto target{e.mutable_bytes(result, size)};
    std::copy_n(old.begin(), std::min(old.size(), size), target.begin());
    e.blocks.erase(table);
    return result;
  };
  height = [&terrain](vector3i const &p){return terrain.height(p);};
}

uint32_t scenery_store::load_cell(scenery_cell const key, int const mode) {
  if(auto const it{cells.find(key)}; it != cells.end()) {
    return it->second;
  }
  auto const tile{data.terrain.find(cell_filename(key[0], key[1], 2))};
  terrain_node const *node{nullptr};
  if(tile != data.terrain.end()) {
    auto const &p{tile->second.cells[(key[1] & 3) * 4 + (key[0] & 3)].placements};
    if(p) {
      if(p->kind != 0x2004) {
        throw format_error{"unexpected scenery placement node"};
      }
      node = &*p;
    }
  }
  if(!node && !mode) {
    return 0;
  }
  std::vector<scenery_placement> placements;
  if(node) {
    auto const detail{e.get<uint32_t>(0x4659c8) & 3};
    e.put<uint32_t>(0x4659c8, detail);
    for(auto p : node->placements) {
      p.model &= 511;
      if(data.registry.contains(p.model) && ((e.get<uint16_t>(0x47e9b2 + p.model * 18) >> 12) & 3) <= detail) {
        placements.push_back(p);
      }
    }
  }
  if(placements.size() > 32759) {
    throw format_error{"too many scenery placements"};
  }
  auto const table{e.allocate(node ? 10 + placements.size() * 16 : 26)};
  e.put<uint32_t>(table, 0x45e0d0);
  e.put<int16_t>(table + 4, static_cast<int64_t>(placements.size()));
  e.put<int16_t>(table + 6, static_cast<int64_t>(placements.size()));
  e.put<int16_t>(table + 8, 0);
  for(size_t i{0}; i < placements.size(); ++i) {
    auto const &p{placements[i]};
    auto const slot{table + 10 + static_cast<uint32_t>(i) * 16};
    e.set_vector(slot, p.position);
    e.put<uint16_t>(slot + 6, p.model);
    e.put<uint16_t>(slot + 8, p.angle);
    e.put<uint16_t>(slot + 10, e.get<uint16_t>(0x47e9b4 + p.model * 18));
    e.put<uint32_t>(slot + 12, 0);
  }
  cells.emplace(key, table);
  return table;
}

void scenery_store::replace_table(uint32_t const old_address, uint32_t const new_address) {
  if(old_address != new_address) {
    for(auto &[key, address] : cells) {
      if(address == old_address) {
        address = new_address;
      }
    }
  }
}

uint32_t scenery_store::add(uint32_t table, int16_t const model, vector3s const &position, int16_t const heading) {
  auto const count{e.get<int16_t>(table + 4)};
  auto const capacity{e.get<int16_t>(table + 6)};
  if(count < 0 || capacity < 0 || capacity > 32759 || model < 0 || model > 511) {
    throw format_error{"invalid scenery table insertion"};
  }
  if(count >= capacity) {
    e.put<int16_t>(table + 6, capacity + 8);
    auto const expanded{grow(table, 10 + static_cast<size_t>(capacity + 8) * 16)};
    replace_table(table, expanded);
    table = expanded;
    for(int32_t i{count}; i < count + 8; ++i) {
      e.put<int16_t>(table + 16 + static_cast<uint32_t>(i) * 16, 0);
      e.put<uint32_t>(table + 22 + static_cast<uint32_t>(i) * 16, 0);
    }
  }
  if(e.get<int16_t>(table + 8) >= e.get<int16_t>(table + 6)) {
    e.put<int16_t>(table + 8, 0);
  }
  for(size_t attempts{0}; ; ++attempts) {
    auto const slot{slot_address(e, table, e.get<int16_t>(table + 8))};
    if(!e.get<int16_t>(slot + 6)) {
      e.set_vector(slot, position);
      e.put<int16_t>(slot + 6, model);
      e.put<int16_t>(slot + 8, heading);
      e.put<uint32_t>(slot + 12, 0);
      e.put<uint16_t>(slot + 10, e.get<uint16_t>(0x47e9b4 + static_cast<uint32_t>(model) * 18));
      e.put<int16_t>(table + 4, count + 1);
      return table;
    }
    if(attempts >= static_cast<size_t>(e.get<int16_t>(table + 6))) {
      throw format_error{"scenery table count disagrees with occupied slots"};
    }
    auto const index{e.get<int16_t>(table + 8) + 1};
    e.put<int16_t>(table + 8, index >= e.get<int16_t>(table + 6) ? 0 : index);
  }
}

void scenery_store::remove_slot(uint32_t const table, int16_t const index) {
  if(index < 0 || index >= e.get<int16_t>(table + 6)) {
    return;
  }
  auto const slot{slot_address(e, table, index)};
  e.put<int16_t>(slot + 6, 0);
  e.put<uint32_t>(slot + 12, 0);
  e.put<int16_t>(table + 4, e.get<int16_t>(table + 4) - 1);
}

void scenery_store::live_count(int const delta) {
  auto p{e.get<uint32_t>(0x465de4)};
  if(!p) {
    p = e.allocate(12);
    e.blocks.insert_or_assign(0x465de4, bytes(4));
    e.put<uint32_t>(0x465de4, p);
  }
  e.put<int16_t>(p + 10, e.get<int16_t>(p + 10) + delta);
}

void scenery_store::detach(uint32_t const actor) {
  auto const index{e.get<int16_t>(actor + 0xa8)};
  if(index >= 0) {
    auto const table{lookup(actor_cell(e, actor), 1)};
    e.put<uint32_t>(slot_address(e, table, index) + 12, 0);
  }
}

void scenery_store::remove(uint32_t const actor) {
  auto const index{e.get<int16_t>(actor + 0xa8)};
  if(index >= 0) {
    remove_slot(lookup(actor_cell(e, actor), 1), index);
    live_count(-1);
    e.put<int16_t>(actor + 0xa8, -1);
  }
}

void scenery_store::update(uint32_t const actor) {
  auto const position{e.vector<int32_t>(actor + 0x25)};
  auto const key{position_cell(position)};
  auto const local{local_position(position, key)};
  uint32_t table{0};
  auto index{e.get<int16_t>(actor + 0xa8)};
  if(index >= 0) {
    auto const old{actor_cell(e, actor)};
    table = lookup(old, 1);
    if(old == key) {
      e.set_vector(slot_address(e, table, index), local);
    } else {
      remove_slot(table, index);
      e.put<int16_t>(actor + 0xa8, -1);
      live_count(-1);
      index = -1;
    }
  }
  if(index < 0) {
    e.put<uint16_t>(actor + 0xa4, key[0]);
    e.put<uint16_t>(actor + 0xa6, key[1]);
    table = lookup(key, 1);
    angle_table angles;
    for(uint32_t j{0}; j < angles.size(); ++j) {
      angles[j] = e.get<uint16_t>(0x462658 + j * 2);
    }
    auto const heading{angle_atan2(-e.get<int16_t>(actor + 0x17), e.get<int16_t>(actor + 0x13), angles) & 16383};
    table = add(table, e.get<int16_t>(actor + 0x7f), local, narrow16(heading));
    index = e.get<int16_t>(table + 8);
    e.put<int16_t>(actor + 0xa8, index);
    e.put<uint32_t>(slot_address(e, table, index) + 12, actor);
    live_count(1);
  }
  auto const slot{slot_address(e, table, index)};
  auto const model{e.get<uint32_t>(actor + 0x7f)};
  e.put<int16_t>(slot + 8, e.get(actor + 0x8d));
  e.put<int16_t>(slot + 6, model);
  e.put<int16_t>(slot + 10, e.get(actor + 0x83));
  auto const h{e.get<int16_t>(0x47e9ae + (model & 511) * 18)};
  e.put<int16_t>(slot + 4, h);
  e.put(actor + 0x29, h * 8);
  auto fine{e.vector<int32_t>(actor + 0x25)};
  for(auto &v : fine) {
    v = shift_left(v, 3);
  }
  e.set_vector(actor + 0x73, fine);
  auto const flags{e.get<uint16_t>(0x47e9b2 + (model & 511) * 18)};
  e.put<uint32_t>(actor + 0x87, ((e.get<uint32_t>(actor + 0x87) ^ flags) & 0xf800) ^ flags);
}

void scenery_store::crater(int16_t const model, vector3i const &position, int16_t const heading) {
  if(model <= 0 || model >= 363) {
    return;
  }
  auto const key{position_cell(position)};
  auto local{local_position(position, key)};
  local[2] = narrow16(e.get<int16_t>(0x47e9ae + static_cast<uint32_t>(model) * 18) + (height(position) >> 3));
  auto const table{lookup(key, 2)};
  add(table, model, local, heading);
}

void scenery_store::construct(uint32_t const actor, uint16_t const model, std::span<uint8_t const> const descriptor) {
  if(descriptor.size() != 21) {
    throw format_error{"invalid scenery descriptor"};
  }
  construct_actor(e, actor, model, false);
  e.put<uint32_t>(actor + 0x87, e.get<uint32_t>(actor + 0x87) | 0x800);
  e.put<uint32_t>(actor, 0x45e068);
  e.put<int16_t>(actor + 0xa2, 0);
  e.put<int16_t>(actor + 0xa8, -1);
  for(uint32_t j{0}; j < descriptor.size(); ++j) {
    e.put<uint8_t>(actor + 0xaa + j, descriptor[j]);
  }
  e.put<uint8_t>(actor + 0x12, descriptor[2]);
  binary_view const d{descriptor};
  vector3i position;
  for(size_t j{0}; j < 3; ++j) {
    position[j] = d.read<int32_t>(4 + j * 4);
  }
  auto basis{identity_basis()};
  rotate(basis, 1, d.read<int16_t>(16), data.trigonometry);
  rotate(basis, 2, 0, data.trigonometry);
  rotate(basis, 0, 0, data.trigonometry);
  e.set_basis(actor + 0x13, basis);
  e.set_basis(actor + 0x31, basis);
  e.set_vector(actor + 0x25, position);
  e.set_vector(actor + 0x43, position);
  basis3i fine;
  for(size_t i{0}; i < 3; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      fine[i][j] = basis[i][j] * 8;
    }
    position[i] = shift_left(position[i], 3);
  }
  e.set_basis(actor + 0x4f, fine);
  e.set_vector(actor + 0x73, position);
}

void scenery_store::begin(uint32_t const it, vector3i const &position, int32_t const radius, int16_t const mask) {
  e.put<int16_t>(it, mask);
  e.put<int16_t>(it + 2, narrow32(int64_t{position[2]} - radius) >> 17);
  e.put<int16_t>(it + 4, narrow32(int64_t{position[2]} + radius) >> 17);
  e.put<int16_t>(it + 6, narrow32(int64_t{position[0]} - radius) >> 17);
  e.put<int16_t>(it + 8, narrow32(int64_t{position[0]} + radius) >> 17);
  e.put(it + 10, position[2]);
  e.put(it + 14, position[0]);
  e.put(it + 18, position[1] >> 3);
  e.put(it + 22, radius >> 3);
  e.put<int16_t>(it + 30, e.get<int16_t>(it + 2));
  e.put<int16_t>(it + 32, e.get<int16_t>(it + 6));
  e.put<int16_t>(it + 34, -1);
}

uint32_t scenery_store::next(uint32_t const it, predicate const &accept) {
  e.put<int16_t>(it + 34, e.get<int16_t>(it + 34) + 1);
  size_t visits{0};
  while(e.get<int16_t>(it + 32) <= e.get<int16_t>(it + 8)) {
    while(e.get<int16_t>(it + 30) <= e.get<int16_t>(it + 4)) {
      if(++visits > 1048576) {
        throw format_error{"scenery query covers too many cells"};
      }
      scenery_cell const key{e.get<uint16_t>(it + 30), e.get<uint16_t>(it + 32)};
      auto const table{lookup(key, 0)};
      if(table) {
        auto const origin{cell_origin(key[0], key[1], 4)};
        auto const local_east{narrow32(int64_t{e.get(it + 10)} - origin[0]) >> 3};
        auto const local_north{narrow32(int64_t{e.get(it + 14)} - origin[1]) >> 3};
        for(; e.get<int16_t>(it + 34) < e.get<int16_t>(table + 6); e.put<int16_t>(it + 34, e.get<int16_t>(it + 34) + 1)) {
          auto const slot{slot_address(e, table, e.get<int16_t>(it + 34))};
          auto const model{e.get<uint16_t>(slot + 6)};
          if(!model) {
            continue;
          }
          int32_t const mask{e.get<int16_t>(it)};
          if(mask && (e.get<uint16_t>(0x47e9b2 + (model & 511) * 18) & mask) != mask) {
            continue;
          }
          /// Native search measures altitude from sea level, not from the placement.
          auto const distance{approximate_distance({narrow32(int64_t{local_east} - e.get<int16_t>(slot)), narrow32(int64_t{local_north} - e.get<int16_t>(slot + 2)), e.get(it + 18)})};
          e.put(it + 36, distance);
          if(distance >= e.get(it + 22)) {
            continue;
          }
          e.put(it + 36, shift_left(distance, 3));
          auto actor{e.get<uint32_t>(slot + 12)};
          vector3i const position{narrow32(int64_t{origin[1]} + e.get<int16_t>(slot + 2) * 8), e.get<int16_t>(slot + 4) * 8, narrow32(int64_t{origin[0]} + e.get<int16_t>(slot) * 8)};
          if(accept) {
            if(actor) {
              e.put<int16_t>(slot + 6, e.get(actor + 0x7f));
              e.put<int16_t>(slot + 10, e.get(actor + 0x83));
            }
            if(!accept(slot, actor ? e.vector<int32_t>(actor + 0x25) : position)) {
              continue;
            }
          }
          if(actor) {
            return actor;
          }
          bytes descriptor(21);
          descriptor[0] = 12;
          descriptor[3] = 255;
          auto const put{[&](size_t offset, uint32_t value, size_t size){
            for(size_t j{0}; j < size; ++j) {
              descriptor[offset + j] = static_cast<uint8_t>(value >> (j * 8));
            }
          }};
          for(size_t j{0}; j < 3; ++j) {
            put(4 + j * 4, static_cast<uint32_t>(position[j]), 4);
          }
          auto const heading{e.get<int16_t>(slot + 8)};
          put(16, static_cast<uint16_t>(heading), 2);
          put(19, e.get<uint16_t>(slot + 6), 2);
          actor = allocate_actor(191);
          construct(actor, e.get<uint16_t>(slot + 6), descriptor);
          live_count(1);
          e.put<uint32_t>(slot + 12, actor);
          e.set_vector(actor + 0x25, position);
          e.put<uint32_t>(actor + 0x87, e.get<uint32_t>(actor + 0x87) | 0x8000);
          e.put(actor + 0x83, e.get<int16_t>(slot + 10));
          e.put(actor + 0x8d, heading);
          auto basis{e.basis(actor + 0x13)};
          rotate(basis, 1, narrow16(-heading), data.trigonometry);
          if(e.get(0x4643f8) < 0x35314d46) {
            rotate(basis, 1, narrow16(-heading), data.trigonometry);
          }
          e.set_basis(actor + 0x13, basis);
          e.put<uint16_t>(actor + 0xa4, key[0]);
          e.put<uint16_t>(actor + 0xa6, key[1]);
          e.put<int16_t>(actor + 0xa8, e.get<int16_t>(it + 34));
          return actor;
        }
      }
      e.put<int16_t>(it + 34, 0);
      if(e.get<int16_t>(it + 30) == 32767) {
        throw format_error{"scenery query wraps east boundary"};
      }
      e.put<int16_t>(it + 30, e.get<int16_t>(it + 30) + 1);
    }
    e.put<int16_t>(it + 34, 0);
    if(e.get<int16_t>(it + 32) == 32767) {
      throw format_error{"scenery query wraps north boundary"};
    }
    e.put<int16_t>(it + 32, e.get<int16_t>(it + 32) + 1);
    e.put<int16_t>(it + 30, e.get<int16_t>(it + 2));
  }
  return 0;
}

void scenery_store::select_target(uint32_t const output, vector3i const &position, int32_t radius, uint16_t const include, uint16_t const exclude) {
  auto const it{e.allocate_temporary(44)};
  auto const temporary{it + 40};
  e.put<uint32_t>(it + 26, 0);
  e.put<uint32_t>(temporary, 0);
  begin(it, {position[0], 0, position[2]}, radius, narrow16(include & 0xf7ff));
  try {
    e.reference(output, 0);
    for(;;) {
      auto const actor{next(it)};
      e.reference(temporary, actor);
      if(!actor) {
        break;
      }
      auto const distance{e.get(it + 36)};
      if(distance >= radius || ((include & 0x800) && e.get<int16_t>(actor + 0xa2))) {
        continue;
      }
      if(exclude && (e.get<uint16_t>(0x47e9b2 + e.get<uint32_t>(actor + 0x7f) * 18) & exclude)) {
        continue;
      }
      radius = distance;
      e.reference(output, actor);
    }
  } catch(...) {
    e.reference(temporary, 0);
    e.blocks.erase(it);
    throw;
  }
  e.blocks.erase(it);
}

bool scenery_store::contact_candidate(uint32_t const actor, uint32_t const slot, vector3i const &position, int32_t const distance,
  int32_t const own_radius, bool const skip, vector3s const &direction, int32_t &interval) const {
  auto const model{e.get<uint16_t>(slot + 6) & 511U};
  if(skip && (e.get<uint16_t>(0x47e9b2 + model * 18) & 0x2000)) {
    return false;
  }
  auto const combined{narrow32(int64_t{e.get<int16_t>(0x47e9ac + model * 18)} + own_radius)};
  auto const metres{distance >> 5};
  if(metres > combined) {
    vector3s delta;
    auto const from{e.vector<int32_t>(actor + 0x25)};
    for(size_t j{0}; j < 3; ++j) {
      delta[j] = narrow16(narrow32(int64_t{position[j]} - from[j]) >> 5);
    }
    auto const along{dot14(delta, direction)};
    if(along <= 0 || narrow32(int64_t{metres} - (metres >> 4) - combined - along) > 0) {
      return false;
    }
  }
  auto const gap{shift_left(narrow32(int64_t{metres} - combined), 5)};
  auto const speed{e.get(actor + 0x91)};
  if(gap > speed) {
    interval = std::min(interval, divide(gap, speed));
    return false;
  }
  return true;
}

int32_t scenery_store::contact(uint32_t const actor, int32_t const radius, bool const skip) {
  temporary_state storage{e, 44};
  auto const it{storage.address()};
  actor_reference held{e, e.allocate_temporary(4)};
  e.put<uint32_t>(it + 26, 0);
  begin(it, e.vector<int32_t>(actor + 0x25), radius, 0);
  auto const own_radius{actor == 0x481d50 ? e.get<int16_t>(0x47e9ac + (e.get<uint32_t>(actor + 0x7f) & 511) * 18) : 0};
  auto const direction{normalise14(e.vector(actor + 0x95)).first};
  int32_t interval{8};
  auto const accept{[&](uint32_t slot, vector3i const &position){
    return contact_candidate(actor, slot, position, e.get(it + 36), own_radius, skip, direction, interval);
  }};
  for(;;) {
    auto const other{next(it, accept)};
    held.reset(other);
    if(!other) {
      break;
    }
    interval = std::min(interval, oriented_contact(e, actor, other));
    if(!interval) {
      break;
    }
  }
  return interval;
}

} // namespace flanker::simulation::detail
