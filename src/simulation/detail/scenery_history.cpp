#include "scenery_history.h"
#include <set>
#include "simulation/detail/surface_units.h"

namespace flanker::simulation::detail {
namespace {
void append(bytes &out, auto value) {
  using T = decltype(value);
  auto const bits{static_cast<std::make_unsigned_t<T>>(value)};
  for(size_t j{0}; j < sizeof(T); ++j) {
    out.push_back(static_cast<uint8_t>(bits >> (8 * j)));
  }
}
}
uint32_t scenery_history::remember(uint16_t const kind, std::span<uint8_t const> const payload) {
  if((kind != 21 && kind != 22) || payload.size() != 20) {
    throw format_error{"invalid saved scenery record"};
  }
  auto const head{kind == 21 ? 0x465760U : 0x465764U};
  auto const p{e.allocate(24)};
  e.put<uint32_t>(p, e.get<uint32_t>(head));
  std::ranges::copy(payload, e.mutable_bytes(p + 4, 20).begin());
  e.put<uint32_t>(head, p);
  return p;
}
void scenery_history::blast(vector3i const &position, int16_t const power, int16_t const radius, int32_t const tick) {
  bytes payload;
  for(auto v : position) {
    append(payload, v);
  }
  append(payload, power);
  append(payload, radius);
  append(payload, tick);
  remember(21, payload);
}
void scenery_history::crater(int16_t const model, vector3i const &position, int16_t const heading, int32_t const tick) {
  bytes payload;
  append(payload, model);
  for(auto v : position) {
    append(payload, v);
  }
  append(payload, heading);
  append(payload, tick);
  remember(22, payload);
}
void scenery_history::apply_blast(uint32_t const record) {
  auto const position{e.vector<int32_t>(record + 4)};
  auto const radius{e.get<int16_t>(record + 18)};
  auto const power{e.get<int16_t>(record + 16)};
  // 0x4452b0 uses the stored radius directly for cell bounds, then metres*32
  // for individual slots. Preserve that original discrepancy when loading saves.
  int const first_x{narrow16(narrow32(int64_t{position[2]} - radius) >> 17)};
  int const last_x{narrow16(narrow32(int64_t{position[2]} + radius) >> 17)};
  int const first_z{narrow16(narrow32(int64_t{position[0]} - radius) >> 17)};
  int const last_z{narrow16(narrow32(int64_t{position[0]} + radius) >> 17)};
  for(int z{first_z}; z <= last_z; ++z) {
    for(int x{first_x}; x <= last_x; ++x) {
      scenery_cell const key{static_cast<uint16_t>(x), static_cast<uint16_t>(z)};
      auto const table{scenery.lookup(key, 0)};
      if(!table) {
        continue;
      }
      auto const origin{cell_origin(key[0], key[1], 4)};
      auto const capacity{e.get<int16_t>(table + 6)};
      for(int j{0}; j < capacity; ++j) {
        auto const slot{table + 10 + static_cast<uint32_t>(j) * 16};
        auto const model{e.get<int16_t>(slot + 6)};
        if(model <= 0 || model >= 363) {
          continue;
        }
        auto const metadata{0x47e9a8 + static_cast<uint32_t>(model) * 18};
        auto const distance{approximate_distance({narrow32(int64_t{position[0]} - e.get<int16_t>(slot + 2) * 8 - origin[1]), 0, narrow32(int64_t{position[2]} - e.get<int16_t>(slot) * 8 - origin[0])})};
        if(distance >= (radius + e.get<int16_t>(metadata + 4)) * 32 || e.get<int16_t>(slot + 10) < 0) {
          continue;
        }
        auto const health{narrow16(e.get<int16_t>(slot + 10) - power)};
        e.put<int16_t>(slot + 10, health);
        if(health > 0) {
          continue;
        }
        auto const replacement{e.get<int16_t>(metadata + 16)};
        e.put<uint32_t>(slot + 12, 0);
        if(model == replacement) {
          continue;
        }
        e.put<int16_t>(slot + 6, replacement);
        if(!replacement) {
          e.put<int16_t>(table + 4, e.get<int16_t>(table + 4) - 1);
        }
      }
    }
  }
}
void scenery_history::load(mission_record const &record) {
  auto const p{remember(record.kind, record.payload)};
  if(record.kind == 21) {
    apply_blast(p);
  } else {
    scenery.crater(e.get<int16_t>(p + 4), e.vector<int32_t>(p + 6), e.get<int16_t>(p + 18));
  }
}
void scenery_history::restore_surface(std::span<uint8_t const> const descriptor) {
  if(descriptor.size() != 21 || !(descriptor[0] & 128)) {
    throw format_error{"invalid destroyed surface record"};
  }
  auto const saved{e.allocate(25)};
  std::ranges::copy(descriptor, e.mutable_bytes(saved, 21).begin());
  e.put<uint32_t>(saved + 21, e.get<uint32_t>(0x464450));
  e.put<uint32_t>(0x464450, saved);
  bytes adjusted{descriptor.begin(), descriptor.end()};
  adjusted[3] = 255;
  auto const actor{scenery.allocate_actor(191)};
  scenery.construct(actor, binary_view{adjusted}.read<uint16_t>(19), adjusted);
  place_surface(e, actor, adjusted, sine);
  e.put<uint32_t>(actor + 0x87, e.get<uint32_t>(actor + 0x87) & ~0x8000U);
  e.put(actor + 0x83, 0);
  e.update_placement(actor);
}
std::vector<mission_record> scenery_history::records() const {
  std::vector<mission_record> result;
  for(uint16_t const kind : {uint16_t{22}, uint16_t{21}}) {
    auto p{e.get<uint32_t>(kind == 21 ? 0x465760 : 0x465764)};
    std::set<uint32_t> visited;
    while(p) {
      if(!visited.insert(p).second || visited.size() > 1000000) {
        throw format_error{"invalid scenery history list"};
      }
      result.push_back({kind, e.read_bytes(p + 4, 20)});
      p = e.get<uint32_t>(p);
    }
  }
  return result;
}
} // namespace flanker::simulation::detail
