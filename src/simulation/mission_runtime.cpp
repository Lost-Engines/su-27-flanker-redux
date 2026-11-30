#include "mission_runtime.h"
#include <algorithm>
#include "flight/detail/approach.h"
#include "render/detail/tactical_map.h"
#include "render/lighting.h"
#include "simulation/detail/mission_rules.h"
#include "simulation/detail/mission_runtime_state.h"
#include "simulation/detail/presentation.h"
#include "simulation/detail/temporary_state.h"
#include "simulation/mission_preparation.h"

namespace flanker::simulation {
using flanker::simulation::detail::construct_aircraft;
using flanker::simulation::detail::construct_surface_component;
using flanker::simulation::detail::initialise_mission_rules;
using flanker::simulation::detail::place_surface;
using flanker::simulation::detail::surface_unit;

namespace {
// Redux tracks use length-prefixed FM records. 'WS' holds the waypoint steering
// mode. Older Redux tracks with an empty 'AC' record used extra terrain clearance.
constexpr uint16_t waypoint_steering_record{0x5357};
constexpr uint16_t legacy_clearance_record{0x4341};
bool is_clearance_record(mission_record const &r) {
  return r.kind == legacy_clearance_record && r.payload.empty();
}
std::optional<flight::waypoint_steering> recorded_steering(mission const &source) {
  auto const r{std::ranges::find(source.records, waypoint_steering_record, &mission_record::kind)};
  if(r == source.records.end()) return std::nullopt;
  if(r->payload.size() != 1 || r->payload.front() > static_cast<uint8_t>(flight::waypoint_steering::windows)) {
    throw format_error{"invalid waypoint steering in recording"};
  }
  return static_cast<flight::waypoint_steering>(r->payload.front());
}
}

mission_runtime::implementation::implementation(game_data const &data, mission const &scenario, flight::controls &input, bool const replay, uint8_t const detail, std::optional<mission_network> online, int const fragment_multiplier)
  : data{data},
    scenario{replay ? scenario : prepare_live_mission(scenario, data.trigonometry)},
    input{input},
    e{data.image},
    weapons{data.image},
    online{std::move(online)},
    network_codec{e, data.trigonometry, angles},
    network_actors{e, network_codec, network_outbox},
    network_commands{e, network_actors},
    network_clock{e},
    network_flow{e, network_codec, network_actors, network_commands, network_clock, network_outbox},
    network_actions{e, network_outbox},
    terrain{data.terrain},
    airports{data.image},
    scenery{e, data, terrain},
    history{e, scenery, data.trigonometry},
    collision{e, terrain},
    tasks{e},
    special_tasks{e},
    player{e, data, weapons},
    sensors{e},
    deployment{e},
    surface_sensors{e, angles},
    surface_weapons{e},
    damage{e, scenery, airports},
    explosions{e},
    destruction{e},
    fragments{fragment_multiplier},
    ejection{e, data.trigonometry, angles},
    spawner{e, data, weapons},
    appearance{data, e},
    keys{e},
    head{e, data.trigonometry, scenario.showcase == demo_edition::windows} {
  if(this->online && (scenario.showcase != demo_edition::none || scenario.flight_model != flight::model::retail)) {
    throw format_error{"multiplayer requires the retail flight model"};
  }
  e.showcase = scenario.showcase;
  e.steering_override = scenario.steering_override;
  if(!e.steering_override) {
    e.steering_override = replay ? recorded_steering(scenario) : flight::waypoint_steering::dos;
  }
  e.terrain_relative_routes = replay && scenario.showcase == demo_edition::none && std::ranges::any_of(scenario.records, is_clearance_record);
  ground_detail = detail & 3;
  auto const raw{data.image.read(0x462658, angles.size() * 2)};
  for(size_t i{0}; i < angles.size(); ++i) {
    angles[i] = binary_view{raw}.read<uint16_t>(i * 2);
  }
  // Load original constants and zero-initialised globals as data, never machine code.
  e.blocks.clear();
  e.blocks.emplace(0x462000, data.image.read(0x462000, 0xb9024));
  for(auto const &[model, name] : data.registry) {
    auto const &m{data.metadata.at(model)};
    auto const p{0x47e9a8 + model * 18U};
    e.put<int16_t>(p + 4, m.radius);
    e.put<int16_t>(p + 6, m.field_02);
    e.put<int16_t>(p + 8, m.maximum_distance);
    e.put<uint16_t>(p + 10, m.flags);
    for(uint32_t j{0}; j < 6; ++j) {
      e.put<uint8_t>(p + 12 + j, m.remaining[j]);
    }
    e.put<uint8_t>(p + 15, data.model_resources.at(name + ".ssh").at(7));
    for(uint32_t j{0}; j < 3; ++j) {
      e.put<int16_t>(std::array<uint32_t, 3>{0x480330, 0x4808e0, 0x480608}[j] + model * 2U, m.extents[j]);
    }
  }
  if(e.showcase != demo_edition::none) {
    binary_view const tables{e.dos_demo() ? data.demo_world_tables : data.windows_world_tables};
    tables.require(tables.string(0, 8) == (e.dos_demo() ? "D95WRL01" : "W95WRL01"), "invalid demo world tables");
    binary_reader reader{tables};
    reader.take(8);
    auto const count{reader.read<uint32_t>()};
    for(uint32_t i{0}; i < count; ++i) {
      auto const address{reader.read<uint32_t>()};
      auto const length{reader.read<uint32_t>()};
      auto const values{reader.take(length)};
      auto output{e.mutable_bytes(address, length)};
      std::copy(values.begin(), values.end(), output.begin());
    }
    reader.done();
    weapons.refresh(e);
  }
  fragments.load_wreckage_models(e);
  // Native stack records must not consume persistent actor addresses each tick.
  e.allocate_temporary = [this](size_t size){
    if(!size || size > 65536) {
      throw format_error{"invalid temporary mission record"};
    }
    uint32_t p{0x2ff00000};
    for(auto it{e.blocks.lower_bound(p)}; it != e.blocks.end() && p + size > it->first; ++it) {
      p = (it->first + static_cast<uint32_t>(it->second.size()) + 15) & ~15U;
    }
    if(p + size > 0x30000000) {
      throw format_error{"temporary mission arena exhausted"};
    }
    e.blocks.emplace(p, bytes(size));
    return p;
  };
  if(replay) {
    if(data.uses_legacy_terrain() != (scenario.format == "FM10")) {
      throw format_error{"recording requires its original terrain variant"};
    }
    playback.emplace(decode_recording(scenario.recording));
  }
  if(scenario.flight_model != flight::model::retail) {
    player.environment.select_model(scenario.flight_model, data.demo_flight_model);
  }
  connect();
  connect_combat();
  connect_input();
  initialise();
  connect_network();
}

int32_t mission_runtime::implementation::random(uint16_t const bound) {
  auto const value{e.get<uint32_t>(0x465768) * 0x15a4e35U + 1U};
  e.put<uint32_t>(0x465768, value);
  return static_cast<int32_t>(((value >> 16) & 32767U) * bound >> 15);
}
void mission_runtime::implementation::record(runtime_event::kind const type, std::initializer_list<int32_t> values) {
  runtime_event result{type, e.get(0x462b70), {}};
  if(values.size() > result.values.size()) {
    throw format_error{"oversized mission presentation event"};
  }
  std::copy(values.begin(), values.end(), result.values.begin());
  events.push_back(result);
}
uint32_t mission_runtime::implementation::allocate_actor(size_t const size) {
  auto const actor{e.allocate(size)};
  e.put(actor + 4, 0x1c42);
  return actor;
}
uint32_t mission_runtime::implementation::make_task(uint32_t const type, size_t const size, uint32_t const delay) {
  auto const task{e.allocate(size)};
  e.put<uint32_t>(task, type);
  tasks.schedule(task, delay);
  return task;
}
void mission_runtime::implementation::register_side(uint8_t const side) {
  auto const address{0x468fd0 + (side & 7U) * 4};
  if(e.get<uint32_t>(address)) {
    return;
  }
  auto const country{e.allocate(885)};
  e.put<uint8_t>(country, side);
  e.put<uint32_t>(address, country);
  auto const task{make_task(0x45ec00, 16, 168)};
  e.put<uint32_t>(task + 12, country);
}

void mission_runtime::implementation::initialise() {
  e.put(0x4645e0, 1);
  e.put(0x4659c8, ground_detail);
  e.put(0x483108, 4);                                                          // Initial 16 km HDD scale.
  e.put(0x482860, 0);
  e.put(0x462b7c, 0);
  e.put(0x462bac, 5);
  e.put<uint16_t>(0x462ba8, 1);                                                // Original timer startup, 0x416c30.
  e.put<uint32_t>(0x465de4, e.allocate(12));
  guard = e.allocate(4);
  // 0x419810 calls 0x41c8c0 before loading a mission. Damage to a runway
  // uses its approach record even when no aircraft has requested an approach.
  for(auto const &airport : airports.entries) {
    flight::detail::prepare_approach(e, airport.identifier, data.trigonometry);
  }
  // Static initialiser 0x450230 stores the wire ID in each weapon definition.
  for(uint16_t id{1}; id < 69; ++id) {
    e.put<uint8_t>(weapons.at(id).address, id);
  }
  construct_aircraft(e, player_address, 0x4663e0);
  e.put<uint32_t>(player_address, 0x45e0e8);
}

void mission_runtime::implementation::populate(bool const client) {
  flight_log.header = scenario.header;
  flight_log.title = scenario.title;
  if(!client) {
    for(uint32_t i{0}; i < scenario.header.size(); ++i) {
      e.put<uint8_t>(0x482360 + i, scenario.header[i]);
    }
  }
  uint32_t version{0x35314d46};
  if(playback) {
    version = 0;
    for(size_t j{0}; j < 4; ++j) {
      version |= uint32_t{static_cast<uint8_t>(scenario.format.at(j))} << (8 * j);
    }
  }
  // 0x42adf2: older recordings use the coarse camera clock and render-time
  // extrapolation, rather than advancing the camera between stationary poses.
  e.put<uint8_t>(0x462b9c, version < 0x35314d46);
  e.put<uint32_t>(0x4643f8, version);
  if(!client) {
    initialise_mission_rules(e);
  }
  start_tick = e.get<uint32_t>(0x462b70);
  if(playback) {
    e.put<uint16_t>(0x464404, e.get<uint16_t>(0x464404) | 1);
  }
  // 0x42ac20 dispatches records in file order. Aircraft can launch immediately,
  // so moving ground units or weather ahead of them changes the initial world.
  size_t flight_index{0};
  for(auto const &r : scenario.records) {
    if(client && r.kind != 1) {
      continue;
    }
    if(r.kind == 1) {
      if(flight_index < scenario.aircraft.size()) {
        spawner.prepare(e.allocate(26), scenario.aircraft[flight_index++]);
      }
    } else if(r.kind == 2) {
      surface(r.payload);
    } else if(r.kind == 21 || r.kind == 22) {
      history.load(r);
    } else if(r.kind == 8) {
      special_tasks.load_failure(e.allocate(18), r.payload);
    } else if(r.kind == 12) {
      special_tasks.load_target(e.allocate(25), r.payload);
    } else if(r.kind == 30) {
      auto const end{std::ranges::find(r.payload, uint8_t{0})};
      if(r.payload.size() != 11 || end == r.payload.end()) {
        throw format_error{"invalid mission player callsign"};
      }
      // 0x42b69b replaces the optional actor label, including an empty callsign.
      auto const size{static_cast<size_t>(end - r.payload.begin()) + 1};
      e.blocks.erase(e.get<uint32_t>(player_address + 0x17d));
      auto const label{e.allocate(size)};
      std::copy_n(r.payload.begin(), size, e.mutable_bytes(label, size).begin());
      e.put<uint32_t>(player_address + 0x17d, label);
    } else if(r.kind == 10) {
      if(r.payload.size() != 52) {
        throw format_error{"invalid mission weather record"};
      }
      // The editor has already derived the atmosphere words. The flight loader
      // copies them verbatim, including authored values in older missions.
      std::ranges::copy(r.payload, e.mutable_bytes(0x465770, 52).begin());
      std::ranges::copy(r.payload, e.mutable_bytes(0x4657a8, 52).begin());
      e.put<uint8_t>(0x464440, 1);
      if(e.get<int16_t>(0x4657a0) == 1) {
        e.put(0x465798, std::clamp(e.get(0x465798), 64000, 128000));
      }
    }
  }
  if(client) {
    // 0x42a910 writes the host header and only the aircraft records to replay.
    std::ranges::copy(e.read_bytes(0x482360, 39), scenario.header.begin());
    flight_log.header = scenario.header;
    scenario.records.erase(std::remove_if(scenario.records.begin(), scenario.records.end(), [](auto const &r){return r.kind != 1;}), scenario.records.end());
    recorder = input_recorder{};
  }
  // Programmatically authored flights may have no original record slots yet.
  while(flight_index < scenario.aircraft.size()) {
    spawner.prepare(e.allocate(26), scenario.aircraft[flight_index++]);
  }
  // The camera table starts in Outside. Spawning a player selects the cockpit.
  e.put<uint32_t>(0x465970, e.get<uint32_t>(0x46596c));
  e.put<int16_t>(0x48149e, 176);
  e.put<uint8_t>(0x4659b0, 1);
  head.select(0);
  flanker::detail::tactical_map_state{e}.reset();
  for(uint32_t j{0}; j < 5; ++j) {
    e.put<uint8_t>(0x484e46 + j, std::array<int, 5>{7, 13, 14, 12, 3}[j]);
  }
  e.put<uint8_t>(0x4cfe4b, 2);
  // Establish the opening view before the first scheduled flights take off.
  find_observer_subject();
  if(!online || online->slot) {
    tasks.advance();
  }
  input.throttle = e.get<int16_t>(0x462a3a);
  input.left_throttle = input.throttle;
  input.right_throttle = input.throttle;
}

void mission_runtime::implementation::surface(std::span<uint8_t const> descriptor) {
  if(descriptor.size() != 21) {
    throw format_error{"invalid mission surface record"};
  }
  std::array<uint8_t, 21> adjusted;
  std::ranges::copy(descriptor, adjusted.begin());
  binary_view const raw{adjusted};
  if(raw.read<uint16_t>(0) & 128) {
    history.restore_surface(adjusted);
    return;
  }
  if(adjusted[3] == 255) {
    auto const a{allocate_actor(191)};
    scenery.construct(a, raw.read<uint16_t>(19), adjusted);
    place_surface(e, a, adjusted, data.trigonometry);
    e.register_actor(a);
    return;
  }
  if(adjusted[3] >= 30) {
    throw format_error{"unknown surface definition"};
  }
  if(raw.read<uint16_t>(0) & 64) {
    if(!random(8)) {
      return;
    }
    adjusted[18] = static_cast<uint8_t>(random(adjusted[18] + 1));
  }
  adjusted[18] = std::max(scenario.header[12], std::min(adjusted[18], scenario.header[13]));
  register_side(adjusted[2]);
  auto const definition{0x468b90 + adjusted[3] * 36U};
  auto const flags{e.get<uint16_t>(definition + 18)};
  if(flags & 16) {
    auto const a{allocate_actor(303)};
    construct_surface_component(e, scenery, surface_sensors, surface_weapons, data.trigonometry, a, definition, adjusted, true);
    e.register_actor(a);
  }
  auto const kind{flags & 15};
  if(kind == 1) {
    auto const a{allocate_actor(251)};
    surface_unit{e, a, data.trigonometry, scenery, surface_sensors, surface_weapons}.initialise(definition, adjusted);
    e.register_actor(a);
  } else if(kind >= 2 && kind <= 7) {
    std::array<size_t, 6> const sizes{259, 463, 223, 407, 427, 223};
    auto const a{allocate_actor(sizes[static_cast<size_t>(kind - 2)])};
    construct_surface_component(e, scenery, surface_sensors, surface_weapons, data.trigonometry, a, definition, adjusted, false);
    e.register_actor(a);
  } else {
    throw format_error{"unknown mission surface class"};
  }
}

void mission_runtime::implementation::step() {
  if(playback_complete || (online && !(e.get<uint8_t>(0x482860) & 4))) {
    return;
  }
  if(!fine) {
    if(playback) {
      bool const more{playback->apply(e.get<uint32_t>(0x462b70) - start_tick, [&](uint8_t code){keys.event(code);})};
      for(uint32_t j{0}; j < 6; ++j) {
        e.put<int16_t>(0x462a30 + j * 2, playback->controls[j]);
      }
      e.put<int16_t>(0x481c04, playback->controls[6]);
      e.put<int16_t>(0x481c06, playback->controls[7]);
      input.pitch = playback->controls[2];
      input.roll = playback->controls[3];
      input.rudder = playback->controls[4];
      read_input();
      if(!more) {
        playback_complete = true;
        e.put<uint16_t>(0x462ba8, 0);
        e.put(0x47bac0, 7);
        return;
      }
    } else {
      // 0x438451 gates device polling and trim accumulation after pilot loss.
      if(e.get(0x481dd3) > 0 && !(e.get<uint8_t>(0x463821) & 128)) {
        if(stick) {
          input.update_joystick(stick_profile, *stick);
          e.put<uint16_t>(0x462a32, flight::merge_joystick_buttons(e.get<uint16_t>(0x462a32), e.get<uint16_t>(0x462a54), stick->buttons));
          e.put<uint16_t>(0x462a54, stick->buttons);
        } else {
          input.update();
        }
        keys.latch();
        e.put<int16_t>(0x462a34, input.pitch);
        e.put<int16_t>(0x462a36, input.roll);
        e.put<int16_t>(0x462a38, input.rudder);
        e.put<int16_t>(0x462a3a, input.throttle);
        e.put<int16_t>(0x462a3c, input.trim_roll);
        e.put<int16_t>(0x462a3e, input.trim_pitch);
        e.put<int16_t>(0x462a40, input.trim_rudder);
      }
      recorded_controls values;
      for(uint32_t j{0}; j < 6; ++j) {
        values[j] = e.get<int16_t>(0x462a30 + j * 2);
      }
      values[6] = e.get<int16_t>(0x481c04);
      values[7] = e.get<int16_t>(0x481c06);
      recorder.controls(values);
    }
    while(!incoming_packets.empty()) {
      auto packet{std::move(incoming_packets.front())};
      incoming_packets.pop_front();
      receive_network(static_cast<uint8_t>(packet.first), e.get<uint32_t>(0x462b88), packet.payload);
    }
    tasks.advance();
    e.main_tick(guard);
    if(e.showcase == demo_edition::windows && e.get<uint32_t>(0x46596c) == 0x51ae94 &&
       ((e.get<uint8_t>(0x4631b4) & 7) || e.get<uint32_t>(0x481420))) {
      head.follow();
    }
    fragments.advance(terrain);
    if(scenario.flight_model == flight::model::dos_demo && e.get<uint32_t>(0x4643f8) >= 0x35314d46 && (e.get<uint32_t>(player_address + 0x87) & 0x4000)) {
      player.movement_step(false);
    }
    input.pitch = e.get<int16_t>(0x462a34);
    if(!playback) {
      recorder.tick();
    }
  }
  if(e.get<uint32_t>(0x4643f8) > 0x32314d46) {
    auto cursor{e.get<uint32_t>(0x482450)};
    while(auto const a = e.next_actor(cursor, 0x4000)) {
      move_actor(a);
    }
  }
  if(e.get<uint32_t>(0x46596c) != e.get<uint32_t>(0x465970)) {
    keys.switch_camera();
  }
  // October's damage flash and G effects share this accumulator. Its observed
  // decay takes four filter steps every three mission ticks. Keep that rate
  // when interpolating the demo at a higher display refresh.
  if(e.showcase == demo_edition::windows && ((int64_t{e.get(0x462b70)} - start_tick - 1) * 8 + fine) % 6 == 2) {
    auto const load{e.get<int16_t>(0x482046)};
    auto const cockpit_load{load ? load : int16_t{1}};
    auto const input_load{e.get<uint32_t>(0x465970) == 0x51ae94 ? cockpit_load : int16_t{2}};
    e.put(0x463d08, palette_effects::filter_load(e.get(0x463d08), input_load));
  }
  fine = static_cast<uint8_t>((fine + 1) & 7);
  if(online && !network_driven) {
    ++network_elapsed;
    e.put<uint64_t>(0x462b88, static_cast<int64_t>(network_time_base + network_elapsed * 1000 / 128));
  }
}

mission_runtime::mission_runtime(game_data const &data, mission const &scenario, bool const replay, uint8_t const detail, std::optional<mission_network> online, int const fragment_multiplier)
  : state{std::make_unique<implementation>(data, scenario, input, replay, detail, std::move(online), fragment_multiplier)} {
  auto &s{*state};
  if(!s.online || !s.online->slot) {
    s.populate();
  }
  if(s.online) {
    if(!s.online->slot) {
      s.e.put<uint8_t>(0x482860, 0x17);
      s.tasks.advance();
    }
    s.network_time_base = s.e.get<uint64_t>(0x462b88);
    s.network_wall_base = s.online->milliseconds();
  }
  if(replay && scenario.network_slot) {
    s.e.put<uint8_t>(0x482860, s.e.get<uint8_t>(0x482860) | 16);
    if(*scenario.network_slot) {
      s.playback->initial_network_packets([&]{return (s.e.get<uint8_t>(0x482860) & 4) != 0;});
    }
    s.e.put<uint8_t>(0x482860, (s.e.get<uint8_t>(0x482860) & ~4U) | 32);
    s.start_tick = s.e.get<uint32_t>(0x462b70);
  }
}
mission_runtime::~mission_runtime() = default;
debrief_log const &mission_runtime::debrief() const {
  return state->flight_log;
}
bool mission_runtime::replaying() const {
  return state->playback.has_value();
}
bool mission_runtime::replay_finished() const {
  return state->playback_complete;
}
bool mission_runtime::can_take_control() const {
  return state->playback && !state->playback_complete && !state->scenario.network_slot && !state->playback->has_network_packets();
}
void mission_runtime::take_control() {
  if(!can_take_control()) {
    throw format_error{"this recording cannot be taken over"};
  }
  auto &s{*state};
  auto &e{s.e};
  // 0x437de0 closes playback without reloading the mission or changing its
  // recorded physics version. Keep the current controls and selected view.
  e.put<uint16_t>(0x464404, (e.get<uint16_t>(0x464404) & 0x1000) ? 0x1001 : 0);
  s.playback.reset();
  s.host_modifiers = 0;
  s.keys.release_all();
  s.read_input();
  s.input.pitch = e.get<int16_t>(0x462a34);
  s.input.roll = e.get<int16_t>(0x462a36);
  s.input.rudder = e.get<int16_t>(0x462a38);
  // A fresh FM15 input stream cannot reproduce the already-played legacy
  // segment. Tactical situation saves remain available after takeover.
  s.recording_interrupted = true;
  resume();
}

bool mission_runtime::can_save_recording() const {
  return !state->recording_interrupted && state->scenario.showcase == demo_edition::none;
}
mission mission_runtime::recorded_mission() const {
  if(!can_save_recording()) {
    throw format_error{"this flight cannot be exported as a new recording; save a situation instead"};
  }
  auto result{state->scenario};
  if(!state->playback) {
    result.format = "FM15";
    result.recording_source.clear();
    result.recording = state->recorder.finish();
    if(state->online) {
      result.network_slot = state->online->slot;
    }
  }
  std::erase_if(result.records, [](mission_record const &r){return r.kind == waypoint_steering_record || is_clearance_record(r);});
  if(state->e.terrain_relative_routes) result.records.push_back({legacy_clearance_record, {}});
  if(auto const steering = state->e.steering_override) {
    result.records.push_back({waypoint_steering_record, {static_cast<uint8_t>(*steering)}});
  }
  result.steering_override.reset();
  return result;
}
void mission_runtime::step() {
  state->step();
}
void mission_runtime::key(uint32_t const raw) {
  auto const code{static_cast<uint8_t>(raw)};
  auto &s{*state};
  if(s.playback) {
    auto const modifier{[&](uint8_t down, uint8_t up, uint32_t bit){
      if(code == down) {
        s.host_modifiers |= bit;
        return true;
      }
      if(code == up) {
        s.host_modifiers &= ~bit;
        return true;
      }
      return false;
    }};
    if(modifier(0x1d, 0x9d, 16) || modifier(0x38, 0xb8, 16) || modifier(0x6a, 0xea, 32) || modifier(0x75, 0xf5, 32) || modifier(0x2a, 0xaa, 1) || modifier(0x36, 0xb6, 2)) {
      return;
    }
    bool const view{recorded_view_key(code) || code == 0x57};
    if(!view && code != 1 && code != 0x1f && !((s.host_modifiers & 48) && (code == 0x10 || code == 0x1e))) {
      return;
    }
    if(view) {
      s.playback->manual_camera = true;
    }
    auto const saved{s.e.get<uint32_t>(0x462da0)};
    s.e.put<uint32_t>(0x462da0, s.host_modifiers);
    s.keys.event(code);
    s.e.put<uint32_t>(0x462da0, saved);
  } else {
    s.held_keys[code & 127] = !(code & 128);
    auto const modifiers{s.e.get<uint32_t>(0x462da0)};
    // The portable pause menu may resume this flight. Its exit commands must
    // not terminate a later replay of the continuing flight.
    if(code != 1 && !(code == 0x10 && (modifiers & 48))) {
      s.recorder.key(code, modifiers);
    }
    s.keys.event(code);
    s.read_input();
  }
}
bool mission_runtime::player_crashed() const {
  return player_present() && !(state->e.get<uint32_t>(detail::player_aircraft::address + 0x87) & 0x8000);
}
void mission_runtime::prepare_frame() {
  int16_t milliseconds{0};
  if(state->e.get<uint8_t>(0x462b9c) && ticks() > 0) {
    // The original compatibility timer clamps extrapolation to 20 ms (416bf9).
    milliseconds = static_cast<int16_t>(std::min(20, int(state->fine ? state->fine : 8) * 1000 / 128));
  }
  prepare_frame(milliseconds);
}

void mission_runtime::implementation::find_observer_subject() {
  // Retail 0x44bd8a selects the first viewable actor for an observer.
  // October 0x4038ec also repeats that search when the followed actor retires.
  auto const followed{e.get<uint32_t>(0x51ae7c)};
  if(!followed || (e.showcase == demo_edition::windows && !(e.get<uint32_t>(followed + 0x87) & 0x8000))) {
    for(auto a{e.get<uint32_t>(0x482450)}; a; a = e.get<uint32_t>(a + 8)) {
      if(e.get<uint32_t>(a + 0x87) & 0x10) {
        e.reference(0x51ae7c, a);
        break;
      }
    }
  }
}

void mission_runtime::prepare_frame(int16_t const elapsed_ms) {
  auto &e{state->e};
  // The DOS object renderer (0x2cba8) composes the current mission tick's
  // pose directly. Retail display poses can extrapolate between ticks.
  int16_t const milliseconds{e.dos_demo() ? int16_t{0} : elapsed_ms};
  state->find_observer_subject();
  auto const followed{e.get<uint32_t>(0x51ae7c)};
  if(followed && !(e.get<uint32_t>(followed + 0x87) & 0x8000)) {
    e.put<uint32_t>(0x465978, 0x484dc0);
    if(e.get<uint32_t>(0x46596c) == 0x51ae94) {
      e.put<uint32_t>(0x46596c, 0x484dc0);
      state->keys.switch_camera();
    }
  }
  e.put(0x462b98, milliseconds);
  detail::prepare_presentation(e, milliseconds);
}
void mission_runtime::prepare_cockpit() {
  if(state->e.showcase != demo_edition::windows &&
     ((state->e.get<uint8_t>(0x4631b4) & 7) || state->e.get<uint32_t>(0x481420))) {
    state->head.follow();
  }
}
void mission_runtime::release_keys() {
  if(state->playback) {
    state->host_modifiers = 0;
    return;
  }
  // Record synthetic releases when focus or the menu takes keyboard input.
  // Clear modifiers first, so ordinary flight-key releases are not read as trim.
  for(uint32_t code : {0x1dU, 0x38U, 0x6aU, 0x75U, 0x2aU, 0x36U}) {
    if(state->held_keys[code]) {
      key(code | 128U);
    }
  }
  if(state->e.get<uint32_t>(0x462da0) & 0x1000) {
    key(0x80);
  }
  for(uint32_t code{1}; code < 128; ++code) {
    if(state->held_keys[code]) {
      key(code | 128U);
    }
  }
  state->keys.release_all();
  state->read_input();
}
void mission_runtime::joystick(std::optional<flight::joystick_sample> sample, flight::joystick_profile const &profile) {
  if(state->playback) {
    return;
  }
  if(state->stick && !sample) {
    auto &e{state->e};
    e.put<uint16_t>(0x462a32, flight::merge_joystick_buttons(e.get<uint16_t>(0x462a32), e.get<uint16_t>(0x462a54), 0));
    e.put<uint16_t>(0x462a54, 0);
    input.pitch = input.trim_pitch;
    input.roll = input.trim_roll;
    input.rudder = input.trim_rudder;
  }
  state->stick = std::move(sample);
  state->stick_profile = profile;
}
bool mission_runtime::fast_forward() const {
  return state->e.get<uint8_t>(0x462ba0) != 0;
}
int mission_runtime::speed() const {
  return state->e.get<uint16_t>(0x462ba8);
}
void mission_runtime::pause() {
  state->keys.event(0x1f);
}
void mission_runtime::resume() {
  state->e.put<int16_t>(0x462ba8, 1);
  state->e.put(0x47bac0, 0);
}
void mission_runtime::command(uint16_t const actions, uint16_t const navigation) {
  auto &e{state->e};
  e.put<uint16_t>(0x462a30, e.get<uint16_t>(0x462a30) | actions);
  e.put<uint16_t>(0x462a32, e.get<uint16_t>(0x462a32) | navigation);
}
int32_t mission_runtime::ticks() const {
  return narrow32(state->e.get<uint32_t>(0x462b70) - state->start_tick);
}
uint8_t mission_runtime::substep() const {
  return state->fine;
}
bool mission_runtime::player_present() const {
  return state->e.get(0x462428) != 0;
}
detail::world_state const &mission_runtime::world() const {
  return state->e;
}
detail::world_state &mission_runtime::presentation_state() {
  return state->e;
}
std::vector<runtime_event> mission_runtime::take_events() {
  auto result{std::move(state->events)};
  state->events.clear();
  return result;
}

} // namespace flanker::simulation
