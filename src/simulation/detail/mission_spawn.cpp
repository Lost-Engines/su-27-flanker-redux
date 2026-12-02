#include "mission_spawn.h"
#include <algorithm>
#include "flight/detail/approach.h"
#include "render/actor_animation.h"
#include "simulation/detail/ai_aircraft.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/formation.h"

namespace flanker::simulation::detail {
namespace {
void check_chain(size_t const count) {
  if(count > 65536) {
    throw format_error{"cyclic mission launch list"};
  }
}
}

bool launch_runway(world_state &e, flight::airports const &airports, sine_table const &table,
  vector3i &position, int16_t &heading, int32_t const members, vector3s &spacing) {
  auto const approach{flight::detail::prepare_approach(e, airports.nearest(position).identifier, table)};
  if(!reserve_runway(e, approach, 480)) {
    return false;
  }
  heading = narrow16(-e.get<int16_t>(approach + 0x14));
  position = e.vector<int32_t>(approach + 0x56);
  if(members > 1) {
    int16_t const s{e.get<int16_t>(0x51afec)};
    int16_t const c{e.get<int16_t>(0x51aff0)};
    vector3s const back{narrow16(narrow16(-c) * 4096 >> 14), 0, narrow16(narrow16(-s) * 4096 >> 14)};
    vector3s const side{narrow16(narrow16(-s) * 896 >> 14), 0, narrow16(c * 896 >> 14)};
    for(size_t j{0}; j < 3; ++j) {
      spacing[j] = narrow16(back[j] + side[j]);
      auto const offset{narrow16(back[j] + (side[j] >> 1))};
      position[j] = narrow32(int64_t{position[j]} - int64_t{offset} * (members - 1));
    }
  }
  return true;
}

mission_spawner::mission_spawner(world_state &world, game_data const &data, weapon_catalogue const &weapons)
  : e{world},
    data{data},
    weapons{weapons} {
  auto const raw{data.image.read(0x462658, angles.size() * 2)};
  for(size_t i{0}; i < angles.size(); ++i) {
    angles[i] = binary_view{raw}.read<uint16_t>(i * 2);
  }
  allocate_actor = [this](size_t size){return e.allocate(size);};
  runway = [](vector3i &, int16_t &, int32_t, vector3s &)->bool {throw format_error{"mission runway selection is not connected"};};
  player = [](vector3i const &, int16_t, uint32_t, uint32_t, uint32_t, int16_t, uint32_t){throw format_error{"mission player construction is not connected"};};
  player_view = []{throw format_error{"mission player camera setup is not connected"};};
  player_sound = []{throw format_error{"mission player audio setup is not connected"};};
  player_wingman = [](int32_t){throw format_error{"mission wingman radio setup is not connected"};};
  release_data = [this](uint32_t p){e.blocks.erase(p);};
  random = [](int16_t)->int16_t {throw format_error{"mission random source is not connected"};};
  register_side = [](uint8_t){throw format_error{"mission country setup is not connected"};};
  schedule = [](uint32_t, uint32_t){throw format_error{"mission task queue is not connected"};};
  initial_spawn = [this](uint32_t task){spawn(task);};
  network_slot = []()->uint8_t {throw format_error{"network mission launch is not connected"};};
}

void mission_spawner::prepare(uint32_t const task, aircraft_definition const &flight) {
  if(flight.side >= 5 || flight.type >= 40 || flight.route.empty() || flight.route.size() > 32 || flight.payloads.size() > 12 || flight.wing_size_index > 3) {
    throw format_error{"invalid mission flight descriptor"};
  }
  e.put<uint32_t>(task, 0x45e5b0);
  e.put<int16_t>(task + 0x14, 0);
  e.put<uint8_t>(task + 0x17, 0);
  auto const descriptor{e.allocate(68)};
  e.put<uint32_t>(task + 12, descriptor);
  for(uint32_t j{0}; j < 68; ++j) {
    e.put<uint8_t>(descriptor + j, 0);
  }
  e.put<uint16_t>(descriptor, flight.flags);
  e.put<uint8_t>(descriptor + 2, flight.side);
  e.put<uint8_t>(descriptor + 3, flight.type);
  e.put<uint8_t>(descriptor + 4, flight.wing_size_index);
  e.put<uint8_t>(descriptor + 5, flight.sortie);
  e.put<uint8_t>(descriptor + 6, static_cast<int64_t>(flight.route.size()));
  e.put<uint8_t>(descriptor + 7, static_cast<int64_t>(flight.payloads.size()));
  for(uint32_t j{0}; j < 4; ++j) {
    e.put<uint8_t>(descriptor + 8 + j, flight.skills[j]);
  }
  e.put<uint32_t>(descriptor + 12, flight.fuel);
  e.put<uint32_t>(descriptor + 16, flight.start_tick);
  for(uint32_t j{0}; j < flight.payloads.size(); ++j) {
    e.put<uint16_t>(descriptor + 20 + j * 4, flight.payloads[j][0]);
    e.put<uint16_t>(descriptor + 22 + j * 4, flight.payloads[j][1]);
  }
  auto const mode{e.get<uint8_t>(0x482860)};
  if((mode & 9) && !(mode & 2) && flight.skills[0] != 4) {
    return;
  }
  register_side(flight.side | ((mode & 1) && !(mode & 2) ? 128 : 0));
  auto route{e.allocate(flight.route.size() * 18)};
  e.put<uint32_t>(task + 16, route);
  for(uint32_t j{0}; j < flight.route.size(); ++j) {
    auto const p{route + j * 18};
    auto const &w{flight.route[j]};
    e.set_vector(p, w.position);
    e.put<int16_t>(p + 12, w.speed);
    e.put<uint16_t>(p + 14, w.command);
    e.put<uint16_t>(p + 16, w.argument);
  }
  e.put<int16_t>(task + 0x18, e.get<uint32_t>(0x4643f8) >= 0x35314d46 ? flight.initial_waypoint : 1);
  bool const interceptor{(uint32_t{1} << (flight.sortie & 31) & 16) != 0};
  e.put<uint8_t>(task + 0x16, interceptor ? std::min(2, flight.wing_size_index + 1) : flight.wing_size_index + 1);
  // An F-15 explicitly assigned to the player must survive the optional AI roll.
  bool const player_f15{flight.type == f15_aircraft_type && flight.skills[0] == 4};
  if((flight.flags & 64) && !player_f15) {
    if(!random(8)) {
      e.put<uint8_t>(task + 0x16, 0);
    }
    e.put<uint32_t>(descriptor + 16, e.get<uint32_t>(descriptor + 16) + static_cast<uint16_t>(random(3840)));
    for(uint32_t j{0}; j < e.get<uint8_t>(task + 0x16); ++j) {
      e.put<uint8_t>(descriptor + 8 + j, random(e.get<uint8_t>(descriptor + 8 + j) + 1));
    }
  }
  auto const original_skill{e.get<uint8_t>(descriptor + 8)};
  for(uint32_t j{0}; j < e.get<uint8_t>(task + 0x16); ++j) {
    auto const skill{e.get<uint8_t>(descriptor + 8 + j)};
    auto const minimum{e.get<uint8_t>(0x48236c)};
    auto const maximum{e.get<uint8_t>(0x48236d)};
    e.put<uint8_t>(descriptor + 8 + j, skill < minimum ? minimum : std::min(skill, maximum));
  }
  if(interceptor && flight.route.size() == 1) {
    std::array<uint8_t, 18> first;
    for(uint32_t j{0}; j < first.size(); ++j) {
      first[j] = e.get<uint8_t>(route + j);
    }
    release_data(route);
    route = e.allocate(72);
    e.put<uint32_t>(task + 16, route);
    for(uint32_t j{0}; j < first.size(); ++j) {
      e.put<uint8_t>(route + j, first[j]);
    }
    e.put<int16_t>(route + 12, 0);
    e.put<int16_t>(route + 14, 1);
    e.put<int16_t>(route + 16, e.get<uint8_t>(task + 0x16));
    e.set_vector(route + 18, vector3i{0, 64000, 0});
    e.put<int16_t>(route + 30, 1000);
    e.put<int16_t>(route + 32, 0);
    e.put<int16_t>(route + 34, 1);
    e.set_vector(route + 36, vector3i{0, 64000, 0});
    if(e.get<uint32_t>(0x4643f8) == 0x30314d46) {
      e.put<int16_t>(route + 48, 0);
      e.put<int16_t>(route + 50, 2);
      e.put<int16_t>(route + 52, 1);
      e.put<uint8_t>(descriptor + 6, 3);
    } else {
      e.put<int16_t>(route + 48, 600);
      e.put<int16_t>(route + 50, 0);
      e.put<int16_t>(route + 52, 1);
      e.set_vector(route + 54, vector3i{0, 64000, 0});
      e.put<int16_t>(route + 66, 0);
      e.put<int16_t>(route + 68, 2);
      e.put<int16_t>(route + 70, 1);
      e.put<uint8_t>(descriptor + 6, 4);
    }
  } else {
    e.put<int16_t>(route + 16, e.get<uint8_t>(task + 0x16));
    e.put(0x46440c, int64_t{e.get(0x46440c)} + e.get<uint8_t>(task + 0x16));
  }
  if((mode & 9) && flight.type == 0 && !e.get<uint32_t>(0x464418) && original_skill == 5) {
    e.put<uint8_t>(descriptor + 8, 5);
    e.put<uint32_t>(0x464418, descriptor);
    e.put<uint32_t>(0x46441c, route);
  }
  if(player_flyable(flight.type) && original_skill == 4 && !e.get<uint32_t>(0x462428)) {
    e.put<uint16_t>(0x4643fc, flight.side);
    e.put<uint8_t>(0x48236a, flight.side);
    e.put<uint8_t>(descriptor + 8, 4);
    if(e.get(descriptor + 16) <= 0) {
      initial_spawn(task);
    }
  }
  auto const delay{e.get<uint32_t>(descriptor + 16)};
  schedule(task, e.get<uint32_t>(0x4643f8) > 0x32314d46 || delay ? delay : 1);
}

void mission_spawner::recover(uint32_t const actor) {
  // 0x407dd0 retires the old aircraft and its attached plumes/trails, then
  // schedules a single replacement with the original route and starting stores.
  auto const retire{[&](uint32_t p){
    e.put(0x4645f8, int64_t{e.get(0x4645f8)} + 1);
    e.put<uint32_t>(p + 0x87, e.get<uint32_t>(p + 0x87) & ~0x8000U);
  }};
  if(e.get<uint32_t>(actor + 0x87) & 0x8000) {
    retire(actor);
  }
  auto p{e.get<uint32_t>(0x482450)};
  for(size_t n{0}; p; p = e.get<uint32_t>(p + 8), ++n) {
    check_chain(n);
    auto const kind{actor_class(e, p)};
    if((kind == 0x300d && e.get<uint32_t>(p + 0xa2) == actor) || (kind == 0x300e && e.get<uint32_t>(p + 0xb7) == actor)) {
      retire(p);
    }
  }
  auto const descriptor{e.allocate(68)};
  auto const original{e.read_bytes(actor + 0xa6, 68)};
  std::ranges::copy(original, e.mutable_bytes(descriptor, 68).begin());
  e.put(descriptor + 16, 1);
  e.put<uint8_t>(descriptor + 4, 0);
  auto const count{e.get<uint8_t>(actor + 0xac)};
  if(!count || count > 32) {
    throw format_error{"invalid player recovery route"};
  }
  e.put<uint8_t>(descriptor + 6, count);
  auto const route{e.allocate(count * 18U)};
  auto position{e.vector<int32_t>(actor + 0x25)};
  position[1] = std::max(32000, position[1]);
  e.set_vector(route, position);
  e.put<int16_t>(route + 12, std::max(444, int{e.get<int16_t>(actor + 0x91)}));
  e.put<int16_t>(route + 14, 0);
  e.put<int16_t>(route + 16, 1);
  auto const rest{e.read_bytes(e.get<uint32_t>(actor + 0x103) + 18, (count - 1U) * 18)};
  std::ranges::copy(rest, e.mutable_bytes(route + 18, rest.size()).begin());
  auto const task{e.allocate(26)};
  e.put<uint32_t>(task, 0x45e5b0);
  e.put<int16_t>(task + 20, 0);
  e.put<uint8_t>(task + 23, 0);
  e.put<int16_t>(task + 24, e.get<int16_t>(actor + 0xff));
  e.put<uint32_t>(task + 12, descriptor);
  e.put<uint32_t>(task + 16, route);
  e.put<uint8_t>(task + 22, 1);
  e.put<uint8_t>(descriptor + 8, 4);
  e.put(0x46440c, int64_t{e.get(0x46440c)} + 1);
  auto const mode{e.get<uint8_t>(0x482860)};
  register_side(e.get<uint8_t>(descriptor + 2) | ((mode & 1) && !(mode & 2) ? 128 : 0));
  schedule(task, 1);
}

void mission_spawner::note_player_member(uint32_t const actor) {
  if((e.get<uint8_t>(actor + 0x17b) & 1) && formation_root(e, actor) == 0x481d50) {
    player_wingman(e.get<uint8_t>(actor + 0xea) + 1);
  }
}

int32_t mission_spawner::spawn(uint32_t const task) {
  auto const descriptor{e.get<uint32_t>(task + 12)};
  auto const route{e.get<uint32_t>(task + 16)};
  if((e.get<uint8_t>(0x482860) & 12) && e.get<uint8_t>(descriptor + 8) == 5) {
    return 0;
  }
  auto const sortie{e.get<uint8_t>(descriptor + 5)};
  if(!e.get<uint8_t>(task + 0x16) || (e.get<uint8_t>(descriptor + 6) <= 1 && !(uint32_t{1} << (sortie & 31) & 16))) {
    release_data(descriptor);
    return 0;
  }
  auto position{e.vector<int32_t>(route)};
  auto const type{e.get<uint8_t>(descriptor + 3)};
  auto const definition{0x4663e0U + (type < 14 ? type * 99U : 0U)};
  auto const replacement{type < 14 ? 0U : type + 0x141U};
  bool const grouped{(e.get<uint32_t>(definition + 4) & 256) != 0};
  int32_t remaining{grouped ? e.get<uint8_t>(task + 0x16) : 1};
  int16_t heading{0};
  int16_t target_id{0};
  vector3s spacing{};
  if(e.get<int16_t>(route + 14) != 1) {
    e.put<int16_t>(route + 14, 9);
    auto index{e.get<int16_t>(task + 0x18)};
    if(index <= 0 || index >= e.get<uint8_t>(descriptor + 6)) {
      index = 1;
      e.put<int16_t>(task + 0x18, index);
    }
    auto delta{ai_difference(position, e.vector<int32_t>(route + static_cast<uint32_t>(index) * 18))};
    delta[1] = 0;
    auto const unit{ai_unit(delta).first};
    heading = narrow16(angle_atan2(unit[2], -unit[0], angles) & 16383);
    spacing = {narrow16((unit[0] + (unit[2] >> 1)) >> 2), 0, narrow16((unit[2] - (unit[0] >> 1)) >> 2)};
  } else {
    vector3i target_position{};
    if(uint32_t{1} << (sortie & 31) & 16) {
      auto const contacts{e.get<uint32_t>(0x468fd0 + (e.get<uint8_t>(descriptor + 2) & 7U) * 4)};
      int32_t count{e.get(contacts + 1)};
      int32_t nearest{3840000};
      auto at{contacts + 5};
      for(size_t n{0}; count > 0; ++n, at += 22) {
        check_chain(n);
        auto const identifier{e.get<int16_t>(at)};
        if(!identifier) {
          continue;
        }
        --count;
        auto const actor{e.find(identifier)};
        if(!actor || e.get<uint8_t>(actor + 0x12) == e.get<uint8_t>(descriptor + 2) || !(e.get<uint32_t>(actor + 0x87) & 0x10000)) {
          continue;
        }
        auto const candidate{e.vector<int32_t>(at + 6)};
        auto const distance{approximate_distance(ai_difference(candidate, e.vector<int32_t>(route)))};
        if(distance < nearest) {
          nearest = distance;
          target_id = identifier;
          target_position = candidate;
        }
      }
      if(!target_id) {
        auto actor{e.get<uint32_t>(0x482450)};
        for(size_t n{0}; actor; ++n, actor = e.get<uint32_t>(actor + 8)) {
          check_chain(n);
          if((e.get<uint32_t>(actor + 0x87) & 0x10000) && e.get<uint8_t>(actor + 0x12) != e.get<uint8_t>(descriptor + 2)
              && approximate_distance(ai_difference(e.vector<int32_t>(actor + 0x25), e.vector<int32_t>(route))) < 576000) {
            target_id = e.get<int16_t>(actor + 0x10);
            target_position = e.vector<int32_t>(actor + 0x25);
            break;
          }
        }
      }
      if(!target_id) {
        return 512;
      }
    }
    remaining = std::min(remaining, 2);
    if(!runway(position, heading, remaining, spacing)) {
      return 496;
    }
    if(target_id) {
      e.set_vector(route, position);
      if(e.get<uint32_t>(0x4643f8) == 0x30314d46) {
        e.set_vector(route + 18, target_position);
        e.set_vector(route + 36, position);
      } else {
        target_position[1] = std::max(64000, target_position[1]);
        e.set_vector(route + 18, target_position);
        auto return_position{position};
        return_position[1] = 96000;
        e.set_vector(route + 36, return_position);
        e.set_vector(route + 54, position);
      }
    }
  }
  auto previous{e.find(e.get<int16_t>(task + 0x14))};
  if(previous && (e.get(previous + 0x83) <= 0 || !(e.get<uint8_t>(previous + 0x17b) & 1))) {
    previous = 0;
  }
  uint32_t actor{0};
  for(int32_t member{0}; remaining > 0; ++member, --remaining) {
    e.put<uint8_t>(descriptor + 1, e.get<uint8_t>(0x464448));
    if(e.get<uint8_t>(0x482860) & 1) {
      e.put<uint8_t>(descriptor + 1, (e.get<uint8_t>(descriptor + 1) + network_slot() * 3) & 15);
    }
    e.put(0x464448, (e.get(0x464448) + 1) & 15);
    auto const index{e.get<uint8_t>(task + 0x17)};
    auto const skill{e.get<uint8_t>(descriptor + 8 + index)};
    if(skill == 4) {
      actor = 0x481d50;
      auto const strength{std::min(3, int{e.get<uint8_t>(0x482386)})};
      for(uint32_t i{0}; i < 15; ++i) {
        e.put<int16_t>(0x463830 + i * 2, (i < 13 ? 10 : 30) << strength);
      }
      e.put(actor + 0x83, 80 << strength);
      player(position, heading, definition, descriptor, route, e.get<int16_t>(task + 0x18), previous);
      player_view();
      if(e.get<uint32_t>(0x462cc0) & 4) {
        player_sound();
        e.put<uint32_t>(0x462cc0, e.get<uint32_t>(0x462cc0) | 3);
      }
      e.put<uint8_t>(task + 0x17, index + 1);
    } else {
      actor = allocate_actor(0x256);
      std::array<uint8_t, 68> bytes;
      for(uint32_t j{0}; j < bytes.size(); ++j) {
        bytes[j] = e.get<uint8_t>(descriptor + j);
      }
      construct_ai_aircraft(e, actor, position, heading, definition, bytes, route, e.get<int16_t>(task + 0x18), member ? previous : 0, data, weapons);
      if(!member) {
        if(e.early_aircraft_motion()) {
          e.reference(actor + 0x171, previous);
        }
        e.put<int16_t>(actor + 0x175, previous ? e.get<int16_t>(previous + 0x10) : 0);
      } else if(e.get<uint32_t>(previous + 0x7f) == 255) {
        e.put<uint32_t>(actor + 0x7f, 330);
      }
      e.put<uint8_t>(task + 0x17, index + 1);
      e.put(actor + 0x188, 3 - (skill & 3));
      for(uint32_t j{0}; j < 3; ++j) {
        e.put<uint8_t>(actor + 0xae + j, e.get<uint8_t>(actor + 0xae + index + j));
      }
      note_player_member(actor);
    }
    if(replacement) {
      e.put<uint32_t>(actor + 0x7f, replacement);
    }
    e.register_actor(actor);
    e.put<uint8_t>(task + 0x16, e.get<uint8_t>(task + 0x16) - 1);
    e.put(0x46440c, int64_t{e.get(0x46440c)} - 1);
    if(remaining > 1) {
      if(grouped) {
        previous = actor;
      }
      for(size_t j{0}; j < 3; ++j) {
        position[j] = narrow32(int64_t{position[j]} + spacing[j]);
      }
    }
  }
  if(previous) {
    if(auto const head{formation_root(e, actor)}) {
      e.put<int16_t>(head + 0x177, e.get<int16_t>(actor + 0x10));
      e.put<uint8_t>(head + 0x17b, e.get<uint8_t>(head + 0x17b) | 1);
      note_player_member(actor);
    }
    e.put<int16_t>(task + 0x14, e.get<int16_t>(actor + 0x10));
  }
  return e.get<uint8_t>(task + 0x16) ? 480 : 0;
}

} // namespace flanker::simulation::detail
