#include <format>
#include "mission_runtime_state.h"
#include "network/remote_aircraft.h"
#include "simulation/detail/ballistic_actor.h"
#include "simulation/detail/bomb.h"
#include "simulation/detail/effects.h"
#include "simulation/detail/missile.h"
#include "simulation/detail/temporary_state.h"

namespace flanker::simulation {
using flanker::simulation::detail::actor_event;
using flanker::simulation::detail::ballistic_actor;
using flanker::simulation::detail::blast_actor;
using flanker::simulation::detail::bomb_actor;
using flanker::simulation::detail::effect_request;
using flanker::simulation::detail::ejection_actor;
using flanker::simulation::detail::missile_actor;
using flanker::simulation::detail::move_projectile;
using flanker::simulation::detail::projectile_kind;
using flanker::simulation::detail::projectile_request;
using flanker::simulation::detail::remember_area_damage;
using flanker::simulation::detail::shape_effect;
using flanker::simulation::detail::surface_battery;
using flanker::simulation::detail::surface_shot;
using flanker::simulation::detail::surface_unit;
using flanker::simulation::detail::temporary_state;
using flanker::simulation::detail::trail_actor;

void mission_runtime::implementation::connect_combat() {
  deployment.projectile = [this](auto const &v){return make_projectile(v);};
  deployment.effect = [this](auto const &v){return make_effect(v);};
  deployment.trail = [this](uint32_t a, uint8_t c, uint8_t w, int32_t length, uint8_t flags){make_trail(a, c, w, length, flags);};
  surface_weapons.projectile = [this](auto const &v){return make_surface_shot(v);};
  surface_weapons.trail = [this](uint32_t a, uint8_t c, uint8_t w, int32_t length, uint8_t flags){return make_trail(a, c, w, length, flags, false);};
  surface_weapons.register_actor = [this](uint32_t a){e.register_actor(a);};
  surface_weapons.schedule_reload = [this](int16_t id, uint32_t mount, int32_t delay){
    auto const task{make_task(0x45ecc8, 18, static_cast<uint32_t>(delay))};
    e.put<int16_t>(task + 12, id);
    e.put<uint32_t>(task + 14, mount);
  };
  damage.notify = sensors.notify;
  damage.aircraft_destroy = [this](uint16_t id, uint32_t delay){
    auto const p{make_task(0x45e620, 15, delay)};
    e.put<uint16_t>(p + 12, id);
    e.put<uint8_t>(p + 14, 0);
  };
  damage.scenery_destroy = [this](uint32_t a, uint8_t phase, uint32_t delay){
    auto const p{make_task(0x45e610, 17, delay)};
    e.put<uint32_t>(p + 12, a);
    e.put<uint8_t>(p + 16, phase);
  };
  damage.record_area = [this](auto const &p, int16_t radius, int16_t power, int16_t kind, uint16_t source){
    remember_area_damage(e, p, radius, power, kind, source);
    record(runtime_event::kind::blast, {p[0], p[1], p[2], power, radius, kind, source});
  };
  explosions.effect = [this](auto const &v){make_effect(v);};
  explosions.random = surface_sensors.random;
  explosions.sound = sensors.sound;
  explosions.crater = [this](int16_t model, auto const &p, int16_t h){scenery.crater(model, p, h);};
  explosions.record_crater = [this](int16_t model, auto const &p, int16_t h, int32_t tick){
    history.crater(model, p, h, tick);
    record(runtime_event::kind::crater, {model, p[0], p[1], p[2], h, tick});
  };
  explosions.record_blast = [this](auto const &p, int16_t power, int16_t radius, int32_t tick){
    history.blast(p, power, radius, tick);
    record(runtime_event::kind::blast, {p[0], p[1], p[2], power, radius, tick});
  };
  explosions.direct_damage = [this](uint32_t a, int16_t power, int16_t source){damage.direct(a, power, static_cast<uint16_t>(source));};
  explosions.area_damage = [this](auto const &p, int16_t power, int16_t radius, int16_t kind, int16_t source){
    if(!e.dos_demo()) {
      damage.area(p, power, radius, kind, static_cast<uint16_t>(source));
      return;
    }
    // 0x14ca5 copies the blast position before scheduling the scenery sweep.
    auto const task{make_task(dos_scenery_blast_task, 32, 8)};
    e.set_vector(task + 12, p);
    e.put<int16_t>(task + 24, power);
    e.put<int16_t>(task + 26, radius);
    e.put<int16_t>(task + 28, kind);
    e.put<uint16_t>(task + 30, source);
  };
  destruction.persist = [this](auto const &descriptor){
    auto const p{e.allocate(25)};
    for(uint32_t j{0}; j < descriptor.size(); ++j) {
      e.put<uint8_t>(p + j, descriptor[j]);
    }
    e.put<uint32_t>(p + 21, e.get<uint32_t>(0x464450));
    e.put<uint32_t>(0x464450, p);
  };
  destruction.effect = deployment.effect;
  destruction.random = surface_sensors.random;
  destruction.trail = deployment.trail;
  destruction.offset_trail = [this](uint32_t a, auto const &offset, uint8_t c, uint8_t w, int32_t length, uint8_t flags){make_trail(a, c, w, length, flags, true, offset);};
  destruction.blast = [this](auto const &p, int16_t radius, int32_t age){
    auto const a{allocate_actor(172)};
    blast_actor{e, a}.initialise(p, radius, age);
    e.register_actor(a);
    fragments.scenery(p, e.get<uint16_t>(a + 16) * 0x9e3779b9U + e.get<uint32_t>(0x462b70), terrain);
  };
  destruction.attached_blast = [this](uint32_t parent, int16_t radius){
    auto const a{allocate_actor(172)};
    blast_actor{e, a}.initialise(parent, radius);
    e.register_actor(a);
  };
  destruction.explosion = [this](uint32_t a, uint32_t d){explode(a, a, d);};
  destruction.detach = [this](uint32_t a){scenery.detach(a);};
  destruction.update = e.update_placement;
  destruction.remove = [this](uint32_t a){scenery.remove(a);};
}
uint32_t mission_runtime::implementation::make_effect(effect_request const &request) {
  auto const a{allocate_actor(194)};
  shape_effect v{e, a};
  v.random = surface_sensors.random;
  v.initialise(request);
  if(request.dropped_store) {
    e.put<uint32_t>(a, 0x45e6c0);
    e.put<uint32_t>(a + 0x87, (e.get<uint32_t>(a + 0x87) & ~16U) | 256);
  }
  e.register_actor(a);
  return a;
}
uint32_t mission_runtime::implementation::make_trail(uint32_t const parent, uint8_t const colour, uint8_t const width, int32_t const extent, uint8_t const flags, bool const insert, std::optional<vector3s> offset) {
  auto const a{allocate_actor(671)};
  trail_actor{e, a}.initialise(parent, colour, width, extent, flags, offset);
  if(insert) {
    e.register_actor(a);
  }
  return a;
}
uint32_t mission_runtime::implementation::make_projectile(projectile_request const &v) {
  auto const a{allocate_actor(v.kind == projectile_kind::bomb ? 222 : v.kind == projectile_kind::missile ? 208 : 194)};
  if(v.kind == projectile_kind::missile) {
    missile_actor{e, a}.launch(v.parent, v.offset, v.direction, v.target, v.definition);
  } else if(v.kind == projectile_kind::bomb) {
    bomb_actor{e, a}.release(v.parent, v.offset, v.definition, v.target);
  } else {
    ballistic_actor{e, a}.aircraft_launch(v.parent, v.offset, v.definition);
  }
  e.register_actor(a);
  return a;
}
uint32_t mission_runtime::implementation::make_surface_shot(surface_shot const &v) {
  auto const a{allocate_actor(v.missile ? 208 : 194)};
  if(v.missile) {
    missile_actor{e, a}.launch(v.owner, v.offset, v.direction, v.target, v.weapon, v.option);
  } else {
    ballistic_actor{e, a}.surface_launch(v.direction, v.position, v.weapon, v.owner, v.lifetime);
  }
  return a;
}
void mission_runtime::implementation::explode(uint32_t const source, uint32_t const position_actor, uint32_t const definition, uint32_t const contact) {
  auto position{e.vector<int32_t>(position_actor + 0x25)};
  explosions.explode(source, position, definition, contact, position_actor + 0x25);
  e.set_vector(position_actor + 0x25, position);
}

int32_t mission_runtime::implementation::tick_actor(uint32_t const a) {
  switch(e.get<uint32_t>(a)) {
  case 0x45e0e8:
    return player.main_tick();
  case 0x45e858:
    return network::remote_aircraft{e, a}.tick();
  case 0x45e710:
    try {
      return ai(a).tick(terrain, airports);
    }
    catch(format_error const &error) {
      throw format_error{std::format("AI actor {:#x}, route {:#x}, waypoint {}/{}: {}", a, e.get<uint32_t>(a + 0x103), e.get<int16_t>(a + 0xff), e.get<int16_t>(a + 0x101), error.what())};
    }
  case 0x45e4b0:
    {
    missile_actor v{e, a};
    v.collision = [this, a]{
      return collision.step(a, a + 0xc0);
    };
    v.actor_explosion = [this, a](uint32_t position, uint32_t definition, uint32_t contact){
      explode(a, position, definition, contact);
    };
    v.residual_effect = [this, a]{
      make_trail(a, 7, 4, 16, 2, true, vector3s{});
    };
    v.notify = sensors.notify;
    v.illuminated = [this](uint32_t owner){
      switch(e.get<uint32_t>(owner)) {
      case 0x45e0e8:
        return e.get<uint32_t>(0x481bd6) != 0;
      case 0x45e710:
        return e.get(owner + 0x22a) && e.get<uint32_t>(owner + 0x24a);
      case 0x45e2f8:
      case 0x45e910:
      case 0x45e960:
      case 0x45ea50:
        return true;
      default:
        return false;
      }
    };
    v.terrain_probe = [this, a]{
      return ai(a).terrain_following(terrain, 983, 1600, 0);
    };
    return v.tick();
  }
  case 0x45e1e8:
    {
    bomb_actor v{e, a};
    v.collision = [this, a]{
      return collision.step(a, a + 0xd6) != 0;
    };
    v.explosion = [this, a](uint32_t d){
      explode(a, a, d);
    };
    return v.tick();
  }
  case 0x45ebb0:
    {
    ballistic_actor v{e, a};
    v.collision = [this, a]{
      return collision.step(a, a + 0xba);
    };
    v.explosion = [this, a](uint32_t d, uint32_t victim){
      explode(a, a, d, victim);
    };
    return v.tick();
  }
  case 0x45e6c0:
    return shape_effect{e, a}.tick();
  case 0x45e670:
    {
    auto const result{shape_effect{e, a}.tick()};
    fragments.track(e, a, result == 1, terrain);
    return result;
  }
  case 0x45ec58:
    return blast_actor{e, a}.tick();
  case 0x45e000:
    return trail_actor{e, a}.tick();
  case 0x45e808:
    {
    ejection_actor v{e, a, data.trigonometry, angles};
    v.eject = [this](uint32_t parent, int32_t mode){
      ejection.eject(parent, mode);
    };
    return v.tick();
  }
  case 0x45e2f8:
    if(e.showcase == demo_edition::windows && e.get(a + 0x83) < 1) {
      // October 0x428012 retires a destroyed unit on its own tick.
      explode(a, a, 0x4663d0);
      e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) & ~15U);
      return 1;
    }
    return surface_unit{e, a, data.trigonometry, scenery, surface_sensors, surface_weapons}.tick();
  case 0x45eaa0:
    return surface_battery{e, a, scenery, surface_sensors, surface_weapons}.tick();
  case 0x45ea00:
    {
    temporary_state scratch{e, 244};
    e.put(scratch.address() + 240, 0);
    surface_sensors.search(a + 0xcb, scratch.address(), scratch.address() + 240);
    return 0;
  }
  case 0x45e2a8:
  case 0x45e8c0:
  case 0x45e910:
  case 0x45e960:
  case 0x45e9b0:
  case 0x45ea50:
    return 0;
  default:
    throw format_error{"unknown actor main tick"};
  }
}
void mission_runtime::implementation::move_actor(uint32_t const a, bool const fine) {
  switch(e.get<uint32_t>(a)) {
  case 0x45e0e8:
    if(!fine || scenario.flight_model != flight::model::dos_demo) {
      player.movement_step(fine);
    }
    break;
  case 0x45e710:
    detail::move_aircraft(e, a, fine);
    break;
  case 0x45e858:
    network::remote_aircraft{e, a}.move(fine);
    break;
  case 0x45e2a8:
    break;
  case 0x45e4b0:
  case 0x45e1e8:
  case 0x45ebb0:
    move_projectile(e, a, fine);
    break;
  case 0x45e6c0:
  case 0x45e670:
  case 0x45e808:
    detail::move_actor(e, a, fine);
    break;
  default:
    throw format_error{"unknown actor movement"};
  }
}
void mission_runtime::implementation::event(uint32_t const a, actor_event const &v) {
  switch(e.get<uint32_t>(a)) {
  case 0x45e0e8:
    player.handle_event(v);
    break;
  case 0x45e710:
    ai(a).handle_event(v);
    break;
  case 0x45e858:
    network::remote_aircraft{e, a}.event(v.code);
    break;
  case 0x45e4b0:
    missile_actor{e, a}.event(v.code);
    break;
  default:
    break;                                                                     // The other recovered actor classes inherit the empty event method.
  }
}

} // namespace flanker::simulation
