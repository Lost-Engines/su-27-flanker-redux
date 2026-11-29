#include <algorithm>
#include <array>
#include "flight/detail/approach.h"
#include "mission_runtime_state.h"
#include "simulation/detail/formation.h"
#include "simulation/detail/temporary_state.h"

namespace flanker::simulation {
using flanker::simulation::detail::actor_event;
using flanker::simulation::detail::actor_reference;
using flanker::simulation::detail::ai_aircraft;
using flanker::simulation::detail::enter_aircraft_waypoint;
using flanker::simulation::detail::expire_shared_contacts;
using flanker::simulation::detail::formation_follower;
using flanker::simulation::detail::formation_root;
using flanker::simulation::detail::formation_tail;
using flanker::simulation::detail::launch_runway;
using flanker::simulation::detail::leave_formation;
using flanker::simulation::detail::player_request;
using flanker::simulation::detail::request_follower;
using flanker::simulation::detail::surface_shot;

namespace {
struct showcase_release {
  uint32_t input_tick;
  int station;
  int16_t target_id;
  uint16_t selected_store;
};

// Pylon and panel selection immediately before each release in October's SU27.EXE.
// The original input stream records the trigger, but does not store lock outcomes.
constexpr std::array<showcase_release, 6> windows_releases{{
  {4058, 7, 11, 3}, {4847, 8, 12, 9}, {5233, 1, 15, 9},
  {7761, 2, 17, 9}, {7953, 3, 17, 9}, {11130, 9, 16, 9},
}};
} // anonymous namespace

void mission_runtime::implementation::connect() {
  e.actor_tick = [this](uint32_t a){return tick_actor(a);};
  e.actor_move = [this](uint32_t a){move_actor(a, false);};
  e.dispatch_event = [this](uint32_t a, actor_event const &v){event(a, v);};
  e.destroy_actor = [this](uint32_t a){destroy_actor(a);};
  e.update_placement = [this](uint32_t a){scenery.update(a);};
  e.log = [this](uint32_t code, uint32_t a, uint32_t source){
    flight_log.events.push_back(make_debrief_event(e, static_cast<uint16_t>(code), a, a ? narrow16(actor_class(e, a)) : 0, narrow16(source)));
    record(runtime_event::kind::log, {narrow32(code), narrow32(a), narrow32(source)});
  };
  tasks.run = [this](uint32_t p){return run_task(p);};
  tasks.release = [this](uint32_t p){release_task(p);};
  special_tasks.schedule = [this](uint32_t task, uint32_t delay){tasks.schedule(task, delay);};
  special_tasks.random = [this](uint16_t limit){return static_cast<uint16_t>(random(limit));};
  special_tasks.fail_systems = [this](uint16_t mask){player.fail_systems(mask);};
  special_tasks.select_target = [this](uint32_t out, auto const &position, int32_t radius, uint16_t include, uint16_t exclude){scenery.select_target(out, position, radius, include, exclude);};
  collision.scenery = [this](uint32_t a, int32_t radius, bool skip){return scenery.contact(a, radius, skip);};
  spawner.allocate_actor = [this](size_t n){return allocate_actor(n);};
  ejection.allocate_actor = spawner.allocate_actor;
  scenery.allocate_actor = spawner.allocate_actor;
  player.release_engine_trail = [this](uint32_t p){
    // Engine smoke can detach at high speed and expire before engine burnout.
    // The original leaves its unowned pointer in 0x4623e0/4 until burnout.
    if(p && e.blocks.contains(p)) {
      e.reference(p + 0xb7, 0);
    }
  };
  spawner.runway = [this](auto &p, auto &heading, int32_t n, auto &spacing){return launch_runway(e, airports, data.trigonometry, p, heading, n, spacing);};
  spawner.player = [this](auto const &p, int16_t h, uint32_t d, uint32_t desc, uint32_t route, int16_t w, uint32_t leader){player.initialise(p, h, d, desc, route, w, leader);};
  spawner.player_view = [this]{
    e.put<uint32_t>(0x465978, 0x51ae94);
    e.put<uint32_t>(0x46596c, 0x51ae94);
    e.reference(0x51ae7c, player_address);
    e.reference(0x51afdc, player_address);
  };
  spawner.player_sound = [this]{record(runtime_event::kind::sound_start, {});};
  spawner.player_wingman = [this](int32_t n){player.radio_member(n);};
  spawner.random = [this](int16_t bound){return narrow16(random(static_cast<uint16_t>(bound)));};
  spawner.register_side = [this](uint8_t side){register_side(side);};
  spawner.schedule = [this](uint32_t task, uint32_t delay){tasks.schedule(task, delay);};
  player.reset_input = [this]{input = {};};
  player.reset_sensors = [this]{this->sensors.initialise();};
  player.random = spawner.random;
  player.request = [this](player_request kind, std::span<int32_t const> args){return player_call(kind, args);};
  player.environment.terrain_bound = [this](auto const &p){return terrain.height_bound(p.template vector<int32_t>(0x25));};
  player.environment.ground_invalid = [this](auto const &p){
    auto const *airport{airports.find(p.template get<uint32_t>(0x1e8))};
    return !airport || airport->outside(p.template vector<int32_t>(0x25));
  };
  player.environment.landing_surface = [this](auto const &p){
    auto const *airport{airports.landing_surface(p.template vector<int32_t>(0x25))};
    return airport ? narrow32(airport->identifier) : 0;
  };
  this->sensors.visible = [this](uint32_t target){return visible(player_address, target);};
  this->sensors.ground_visible = [this](auto const &p, auto const &q){return terrain.visible(p, q);};
  this->sensors.find_ground_target = [this](auto const &p, int32_t radius, uint16_t include, uint16_t exclude){return ground_target(p, radius, include, exclude);};
  this->sensors.notify = [this](auto const &v){e.enqueue(v);};
  this->sensors.scan_complete = [this]{record(runtime_event::kind::contact, {});};
  this->sensors.sound = [this](int32_t a, int32_t b){record(runtime_event::kind::sound, {a, b});};
  this->sensors.camera_key = [this](uint32_t camera, uint32_t code){aircraft_camera_key(camera, static_cast<uint8_t>(code));};
  surface_sensors.line_of_sight = [this](uint32_t a, uint32_t b){return visible(a, b);};
  surface_sensors.random = [this](uint16_t n){return random(n);};
  surface_sensors.notify = this->sensors.notify;
  surface_sensors.record_contact = [this](int16_t a, uint8_t b){record(runtime_event::kind::contact, {a, b});};
  ejection.reset_camera = [this](uint32_t a, bool reset){record(runtime_event::kind::camera, {narrow32(a), reset});};
}

bool mission_runtime::implementation::visible(uint32_t const a, uint32_t const b) const {
  // October only samples the terrain when the player is one of the two actors (0x4440f0).
  if(e.showcase == demo_edition::windows && a != player_address && b != player_address) return true;
  return terrain.visible(e.vector<int32_t>(a + 0x25), e.vector<int32_t>(b + 0x25));
}
actor_reference mission_runtime::implementation::ground_target(vector3i const &position, int32_t const radius, uint16_t const include, uint16_t const exclude) {
  auto const output{e.allocate_temporary(4)};
  actor_reference held{e, output};
  scenery.select_target(output, position, radius, include, exclude);
  return held;
}

void mission_runtime::implementation::group_event(uint32_t actor, int32_t const code, int32_t const value, bool const all) {
  for(size_t n{0}; actor; ++n) {
    if(n > 65536) {
      throw format_error{"cyclic formation event chain"};
    }
    auto const next{formation_follower(e, actor)};
    if(!next) {
      return;
    }
    e.enqueue({e.get<int16_t>(actor + 16), e.get<int16_t>(next + 16), narrow16(code), narrow16(value)});
    if(!all) {
      return;
    }
    actor = next;
  }
}
void mission_runtime::implementation::group_complete(uint32_t const a) {
  if(auto const tail{formation_tail(e, a)}) {
    if(e.get<int16_t>(tail + 16) != e.get<int16_t>(a + 16)) {
      group_event(a, 12, 0);
    } else {
      leave_formation(e, a, 0);
    }
  }
}

ai_aircraft mission_runtime::implementation::ai(uint32_t const a) {
  ai_aircraft result{e, a, angles};
  result.message = [this, a](int32_t id){
    if(formation_root(e, a) == player_address) {
      player.radio_message(e.get<uint8_t>(a + 0xea) + 1, static_cast<uint8_t>(id));
    }
  };
  result.enter_waypoint = [this, a](int32_t command){enter_aircraft_waypoint(e, a, command, weapons);};
  result.enter_other_waypoint = [this](uint32_t other, int32_t command){enter_aircraft_waypoint(e, other, command, weapons);};
  result.approach_for = [this, a]{
    auto const index{e.get<int16_t>(a + 0xff)};
    if(index < 0 || index >= e.get<int16_t>(a + 0x101)) {
      throw format_error{"landing waypoint outside aircraft route"};
    }
    auto const waypoint{e.get<uint32_t>(a + 0x103) + static_cast<uint32_t>(index) * 18};
    // 0x4437bc chooses the airfield at the landing waypoint, not at the aircraft.
    return flight::detail::prepare_approach(e, airports.nearest(e.vector<int32_t>(waypoint)).identifier, data.trigonometry);
  };
  result.group_event = [this, a](int32_t code, int32_t value){group_event(a, code, value);};
  result.group_complete = [this, a]{group_complete(a);};
  result.drop_brake_parachute = [this, a]{ejection.detach_brake_chute(a);};
  result.player_wingman = spawner.player_wingman;
  result.line_of_sight = surface_sensors.line_of_sight;
  result.emit_event = this->sensors.notify;
  result.random = [this](int16_t n){return random(static_cast<uint16_t>(n));};
  result.launch_weapon = [this, a](uint32_t target, int32_t slot){deployment.launch(a + 0x11d, a, target, slot);};
  result.release_store = [this, a](int32_t slot, uint32_t target){deployment.release(a + 0x11d, a, slot, target);};
  result.find_ground_target = this->sensors.find_ground_target;
  result.schedule_claim = [this](uint32_t owner, uint32_t target, int32_t delay){
    auto const task{make_task(0x45e288, 20, static_cast<uint32_t>(delay))};
    e.reference(task + 12, owner);
    e.reference(task + 16, target);
  };
  result.spawn_gun = [this, a](uint32_t weapon, auto const &direction, auto const &position, int32_t lifetime){
    surface_shot shot;
    shot.owner = a;
    shot.weapon = weapon;
    shot.direction = direction;
    shot.position = position;
    shot.lifetime = lifetime;
    e.register_actor(make_surface_shot(shot));
  };
  result.countermeasure = [this, a]{deployment.countermeasures(a);};
  result.record_contact = surface_sensors.record_contact;
  result.collision = [this, a]{return collision.step(a, a + 0x182) != 0;};
  result.impact = [this, a](auto const &){explode(a, a, 0x4663c8);};
  result.eject = [this, a](int32_t mode){ejection.eject(a, mode);};
  return result;
}

int32_t mission_runtime::implementation::player_call(player_request const kind, std::span<int32_t const> args) {
  using enum player_request;
  auto const argument{[&](size_t n){
    if(n >= args.size()) {
      throw format_error{"missing player-system argument"};
    }
    return args[n];
  }};
  switch(kind) {
  case engine_failure:
    {
    auto const index{static_cast<uint32_t>(argument(0))};
    if(index > 1) {
      throw format_error{"invalid engine index"};
    }
    auto const slot{0x4623e0 + index * 4};
    if(e.get<uint32_t>(0x463c94 + index * 4) != 0x4021d0) {
      e.put<uint32_t>(0x463c94 + index * 4, 0x402370);
      if(!e.get<uint32_t>(slot)) {
        e.put<uint32_t>(slot, make_trail(player_address, 8, 1, 9, 0, true, e.vector<int16_t>(0x4638b8 + index * 6)));
      }
    }
    break;
  }
  case radar:
    this->sensors.clear_radar();
    break;
  case eos:
    this->sensors.clear_infrared();
    break;
  case depart_flight:
    player.depart_flight();
    break;
  case system_key:
    player.system_key(static_cast<uint32_t>(argument(0)));
    break;
  case group_departure:
    group_event(player_address, argument(0), argument(1));
    break;
  case reassign:
    ai(player_address).reassign_wingman(narrow16(argument(0)));
    break;
  case nav_next:
    player.next_navigation();
    break;
  case sensor_reset:
    this->sensors.initialise();
    break;
  case sensor_mode:
    this->sensors.mode_changed();
    break;
  case sensor_next:
    this->sensors.cycle_weapon();
    break;
  case detach_chute:
    ejection.detach_brake_chute(player_address);
    break;
  case navigation:
    player.navigation_tick();
    break;
  case sensors: {
    if(playback && scenario.showcase == demo_edition::windows && scenario.flight_model == flight::model::windows_demo) {
      auto const tick{e.get<uint32_t>(0x462b70) - start_tick};
      detail::confirmed_release result;
      if(auto it = std::ranges::find(windows_releases, tick, &showcase_release::input_tick); it != windows_releases.end()) {
        result = {it->station, e.find(it->target_id), weapons.at(it->selected_store).address};
      }
      this->sensors.tick(deployment, &result);
    } else {
      this->sensors.tick(deployment);
    }
    break;
  }
  case autopilot:
    player.automatic_control();
    break;
  case ground_warning:
    return player.ground_warning();
  case send_event:
    e.enqueue({narrow16(argument(0)), narrow16(argument(1)), narrow16(argument(2)), narrow16(argument(3))});
    break;
  case terrain:
    return this->terrain.height({argument(1), 0, argument(0)});
  case contact:
    return collision.step(player_address, player_address + 0x1c6);
  case sound:
    record(runtime_event::kind::sound, {argument(0), argument(1)});
    break;
  case cobra:
    player.cobra();
    break;
  case eject:
    ejection.eject(player_address, argument(0));
    break;
  case sensor_recentre:
    this->sensors.clear_contacts();
    break;
  case sensor_track_mode:
    this->sensors.default_weapon();
    break;
  case countermeasures:
    deployment.countermeasures(player_address);
    break;
  case all_order:
    group_event(player_address, argument(0), argument(1), true);
    break;
  case one_order:
    return request_follower(e, player_address, narrow16(argument(0)), narrow16(argument(1)));
  case assigned:
    {
    auto a{formation_tail(e, player_address)};
    for(size_t n{0}; a; ++n) {
      if(n > 65536) {
        throw format_error{"cyclic assigned-wingman chain"};
      }
      if(e.get<int16_t>(a + 0x179) == argument(0)) {
        return narrow32(a);
      }
      a = e.get<uint32_t>(a + 0x171);
    }
    return 0;
  }
  case tail:
    return narrow32(formation_tail(e, player_address));
  case wingman_message:
    ai(static_cast<uint32_t>(argument(0))).message(argument(1));
    break;
  case wingman_payload:
    return ai(static_cast<uint32_t>(argument(0))).select_payload(static_cast<uint32_t>(argument(1)));
  case camera_key:
    aircraft_camera_key(e.get<uint32_t>(0x465970), static_cast<uint8_t>(argument(0)));
    break;
  case crash_feedback:
    // 0x44be17 changes the active controller as well as the displayed view.
    e.put<uint32_t>(0x46596c, 0x484dc0);
    keys.switch_camera();
    record(runtime_event::kind::feedback, {});
    break;
  case flight_completed:
    group_complete(player_address);
    break;
  case crash_effect:
    explode(player_address, player_address, 0x4663c8);
    break;
  case detach_engine_effect:
    throw format_error{"engine trail released through the wrong interface"};
  }
  return 0;
}

int32_t mission_runtime::implementation::expire_contacts(uint32_t const country) {
  return expire_shared_contacts(e, angles, country, surface_sensors.record_contact);
}
uint32_t mission_runtime::implementation::run_task(uint32_t const task) {
  switch(e.get<uint32_t>(task)) {
  case dos_scenery_blast_task:
    damage.area(e.vector<int32_t>(task + 12), e.get<int16_t>(task + 24), e.get<int16_t>(task + 26), e.get<int16_t>(task + 28), e.get<uint16_t>(task + 30));
    return 0;
  case 0x45e5b0:
    return static_cast<uint32_t>(spawner.spawn(task));
  case 0x45e5a0:
    return special_tasks.failure(task);
  case 0x45e5c0:
    return special_tasks.target(task);
  case 0x45e620:
    return static_cast<uint32_t>(destruction.aircraft_step(task));
  case 0x45e610:
    return static_cast<uint32_t>(destruction.scenery_step(task));
  case 0x45e288:
    return static_cast<uint32_t>(e.ownership_check(task));
  case 0x45ec00:
    return static_cast<uint32_t>(expire_contacts(e.get<uint32_t>(task + 12)));
  case 0x45e580:
    network_actors.activate(e.get<uint16_t>(task + 12));
    return 0;
  case 0x45e590:
    {
    network_flow.broadcast_contacts();
    auto const delay{e.get<uint32_t>(task + 12)};
    e.put<uint32_t>(task + 12, 0);
    return delay;
  }
  case 0x45ecc8:
    surface_weapons.reload(e.get<uint32_t>(task + 14), e.find(e.get<int16_t>(task + 12)) != 0);
    return 0;
  default:
    throw format_error{"unknown mission timed callback"};
  }
}
void mission_runtime::implementation::release_task(uint32_t const task) {
  // The original scheduler frees completed tasks without a virtual destructor.
  // Keep its retained scenery reference count; mission storage owns the bytes.
  e.blocks.erase(task);
}

} // namespace flanker::simulation
