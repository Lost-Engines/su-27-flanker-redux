#include "actor_animation.h"
#include "simulation/detail/ai_aircraft.h"
#include "simulation/detail/surface_sensors.h"
#include "simulation/detail/surface_weapons.h"

namespace flanker {
using flanker::simulation::detail::ai_aircraft;
using flanker::simulation::detail::mount_inverse;
using flanker::simulation::detail::surface_sensors;
using flanker::simulation::detail::surface_weapons;
using flanker::simulation::detail::world_state;

uint32_t actor_class(address_space const &e, uint32_t const a) {
  switch(e.get<uint32_t>(a)) {
  case 0x45e238:
  case 0x45e760:
    return 0x3000;
  case 0x45e068:
    return 0x3001;
  case 0x45e858:
    return 0x3002;
  case 0x45e2a8:
    return 0x3003;
  case 0x45e0e8:
    return 0x3005;
  case 0x45e710:
    return 0x3006;
  case 0x45e4b0:
    return 0x3007;
  case 0x45e1e8:
    return 0x3008;
  case 0x45e8c0:
    return 0x3009;
  case 0x45e2f8:
    return 0x300a;
  case 0x45eaa0:
    return 0x300b;
  case 0x45ec58:
    return 0x300d;
  case 0x45e000:
    return 0x300e;
  case 0x45ebb0:
    return 0x300f;
  case 0x45e6c0:
    return 0x3016;
  case 0x45e670:
    return 0x3010;
  case 0x45e910:
    return 0x3011;
  case 0x45e960:
    return 0x3012;
  case 0x45e9b0:
    return 0x3013;
  case 0x45ea50:
    return 0x3014;
  case 0x45ea00:
    return 0x3015;
  case 0x45e808:
    return 0x3017;
  default:
    throw format_error{"unknown scene actor class"};
  }
}

actor_animation::actor_animation(game_data const &data, world_state &state)
  : data{data},
    e{state},
    animation{data} {
  for(uint32_t i{0}; i < angles.size(); ++i) {
    angles[i] = e.get<uint16_t>(0x462658 + i * 2);
  }
}

void actor_animation::aircraft(uint32_t const a, shape_pose &pose, bool const player) {
  aircraft_appearance v;
  v.flags = e.get<uint16_t>(a + 0xf9);
  v.side = e.get<uint8_t>(a + 18);
  v.exhaust = e.get<uint8_t>(a + 0xea);
  v.actuators = {e.get<uint16_t>(a + 0x107), e.get<uint16_t>(a + 0x109), e.get(a + 0x10b), {}};
  for(uint32_t j{0}; j < 7; ++j) {
    v.actuators.values[j] = e.get<int16_t>(a + 0x10f + j * 2);
  }
  v.speed = e.get(a + 0x91);
  v.alpha = e.get<int16_t>(a + 0xeb);
  v.beta = e.get<int16_t>(a + 0xed);
  v.mach = e.get<int16_t>(a + 0xf1);
  v.angular_rates = e.vector(a + 0xf3);
  v.airborne = player && e.get(a + 0x1d8) != 0;
  auto const count{e.get<int16_t>(e.get<uint32_t>(a + 0x125))};
  if(count < 0 || count > 12) {
    throw format_error{"invalid scene aircraft pylon count"};
  }
  for(int j{1}; j < count; ++j) {
    auto const weapon{e.get<uint32_t>(a + 0x12b + static_cast<uint32_t>(j) * 6)};
    v.stores.push_back(weapon ? narrow16(e.get(weapon + 35)) : 0);
  }
  if(player) {
    player_appearance input;
    input.damaged = (e.get(0x463820) & 32768) != 0;
    input.controls = {e.get<int16_t>(0x481b72), e.get<int16_t>(0x481b70), e.get<int16_t>(0x481b74)};
    input.nozzle = e.get(0x463824);
    input.rpm = e.get(0x463c84);
    input.indicated_alpha = e.get<int16_t>(0x481e3b);
    auto const pointer{e.get<uint32_t>(0x4645c8)};
    model_transform cache;
    if(pointer) {
      cache.basis = e.basis(pointer);
      cache.position = e.vector<int32_t>(pointer + 18);
      input.cache = &cache;
      input.cache_valid = e.get(0x4645cc) != 0;
    }
    animation.player(v, pose, input);
    if(pointer) {
      e.set_basis(pointer, cache.basis);
      e.set_vector(pointer + 18, cache.position);
      e.put(0x4645cc, input.cache_valid);
    }
  } else if(e.get<uint32_t>(a) == 0x45e858) {
    v.damaged = (e.get<uint8_t>(a + 0x17c) & 128) != 0;
    animation.ai(v, pose, e.get(0x462b70));
  } else {
    // The mission AI uses 0x449580: body attitude and optional rear gun turret.
    v.damaged = !(e.get<uint32_t>(a + 0x87) & 8);
    auto const basis{pose.transform.basis};
    animation.ai(v, pose, e.get(0x462b70));
    pose.parameters[2] = narrow16(-v.angular_rates[2] * 32 - v.alpha);
    pose.parameters[3] = narrow16(v.angular_rates[1] * 64);
    if((e.get(e.get<uint32_t>(a + 0xfb) + 4) & 64) && e.get<uint16_t>(a + 0x129)) {
      auto const target{e.get<uint32_t>(a + 0x24a)};
      if(!target || target == a || e.get(a + 0x1b4) >= -10531) {
        pose.parameters[26] = 0;
        pose.parameters[27] = 0;
      } else {
        auto const aim{ai_aircraft{e, a, angles}.aim_weapon(e.get<uint32_t>(a + 0x12b), target)};
        auto const v{mount_inverse(e.basis(a + 0x13), aim.first)};
        pose.parameters[26] = narrow16(angle_atan2(v[2], -v[0], angles));
        pose.parameters[27] = narrow16(angle_atan2(-v[1], integer_sqrt(static_cast<uint32_t>(v[0] * v[0]) + static_cast<uint32_t>(v[2] * v[2])), angles));
      }
    }
    pose.transform.basis = basis;
    rotate(pose.transform.basis, 1, v.beta, data.trigonometry);
    rotate(pose.transform.basis, 2, v.alpha, data.trigonometry);
  }
  e.put<uint16_t>(a + 0xf9, v.flags);
  e.put<uint16_t>(a + 0x107, v.actuators.desired);
  e.put<uint16_t>(a + 0x109, v.actuators.changing);
  e.put(a + 0x10b, v.actuators.tick);
  for(uint32_t j{0}; j < 7; ++j) {
    e.put<int16_t>(a + 0x10f + j * 2, v.actuators.values[j]);
  }
}

void actor_animation::slew(uint32_t const p, shape_pose &pose, int16_t const yaw, int16_t const pitch, bool const target) {
  mount_pose mount{e.get<uint16_t>(p), e.get<int16_t>(p + 2), e.get<int16_t>(p + 4), e.get<int16_t>(p + 6)};
  slew_mount(mount, pose, e.get(0x462b70), yaw, pitch, target);
  e.put<uint16_t>(p, mount.flags);
  e.put<int16_t>(p + 2, mount.yaw);
  e.put<int16_t>(p + 4, mount.pitch);
  e.put<int16_t>(p + 6, mount.tick);
}
std::pair<int16_t, int16_t> actor_animation::direction(uint32_t const owner, vector3s const &v) const {
  return {narrow16((angle_atan2(-v[2], v[0], angles) & 16383) + e.get<int16_t>(owner + 0x8d)),
    angle_atan2(v[1], integer_sqrt(static_cast<uint32_t>(v[0] * v[0]) + static_cast<uint32_t>(v[2] * v[2])), angles)};
}
void actor_animation::mount(uint32_t const p, shape_pose &pose) {
  bool const target{e.get<uint32_t>(p + 4) != 0};
  int16_t yaw{0};
  int16_t pitch{455};
  if(target) {
    surface_weapons weapons{e};
    auto const aim{e.get<uint32_t>(p + 52) == 0x457da0 ? weapons.gun_aim(p) : weapons.missile_aim(p)};
    std::tie(yaw, pitch) = direction(e.get<uint32_t>(p), aim.direction);
  }
  slew(p + 8, pose, yaw, pitch, target);
}
void actor_animation::tracker(uint32_t const p, shape_pose &pose) {
  auto const v{surface_sensors{e, angles}.tracking_direction(p)};
  auto const [yaw, pitch]{v ? direction(e.get<uint32_t>(p), *v) : std::pair<int16_t, int16_t>{0, 455}};
  slew(p + 8, pose, yaw, pitch, false);
}
void actor_animation::surface(uint32_t const a, shape_pose &pose, int const kind) {
  if(kind == 1) {
    auto const mounts{e.get(a + 0xdf)};
    auto const trackers{e.get(a + 0xeb)};
    if(mounts < 0 || mounts > 17 || trackers < 0 || trackers > 7) {
      throw format_error{"invalid scene surface mount count"};
    }
    for(int j{0}; j < mounts; ++j) {
      mount(e.get<uint32_t>(a + 0xe3) + static_cast<uint32_t>(j) * 56, pose);
    }
    slew(a + 0xcf, pose, 0, 455, false);
    for(int j{0}; j < trackers; ++j) {
      auto const p{e.get<uint32_t>(a + 0xef) + static_cast<uint32_t>(j) * 204};
      if(e.get(p + 16) > 1) {
        tracker(p, pose);
      }
    }
  } else if(kind == 2) {
    mount(a + 0xcb, pose);
  } else if(kind == 3) {
    auto const count{pose.count};
    mount(a + 0x197, pose);
    auto const flags{pose.parameters[static_cast<size_t>(count)]};
    pose.count = count;
    tracker(a + 0xcb, pose);
    pose.parameters[static_cast<size_t>(count)] = flags;
  } else if(kind == 4 || kind == 7) {
    slew(a + 0xcf, pose, 0, 455, false);
  } else {
    tracker(a + 0xcb, pose);
  }
  auto const append{[&](int16_t v){
    if(pose.count < 0 || pose.count >= 128) {
      throw format_error{"surface pose exceeds parameter storage"};
    }
    pose.parameters[static_cast<size_t>(pose.count++)] = v;
  }};
  append(e.get<int16_t>(0x465938 + e.get<uint8_t>(a + 18) * 2U));
  if(kind == 1) {
    for(int j{0}; j < 3; ++j) {
      append(0);
    }
  }
}

void actor_animation::write(uint32_t const a, shape_pose &pose) {
  switch(actor_class(e, a)) {
  case 0x3003:
    pose.count = 0;
    break;
  case 0x3005:
    aircraft(a, pose, true);
    break;
  case 0x3002:
  case 0x3006:
    aircraft(a, pose, false);
    break;
  case 0x3007:
    pose.count = 2;
    pose.parameters[0] = 0;
    pose.parameters[1] = narrow16(e.get(a + 0xa6));
    break;
  case 0x3008:
    pose.count = 1;
    pose.parameters[0] = e.get<int16_t>(a + 0xa6);
    break;
  case 0x300a:
    surface(a, pose, 1);
    break;
  case 0x3009:
    surface(a, pose, 2);
    break;
  case 0x3012:
    surface(a, pose, 3);
    break;
  case 0x3013:
    surface(a, pose, 4);
    break;
  case 0x3011:
    surface(a, pose, 5);
    break;
  case 0x3014:
    surface(a, pose, 6);
    break;
  case 0x3015:
    surface(a, pose, 7);
    break;
  case 0x300f:
    pose.count = 2;
    pose.parameters[0] = -1;
    pose.parameters[1] = narrow16(e.get(0x462b70) - e.get<int16_t>(a + 0xa2));
    break;
  case 0x3010:
    effect_pose(pose, narrow16(e.get(a + 0xa6)), e.get(a + 0xae) ? std::optional{e.get<int16_t>(a + 0xae)} : std::nullopt);
    break;
  case 0x3016:
    pose.count = 3;
    std::fill_n(pose.parameters.begin(), 3, 0);
    break;
  case 0x3017:
    {
    auto const velocity{e.vector(a + 0x95)};
    auto const basis{e.basis(a + 0x13)};
    vector3s v;
    for(size_t j{0}; j < 3; ++j) {
      v[j] = narrow16(dot14(basis[j], velocity));
    }
    pose.count = 4;
    pose.parameters[0] = e.get<int16_t>(a + 0xa6);
    pose.parameters[1] = narrow16(angle_atan2(-v[1], -v[0], angles) & 16383);
    pose.parameters[2] = narrow16(angle_atan2(v[2], integer_sqrt(static_cast<uint32_t>(v[0] * v[0]) + static_cast<uint32_t>(v[1] * v[1])), angles));
    pose.parameters[3] = narrow16(e.get(a + 0xa9));
    break;
  }
  default:
    break;
  }
}

} // namespace flanker
