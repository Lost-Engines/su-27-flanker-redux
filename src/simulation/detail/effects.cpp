#include "effects.h"
#include "render/trails.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/aircraft.h"

namespace flanker::simulation::detail {
namespace {

basis3s facing(vector3s forward) {
  vector3s up{0, 16384, 0};
  if(!forward[0] && !forward[2]) {
    if(!forward[1]) {
      forward[0] = 16384;
    } else {
      up[0] = 16384;
    }
  }
  return {forward, up, {0, 0, 16384}};
}

void sync_effect(world_state &e, uint32_t a) {
  auto const basis{e.basis(a + 0x13)};
  auto const position{e.vector<int32_t>(a + 0x25)};
  basis3i fine;
  for(size_t i{0}; i < 3; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      fine[i][j] = basis[i][j] * 8;
    }
  }
  e.set_basis(a + 0x4f, fine);
  auto precise{position};
  for(auto &v : precise) {
    v = shift_left(v, 3);
  }
  e.set_vector(a + 0x73, precise);
  e.set_basis(a + 0x31, basis);
  e.set_vector(a + 0x43, position);
}

int16_t length(vector3s const &v) {
  uint32_t square{0};
  for(auto x : v) {
    square += static_cast<uint32_t>(x * x);
  }
  return narrow16(integer_sqrt(square));
}

} // anonymous namespace

void advance_fragment_velocity(vector3i &velocity_q14, int32_t const drag) {
  velocity_q14[1] = narrow32(int64_t{velocity_q14[1]} - 20090);
  for(auto &v : velocity_q14) {
    v = narrow32(int64_t{v} - (int64_t{v} * drag >> 14));
  }
}

void shape_effect::initialise(effect_request const &v) {
  construct_actor(e, a, static_cast<uint32_t>(v.model), true);
  e.put<uint32_t>(a, 0x45e670);
  e.put(a + 0xa6, 0);
  e.put(a + 0xaa, v.duration);
  e.set_vector(a + 0x25, v.position);
  if(v.motion == effect_motion::stationary) {
    e.put(a + 0xae, v.scale);
    e.put(a + 0xb2, -1);
    e.put(a + 0x91, 0);
    e.set_vector(a + 0x95, vector3s{});
    e.set_basis(a + 0x13, identity_basis());
  } else {
    e.put(a + 0xae, v.motion == effect_motion::directed ? 0 : v.scale);
    e.put(a + 0xb2, v.drag >> 4);
    auto velocity{v.velocity};
    auto basis{facing(velocity)};
    if(v.motion == effect_motion::directed) {
      e.put(a + 0x91, v.speed);
      for(size_t i{0}; i < 3; ++i) {
        velocity[i] = narrow16(basis[0][i] * narrow16(v.speed) >> 14);
      }
    } else {
      if(!v.scale) {
        e.put<uint8_t>(a + 0xa1, 255);
        if(e.get<uint32_t>(0x4643f8) != 0x30314d46) {
          auto const flags{e.get<uint32_t>(a + 0x87)};
          if(flags & 2) {
            if(!narrow16(random(3))) {
              e.put<uint32_t>(a + 0x87, flags & ~2U);
            }
          } else if(flags & 1) {
            if(!narrow16(random(2))) {
              e.put<uint32_t>(a + 0x87, flags & ~1U);
            }
          }
        }
      }
      e.put(a + 0x91, length(velocity));
    }
    e.set_vector(a + 0x95, velocity);
    for(uint32_t i{0}; i < 3; ++i) {
      e.put(a + 0xb6 + i * 4, velocity[i] * 16384);
    }
    e.set_basis(a + 0x13, orthonormalise14(basis));
  }
  sync_effect(e, a);
}

