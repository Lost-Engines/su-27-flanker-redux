#include "bomb.h"
#include "simulation/ballistics.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/aircraft.h"

namespace flanker::simulation::detail {

void bomb_actor::release(uint32_t const parent, vector3s const &offset, uint32_t const definition, uint32_t const target) {
  construct_actor(e, a, e.get<uint32_t>(definition + 45), true);
  put<uint32_t>(0xb2, definition);
  put<uint16_t>(0xd6, 16);
  put<uint32_t>(0xd8, 0x01010103);
  put<uint32_t>(0, 0x45e1e8);
  put<uint8_t>(0xa1, 255);
  put<uint8_t>(0x12, e.get<uint8_t>(parent + 0x12));
  put<uint16_t>(0xdc, e.get<uint16_t>(parent + 0x10));
  auto const basis{e.basis(parent + 0x13)};
  e.set_basis(a + 0x13, basis);
  auto position{e.vector<int32_t>(parent + 0x25)};
  for(size_t i{0}; i < 3; ++i) {
    int64_t sum{0};
    for(size_t j{0}; j < 3; ++j) {
      sum += int64_t{basis[j][i]} * offset[j];
    }
    position[i] = narrow32(int64_t{position[i]} + narrow16(narrow32(sum) >> 14));
  }
  e.set_vector(a + 0x25, position);
  put(0x91, e.get(parent + 0x91));
  auto const velocity{e.vector(parent + 0x95)};
  e.set_vector(a + 0x95, velocity);
  put(0xae, velocity[1] * 16384);
  int32_t const horizontal{integer_sqrt(static_cast<uint32_t>(narrow32(int64_t{velocity[0]} * velocity[0] + int64_t{velocity[2]} * velocity[2])))};
  int32_t const speed{shift_left(horizontal, 14)};
  put(0xc2, horizontal);
  put(0xb6, -100);
  put(0xba, 51);
  put<int16_t>(0xa6, 0);
  int32_t drag;
  if(!target) {
    auto motion{velocity};
    for(size_t j{0}; j < 3; ++j) {
      motion[j] = narrow16(motion[j] - (basis[1][j] >> 13));
    }
    e.set_vector(a + 0x95, motion);
    e.set_vector(a + 0xa8, normalise14({basis[0][0], 0, basis[0][2]}).first);
    auto const flags{e.get<uint32_t>(definition + 1)};
    if(flags == 0x221 || flags == 0x224) {
      put(0xb6, -70);
      put(0xba, 102);
      put<int16_t>(0xa6, 1);
      drag = flags == 0x224 ? 40180 : 80360;
    } else {
      drag = 2511;
    }
  } else {
    auto const ticks{predict_bomb(position, velocity, e.get<uint32_t>(definition + 1)).ticks};
    put(0xca, ticks);
    vector3i const delta{narrow32(int64_t{e.get(target + 0x25)} - position[0]), 0, narrow32(int64_t{e.get(target + 0x2d)} - position[2])};
    auto const direction{ai_direction(delta)};
    e.set_vector(a + 0xa8, direction);
    size_t const axis{std::abs(int64_t{delta[0]}) >= std::abs(int64_t{delta[2]}) ? 0U : 2U};
    int32_t const component{direction[axis]};
    int32_t const extent{delta[axis]};
    if(ticks < divide(speed, 2511)) {
      auto const change{narrow32(int64_t{divide(shift_left(extent, 9), ticks)} - (narrow32(int64_t{component} * horizontal) >> 5))};
      drag = narrow32(-int64_t{divide(shift_left(change, 6), ticks)});
    } else if(std::abs(int64_t{extent}) >= 128) {
      auto const projected{narrow32(int64_t{speed} * component >> 14)};
      drag = narrow32(int64_t{projected >> 13} * divide(shift_left(projected, 6), extent >> 3)) >> 11;
    } else {
      drag = 6696;
    }
    drag = divide(int64_t{drag} * 16384, component);
  }
  put(0xbe, drag);
  if(drag > 0) {
    put(0xca, std::max(1, divide(speed, drag)));
  }
  put(0xce, position[0]);
  put(0xd2, position[2]);
  put(0xc6, 0);
  if(parent == e.get<uint32_t>(0x51afdc)) {
    e.reference(0x51afd8, a);
  }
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

int32_t bomb_actor::tick() {
  put(0xc6, int64_t{get(0xc6)} + 1);
  if(get(0x83) < 1 || !(get<uint32_t>(0x87) & 0x8000)) {
    return 1;
  }
  put<int16_t>(0xd6, get<int16_t>(0xd6) - 1);
  auto const definition{get<uint32_t>(0xb2)};
  if(get<int16_t>(0xd6) < 1 && collision()) {
    explosion(definition + 39);
    return 1;
  }
  auto basis{e.basis(a + 0x13)};
  if(get(0x29) <= e.get(definition + 49)) {
    if(e.get(definition + 1) != 0x224) {
      explosion(definition + 39);
      return 1;
    }
    if(get(0x91) < 400) {
      put(0x91, int64_t{get(0x91)} + 4);
    }
    auto velocity{basis[0]};
    for(auto &v : velocity) {
      v = narrow16(v * narrow16(get(0x91)) >> 14);
    }
    e.set_vector(a + 0x95, velocity);
    put<int16_t>(0xa6, 2);
    int32_t const sign{basis[0][1] < -5461 ? 1 : -1};
    for(size_t j{0}; j < 3; ++j) {
      basis[0][j] = narrow16(basis[0][j] + sign * (basis[1][j] >> 4));
    }
    e.set_basis(a + 0x13, orthonormalise14(basis));
    return 0;
  }
  auto const age{get(0xc6)};
  if(age <= get(0xca)) {
    auto const travelled{narrow32(int64_t{narrow32(int64_t{get(0xc2)} * age)} - (narrow32(int64_t{narrow32(int64_t{get(0xbe)} * age) >> 4} * age) >> 11))};
    put<int16_t>(0x95, int64_t{narrow32(int64_t{travelled} * get<int16_t>(0xa8) >> 14)} - get(0x25) + get(0xce));
    put<int16_t>(0x99, int64_t{narrow32(int64_t{travelled} * get<int16_t>(0xac) >> 14)} - get(0x2d) + get(0xd2));
    if(age == get(0xca)) {
      put<int16_t>(0x95, 0);
      put<int16_t>(0x99, 0);
      basis[0] = {0, -16384, 0};
    } else {
      auto const direction{normalise14(e.vector(a + 0x95)).first};
      auto const amount{narrow16(16384 - narrow16(dot14(basis[0], direction)))};
      if(get(0xba) < amount) {
        vector3s delta;
        for(size_t j{0}; j < 3; ++j) {
          delta[j] = narrow16(direction[j] - basis[0][j]);
        }
        delta = normalise14(delta).first;
        for(size_t j{0}; j < 3; ++j) {
          basis[0][j] = narrow16(basis[0][j] + (delta[j] * get<int16_t>(0xba) >> 14));
        }
      } else {
        basis[0] = direction;
      }
    }
    e.set_basis(a + 0x13, orthonormalise14(basis));
  }
  auto const vertical{get<int16_t>(0x97)};
  if(vertical != get(0xb6)) {
    put(0xae, int64_t{get(0xae)} + (vertical < get(0xb6) ? 2511 : -20090));
    put<int16_t>(0x97, get(0xae) >> 14);
  }
  auto const v{e.vector(a + 0x95)};
  put(0x91, approximate_distance({v[0], v[1], v[2]}));
  return 0;
}

void move_projectile(world_state &e, uint32_t const actor, bool const fine) {
  auto const p{actor + (fine ? 0x73U : 0x25U)};
  auto position{e.vector<int32_t>(p)};
  auto const velocity{e.vector(actor + 0x95)};
  for(size_t j{0}; j < 3; ++j) {
    position[j] = narrow32(int64_t{position[j]} + velocity[j]);
  }
  e.set_vector(p, position);
  if(fine) {
    for(auto &v : position) {
      v >>= 3;
    }
    e.set_vector(actor + 0x25, position);
  }
}

} // namespace flanker::simulation::detail
