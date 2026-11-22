#include "surface_weapons.h"
#include <algorithm>
#include <cstdlib>
#include "simulation/ballistics.h"
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation::detail {

vector3s mount_transform(basis3s const &basis, vector3s const &v) {
  vector3s result;
  for(size_t i{0}; i < 3; ++i) {
    int64_t sum{0};
    for(size_t j{0}; j < 3; ++j) {
      sum += int64_t{basis[j][i]} * v[j];
    }
    result[i] = narrow16(narrow32(sum) >> 14);
  }
  return result;
}
vector3s mount_inverse(basis3s const &basis, vector3s const &v) {
  return {narrow16(dot14(basis[0], v)), narrow16(dot14(basis[1], v)), narrow16(dot14(basis[2], v))};
}
void surface_weapons::assign(uint32_t const p, uint32_t const target) {
  e.reference(p + 4, target);
  e.put(p + 24, 24);
  e.put(p + 48, 0);
  e.put(p + 20, 0);
}
void surface_weapons::initialise(uint32_t const p, uint32_t const layout, uint32_t const owner) {
  e.put<uint32_t>(p, owner);
  e.put<uint32_t>(p + 44, layout);
  e.put<int16_t>(p + 8, 510);
  e.put<int16_t>(p + 10, 0);
  e.put<int16_t>(p + 12, 0);
  e.put<int16_t>(p + 14, e.get(0x462b70));
  auto const d{e.get<uint32_t>(layout)};
  e.put(p + 28, 0);
  e.put(p + 16, e.get(d + 8));
  assign(p, 0);
  e.put<uint32_t>(p + 52, (e.get<uint32_t>(d) & 1) ? 0x457da0 : 0x457a60);
}
bool surface_weapons::available(uint32_t const p) const {
  return e.get(p + 16) != 0 && !e.get<uint32_t>(p + 4);
}
surface_aim surface_weapons::gun_aim(uint32_t const p) const {
  auto const owner{e.get<uint32_t>(p)};
  auto const target{e.get<uint32_t>(p + 4)};
  auto const layout{e.get<uint32_t>(p + 44)};
  auto const d{e.get<uint32_t>(layout)};
  auto const weapon{e.get<uint32_t>(d + 4)};
  auto const basis{e.basis(owner + 0x13)};
  auto const offset{mount_transform(basis, e.vector(layout + 4))};
  auto position{e.vector<int32_t>(owner + 0x25)};
  for(size_t j{0}; j < 3; ++j) {
    position[j] = narrow32(int64_t{position[j]} + offset[j]);
  }
  auto [direction, ticks]{gun_lead(position, e.vector(owner + 0x95), e.vector<int32_t>(target + 0x25), e.vector(target + 0x95), (e.get<uint32_t>(target + 0x87) & 0x10000) ? e.vector(target + 0xf3) : vector3s{}, e.get<uint32_t>(target + 0x87), e.get<int16_t>(weapon + 47))};
  if(direction[1] < 0) {
    direction[1] = 0;
    return {0, direction, position};
  }
  if(direction[1] >= e.get(d + 16)) {
    direction[1] = narrow16(e.get(d + 16));
    return {0, direction, position};
  }
  auto sector{e.get<int16_t>(layout + 10)};
  if(!sector) {
    auto const side{e.get<int16_t>(layout + 12)};
    if(side) {
      auto const local{mount_transform(basis, direction)};
      if((side < 0 && local[2] < 0) || (side > 0 && local[2] > 0)) {
        return {0, direction, position};
      }
    }
  } else {
    auto forward{basis[0]};
    if(sector < 0) {
      sector = narrow16(-sector);
      for(auto &v : forward) {
        v = narrow16(-v);
      }
    }
    vector3i delta;
    for(size_t j{0}; j < 3; ++j) {
      delta[j] = narrow16(direction[j] - forward[j]);
    }
    if(narrow16(approximate_distance(delta)) < sector) {
      return {0, direction, position};
    }
  }
  return {ticks + 3, direction, position};
}
surface_aim surface_weapons::missile_aim(uint32_t const p) const {
  auto const owner{e.get<uint32_t>(p)};
  auto const target{e.get<uint32_t>(p + 4)};
  auto const layout{e.get<uint32_t>(p + 44)};
  auto const d{e.get<uint32_t>(layout)};
  auto const basis{e.basis(owner + 0x13)};
  auto const offset{mount_transform(basis, e.vector(layout + 4))};
  auto delta{ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(owner + 0x25))};
  auto const lead{narrow16(e.get(p + 32) >> 13)};
  for(size_t j{0}; j < 3; ++j) {
    delta[j] = narrow32(int64_t{delta[j]} - offset[j]);
    if(j != 1) {
      delta[j] = narrow32(int64_t{delta[j]} + e.get<int16_t>(target + 0x95 + static_cast<uint32_t>(j) * 2) * lead);
    }
  }
  auto direction{ai_direction(delta)};
  auto const low{e.get(d + 20)};
  auto const high{e.get(d + 16)};
  if(direction[1] <= low) {
    direction[1] = narrow16(low);
  } else if(direction[1] >= high) {
    direction[1] = narrow16(high);
  }
  auto sector{e.get<int16_t>(layout + 10)};
  if(!sector) {
    auto const side{e.get<int16_t>(layout + 12)};
    if(side) {
      auto local{mount_transform(basis, direction)};
      if((side < 0 && local[2] < 0) || (side > 0 && local[2] > 0)) {
        local[2] = 0;
        direction = mount_inverse(basis, local);
      }
    }
  } else {
    auto forward{basis[0]};
    if(sector < 0) {
      sector = narrow16(-sector);
      for(auto &v : forward) {
        v = narrow16(-v);
      }
    }
    auto const horizontal{normalise14({direction[0], 0, direction[2]}).first};
    vector3s difference;
    uint32_t square{0};
    for(size_t j{0}; j < 3; ++j) {
      difference[j] = narrow16(horizontal[j] - forward[j]);
      square += static_cast<uint32_t>(difference[j] * difference[j]);
    }
    auto const length{narrow16(integer_sqrt(square))};
    if(length < sector) {
      difference = length ? normalise14(difference).first : basis[2];
      direction[0] = narrow16(forward[0] + (difference[0] * sector >> 14));
      direction[2] = narrow16(forward[2] + (difference[2] * sector >> 14));
    }
  }
  return {lead, normalise14(direction).first, {}};
}
void surface_weapons::reload(uint32_t const p, bool const owner_exists) {
  if(owner_exists) {
    e.put(p + 16, e.get(e.get<uint32_t>(e.get<uint32_t>(p + 44)) + 8));
    e.put<uint16_t>(p + 8, 510);
  }
}
int32_t surface_weapons::missile_fire(uint32_t const p, uint32_t const result, uint32_t const cooldown, uint32_t const option) {
  if((e.get(0x462b70) & 15) || e.get(p + 24) >= 0 || e.get(cooldown) > 0) {
    return 0;
  }
  auto aim{missile_aim(p)};
  auto const target{e.get<uint32_t>(p + 4)};
  auto const owner{e.get<uint32_t>(p)};
  if(!aim.ticks || !(e.get<uint32_t>(target + 0x87) & 8)) {
    return 0;
  }
  auto const layout{e.get<uint32_t>(p + 44)};
  auto const d{e.get<uint32_t>(layout)};
  auto const weapon{e.get<uint32_t>(d + 4)};
  auto const aspect{narrow16(std::abs(int64_t{16384} - (e.get(p + 40) >> 1)))};
  auto maximum{e.get<int16_t>(weapon + 45)};
  if(maximum >= 1875) {
    maximum = narrow16((divide(maximum, 3) * aspect >> 13) & ~1);
  } else {
    maximum = narrow16(maximum - (narrow32(int64_t{e.get(p + 36)} * aspect) >> 14));
  }
  auto const display{narrow16(e.get(p + 32) >> 8)};
  if(display <= e.get<int16_t>(weapon + 47) || display >= maximum) {
    return 0;
  }
  auto const flight{divide(e.get(p + 32), narrow32(int64_t{e.get<int16_t>(weapon + 53)} - e.get(p + 36)))};
  e.put(p + 24, flight);
  if(flight <= 112) {
    e.put(p + 24, 80);
  } else if(flight < narrow32(int64_t{e.get(p + 40) >> 6} + divide(e.get(p + 32), 3000)) && narrow16((e.get(target + 0x29) >> 6) + 80) < flight) {
    e.put(p + 24, 0);
    return 0;
  }
  if(e.get<uint8_t>(weapon + 68) & 4) {
    aim.direction = {0, 16384, 0};
  }
  vector3s displacement;
  for(size_t j{0}; j < 3; ++j) {
    displacement[j] = narrow16(aim.direction[j] * e.get<int16_t>(d + 28) >> 14);
  }
  auto offset{mount_inverse(e.basis(owner + 0x13), displacement)};
  auto const muzzle{e.vector(layout + 4)};
  for(size_t j{0}; j < 3; ++j) {
    offset[j] = narrow16(offset[j] + muzzle[j]);
  }
  auto const delay{narrow32(int64_t{e.get(p + 24)} + (e.get<int16_t>(weapon + 53) >> 5) + e.get(owner + 0xc7))};
  e.put(p + 24, std::max(delay, e.get(d + 12)));
  auto const ammunition{e.get(p + 16)};
  e.put<uint16_t>(p + 8, e.get<uint16_t>(p + 8) ^ ((1U << (static_cast<uint32_t>(ammunition) & 31)) & 65535));
  e.put(p + 16, int64_t{ammunition} - 1);
  if(e.get(p + 16) < 1) {
    schedule_reload(e.get<int16_t>(owner + 0x10), p, e.get(d + 24));
  }
  surface_shot request;
  request.missile = true;
  request.owner = owner;
  request.target = target;
  request.weapon = weapon;
  request.option = option;
  request.offset = offset;
  request.direction = aim.direction;
  auto const missile{projectile(request)};
  e.put<uint32_t>(result, missile);
  register_actor(missile);
  register_actor(trail(missile, 15, 0, 0, 3));
  e.put(cooldown, 16);
  return e.get(p + 24);
}
int32_t surface_weapons::gun_fire(uint32_t const p, uint32_t const result) {
  if(e.get(p + 24) >= 0) {
    return 0;
  }
  auto aim{gun_aim(p)};
  if(!aim.ticks) {
    return 0;
  }
  auto const layout{e.get<uint32_t>(p + 44)};
  auto const d{e.get<uint32_t>(layout)};
  auto const weapon{e.get<uint32_t>(d + 4)};
  auto const owner{e.get<uint32_t>(p)};
  e.put(p + 24, e.get<uint8_t>(weapon + 29));
  if((e.get(p + 32) >> 8) >= e.get<int16_t>(weapon + 49)) {
    e.put(p + 20, 0);
    return 0;
  }
  for(size_t j{0}; j < 3; ++j) {
    aim.position[j] = narrow32(int64_t{aim.position[j]} + narrow16(aim.direction[j] * e.get<int16_t>(d + 28) >> 14));
  }
  auto const shot{e.get(p + 20)};
  aim.direction[1] = narrow16(aim.direction[1] + (shot % 5) * 4 - 8);
  surface_shot request;
  request.owner = owner;
  request.weapon = weapon;
  request.direction = aim.direction;
  request.position = aim.position;
  request.lifetime = aim.ticks;
  auto const shell{projectile(request)};
  e.put<uint32_t>(result, shell);
  register_actor(shell);
  e.put<uint8_t>(p + 9, e.get<uint8_t>(p + 9) | 2);
  e.put(p + 20, int64_t{shot} + 1);
  if(e.get(p + 20) >= 16) {
    e.put(p + 16, int64_t{e.get(p + 16)} - e.get(p + 20));
    if(e.get(p + 16) < 1) {
      schedule_reload(e.get<int16_t>(owner + 0x10), p, e.get(d + 24));
    }
    e.put(p + 20, 0);
    e.put(p + 24, int64_t{e.get(owner + 0xc7)} + e.get(d + 12));
    return e.get(p + 24);
  }
  return 0;
}
int32_t surface_weapons::update(uint32_t const p, uint32_t const result, uint32_t const cooldown, uint32_t const option) {
  auto const target{e.get<uint32_t>(p + 4)};
  auto const owner{e.get<uint32_t>(p)};
  auto const [direction, distance]{ai_unit(ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(owner + 0x25)))};
  e.put(p + 32, distance);
  e.put(p + 36, dot14(e.vector(target + 0x95), direction));
  e.put(p + 40, dot14(direction, e.vector(target + 0x13)));
  e.put(p + 24, int64_t{e.get(p + 24)} - 1);
  auto const function{e.get<uint32_t>(p + 52)};
  if(function == 0x457da0) {
    return gun_fire(p, result);
  }
  if(function == 0x457a60) {
    return missile_fire(p, result, cooldown, option);
  }
  throw format_error{"unknown surface firing routine"};
}

} // namespace flanker::simulation::detail