int32_t shape_effect::tick() {
  auto const age{narrow32(int64_t{e.get(a + 0xa6)} + 1)};
  e.put(a + 0xa6, age);
  if(age > e.get(a + 0xaa)) {
    return 1;
  }
  if(age == 80) {
    e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) & ~1U);
  }
  if(age == 96) {
    e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) & ~2U);
  }
  if(!e.get(a + 0x91)) {
    return 0;
  }
  if(e.get(a + 0x29) < 1) {
    e.set_vector(a + 0x95, vector3s{});
    e.put(a + 0x91, 0);
    e.put(a + 0x29, 0);
    return (e.get(a + 0x87) & 256) >> 8;
  }
  auto const drag{e.get(a + 0xb2)};
  if(drag < 0) {
    return 0;
  }
  auto accumulator{e.vector<int32_t>(a + 0xb6)};
  advance_fragment_velocity(accumulator, drag);
  e.set_vector(a + 0xb6, accumulator);
  vector3s velocity;
  for(size_t i{0}; i < 3; ++i) {
    velocity[i] = narrow16(accumulator[i] >> 14);
  }
  e.set_vector(a + 0x95, velocity);
  if(!(age & 3)) {
    auto basis{e.basis(a + 0x13)};
    basis[0] = ai_shorten(accumulator).first;
    e.set_basis(a + 0x13, orthonormalise14(basis));
    e.put(a + 0x91, length(velocity));
  }
  return 0;
}

void shape_effect::render_state(uint32_t const state) const {
  e.put<uint16_t>(state + 0x28, 2);
  e.put<uint16_t>(state + 0x2a, 0);
  e.put<int16_t>(state + 0x2c, e.get(a + 0xa6));
  if(e.get(a + 0xae)) {
    auto const scale{e.get<int16_t>(a + 0xae)};
    for(uint32_t offset{10}; offset < 28; offset += 2) {
      e.put<int16_t>(state + offset, e.get<int16_t>(state + offset) * scale >> 14);
    }
  }
}

void blast_actor::initialise(uint32_t const parent, int16_t const radius) {
  construct_actor(e, a, 0, false);
  e.put<uint32_t>(a + 0xa2, 0);
  e.put<int16_t>(a + 0xa6, radius >> 2);
  e.put(a + 0xa8, 0);
  e.put<uint32_t>(a, 0x45ec58);
  e.reference(a + 0xa2, parent);
  e.put(a + 0x87, 0x2000);
}

void blast_actor::initialise(vector3i const &position, int16_t const radius, int32_t const age) {
  initialise(0, radius);
  e.put(a + 0xa8, age);
  e.set_vector(a + 0x25, position);
  e.set_vector(a + 0x43, position);
  for(uint32_t i{0}; i < 3; ++i) {
    e.put(a + 0x73 + i * 4, int64_t{position[i]} * 8);
  }
}

int32_t blast_actor::tick() {
  e.put(a + 0xa8, int64_t{e.get(a + 0xa8)} + 1);
  auto const parent{e.get<uint32_t>(a + 0xa2)};
  return parent ? !(e.get<uint32_t>(parent + 0x87) & 0x8000) : e.get(a + 0xa8) >= 4800;
}

void trail_actor::initialise(uint32_t const parent, uint8_t const colour, uint8_t const width, int32_t const extent, uint8_t const flags, std::optional<vector3s> const offset) {
  construct_actor(e, a, 0, false);
  put<uint32_t>(0, 0x45e000);
  put<uint8_t>(0xa2, offset ? flags | 4 : flags & ~4);
  put<uint8_t>(0xa3, width);
  put<uint8_t>(0xa4, colour);
  put(0xb3, extent);
  put<uint32_t>(0xb7, 0);
  e.reference(a + 0xb7, parent);
  if(offset) {
    auto p{*offset};
    for(auto &v : p) {
      v = narrow16(v >> 3);
    }
    e.set_vector(a + 0xa5, p);
  }
  put<int16_t>(0xbb, trail_history_size(e.dos_demo()) - 1);
  put<int16_t>(0xbd, trail_history_size(e.dos_demo()) - 1);
  put<uint32_t>(0x87, 0xa000);
  put(0xab, 65534);
  put(0xaf, 0);
  if((get<uint8_t>(0xa2) & 1) && e.get<uint32_t>(parent) != 0x45e4b0) {
    put<uint8_t>(0xa2, get<uint8_t>(0xa2) & ~1);
  }
  e.set_basis(a + 0x13, identity_basis());
  e.set_vector(a + 0x25, vector3i{});
  rebase();
}

void trail_actor::rebase() {
  auto const parent{get<uint32_t>(0xb7)};
  if(!parent) {
    throw format_error{"cannot rebase detached trail"};
  }
  auto origin{e.vector<int32_t>(parent + 0x25)};
  auto const forward{e.vector(parent + 0x13)};
  auto const old{e.vector<int32_t>(a + 0x25)};
  for(size_t i{0}; i < 3; ++i) {
    origin[i] = narrow32(int64_t{origin[i]} + forward[i] * 8);
  }
  auto const first{get<int16_t>(0xbb)};
  auto const end{get<int16_t>(0xbd)};
  int const count{trail_history_size(e.dos_demo())};
  if(first < 0 || first >= count || end < 0 || end >= count) {
    throw format_error{"trail history index outside ring"};
  }
  for(int32_t index{first}; index < end; ++index) {
    auto const p{a + 0xbf + static_cast<uint32_t>(index) * 6};
    auto v{e.vector(p)};
    for(size_t j{0}; j < 3; ++j) {
      v[j] = narrow16(v[j] + (narrow32(int64_t{old[j]} - origin[j]) >> 3));
    }
    e.set_vector(p, v);
  }
  e.set_vector(a + 0x25, origin);
  auto precise{origin};
  for(auto &v : precise) {
    v = shift_left(v, 3);
  }
  e.set_vector(a + 0x73, precise);
  e.set_basis(a + 0x31, e.basis(a + 0x13));
  e.set_vector(a + 0x43, origin);
}

int32_t trail_actor::tick() {
  auto const parent{get<uint32_t>(0xb7)};
  if(!parent || !(e.get<uint32_t>(parent + 0x87) & 0x8000)) {
    put(0xaf, int64_t{get(0xaf)} + 1);
    return get<uint32_t>(0xaf) > 239;
  }
  // September increments a word at 0x268dc. The initial 0xfffe counts
  // through zero and the motor trail subsequently reaches its 112-tick limit.
  int64_t const next{int64_t{get(0xab)} + 1};
  int64_t const active{e.dos_demo() ? static_cast<uint16_t>(next) : next};
  if((get<uint8_t>(0xa2) & 1) && e.get<uint32_t>(parent) == 0x45e4b0) {
    if(e.get<int16_t>(e.get<uint32_t>(parent + 0xca) + 4) < (e.dos_demo() ? 0 : 1)) {
      if(get(0xab) == 65534) {
        rebase();
        return 0;
      }
      e.reference(a + 0xb7, 0);
      put(0xab, active);
      return 0;
    }
    if(get(0xab) == 112) {
      e.reference(a + 0xb7, 0);
      put(0xab, active);
      return 0;
    }
  }
  put(0xab, active);
  int const last_slot{trail_history_size(e.dos_demo()) - 1};
  if(!(get(0xab) & 3)) {
    if(!get<int16_t>(0xbb)) {
      rebase();
      put<int16_t>(0xbb, last_slot);
    } else {
      put<int16_t>(0xbb, get<int16_t>(0xbb) - 1);
    }
    if(get<int16_t>(0xbb) == get<int16_t>(0xbd)) {
      auto const end{get<int16_t>(0xbd) - 1};
      put<int16_t>(0xbd, end < 0 ? last_slot : end);
    }
  }
  auto const index{get<int16_t>(0xbb)};
  if(index < 0 || index > last_slot) {
    throw format_error{"trail history index outside ring"};
  }
  auto const p{a + 0xbf + static_cast<uint32_t>(index) * 6};
  auto const delta{ai_difference(e.vector<int32_t>(parent + 0x25), e.vector<int32_t>(a + 0x25))};
  vector3s point;
  for(size_t i{0}; i < 3; ++i) {
    point[i] = narrow16(delta[i] >> 3);
  }
  e.set_vector(p, point);
  if(get<uint8_t>(0xa2) & 4) {
    auto const offset{e.vector(a + 0xa5)};
    auto const velocity{e.vector(parent + 0x95)};
    auto const basis{e.basis(parent + 0x13)};
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += int64_t{basis[j][i]} * offset[j];
      }
      point[i] = narrow16(point[i] + (velocity[i] >> 3) + narrow16(narrow32(sum) >> 14));
    }
    e.set_vector(p, point);
    auto const speed{e.get(parent + 0x91)};
    if(speed < 10 || (!e.dos_demo() && speed > 660)) {
      e.reference(a + 0xb7, 0);
      for(auto address : {0x4621a0U, 0x4621a4U}) {
        if(e.get<uint32_t>(address) == a) {
          e.put<uint32_t>(address, 0);
        }
      }
    }
  }
  return 0;
}

} // namespace flanker::simulation::detail
