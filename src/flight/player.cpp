#include "player.h"
#include <algorithm>
#include "flight/actuators.h"
#include "flight/airports.h"
#include "flight/controller.h"
#include "flight/detail/environment.h"
#include "flight/detail/navigation.h"
#include "flight/detail/player_probe.h"
#include "flight/terrain_queries.h"
#include "simulation/payloads.h"

namespace flanker::flight {

struct player::implementation {
  implementation(game_data const &data, data_tables const &image)
    : data{data},
      environment{image},
      guidance{image},
      terrain{data.terrain},
      airfields{image} {
  }
  game_data const &data;
  detail::player_state aircraft;
  detail::environment environment;
  detail::environment guidance;
  std::vector<waypoint> route;
  uint16_t navigation_actions{0};
  static uint32_t constexpr route_address{0x20f00000};

  state_record navigation_record() {
    return state_record{std::span{guidance.blocks.at(0x481b58)}.subspan(0x482090 - 0x481b58, 0x4c)};
  }

  void navigation_inputs() {
    auto &n{guidance};
    auto &block{n.blocks.at(0x481b58)};
    std::copy(aircraft.data.begin(), aircraft.data.end(), block.begin() + 0x481d50 - 0x481b58);
    for(uint32_t a : {0x481d28U, 0x481d34U}) {
      n.put(a, environment.get(a));
    }
    n.put<uint16_t>(0x481b58, automatic.enabled);
    n.put<uint16_t>(0x481b5a, automatic.active);
    n.put<int16_t>(0x481b5c, automatic.bank_gain);
    n.put<int16_t>(0x481b5e, automatic.pitch_gain);
    n.put<int16_t>(0x481b60, automatic.target_pitch);
    n.put<int16_t>(0x481b62, automatic.target_bank);
    for(uint32_t i{0}; i < 4; ++i) {
      n.put<int16_t>(0x481b68 + i * 2, automatic.correction[i]);
      n.put<int16_t>(0x481b70 + i * 2, automatic.output[i]);
    }
    n.put(0x481b78, automatic.target_altitude);
  }

  void navigation_outputs() {
    auto const &n{guidance};
    automatic.enabled = n.get<uint16_t>(0x481b58);
    automatic.target_pitch = n.get<int16_t>(0x481b60);
    automatic.target_bank = n.get<int16_t>(0x481b62);
    for(uint32_t i{0}; i < 4; ++i) {
      automatic.correction[i] = n.get<int16_t>(0x481b68 + i * 2);
    }
    aircraft.put<int16_t>(0xff, n.get<int16_t>(0x481e4f));
    environment.put(0x481d28, n.get(0x481d28));
    environment.put(0x481d30, n.get(0x481d30));
    uint32_t const approach{n.get<uint32_t>(0x482094)};
    vector3i delta;
    for(uint32_t i{0}; i < 3; ++i) {
      delta[i] = narrow32(int64_t{aircraft.get(0x25 + i * 4)} - n.get(approach + 0x1c + i * 4));
    }
    environment.home_distance = approximate_distance(delta);
  }

  navigation_telemetry navigation_display() const {
    auto const &n{guidance};
    auto const block{std::span{n.blocks.at(0x481b58)}.subspan(0x482090 - 0x481b58, 0x4c)};
    binary_view const c{block};
    navigation_telemetry result{n.get(0x481d28), c.read<int8_t>(0xc), n.get<uint32_t>(0x481d30), c.read<uint16_t>(0),
      c.read<int16_t>(0xd), c.read<int16_t>(0xf), c.read<int16_t>(0x11), c.read<int16_t>(0x13), c.read<uint16_t>(0x15),
      c.read<int32_t>(0x17), c.read<int32_t>(0x1f), c.read<int16_t>(0x23), c.read<int16_t>(0x27), c.read<int16_t>(0x29),
      automatic.target_bank, automatic.target_altitude, aircraft.get<int16_t>(0xff), route};
    uint32_t const approach{c.read<uint32_t>(4)};
    for(uint32_t i{0}; i < 3; ++i) {
      result.airport_centre[i] = n.get(approach + i * 4);
      result.approach_point[i] = n.get(approach + 0x1c + i * 4);
    }
    return result;
  }

  void navigation_tick() {
    auto &n{guidance};
    navigation_inputs();
    auto c{navigation_record()};
    if(navigation_actions & 64) {
      n.put(0x481d28, 3);
      detail::next_navigation_mode(c, n);
    }
    if(navigation_actions & 2) {
      detail::next_navigation_mode(c, n);
    }
    n.put<uint16_t>(0x462a30, n.get<uint16_t>(0x462a30) | (navigation_actions & 32));
    navigation_actions = 0;
    if(aircraft.get(0x1d8) == 0 && automatic.active) {
      automatic.active = 2;
      environment.put(0x481d34, environment.get(0x481d34) & ~0x180);
      n.put(0x481d34, environment.get(0x481d34));
    }
    detail::update_navigation(c, n);
    navigation_outputs();
  }

  terrain_queries terrain;
  airports airfields;
  controller automatic;
  flight::actuators animation;
  actuator_values limits;
  std::array<std::array<int32_t, 3>, 4> actuator_coefficients;
  int32_t tick{0};
  int32_t start_time{0};
  int32_t cloud_type{0};
  int32_t cloud_base{0};
  uint32_t weather_seed{0};
  uint16_t model{68};
  std::vector<int16_t> stores;
  bool impacted{false};

  void sync_actuators() {
    auto &p{aircraft};
    p.put<uint16_t>(0x107, animation.desired);
    p.put<uint16_t>(0x109, animation.changing);
    p.put(0x10b, animation.tick);
    for(size_t i{0}; i < animation.values.size(); ++i) {
      p.put<int16_t>(0x10f + i * 2, animation.values[i]);
    }
  }

  void apply_actuators() {
    auto &e{environment};
    animation.update(tick, limits);
    animation.changing &= 0x807f;
    sync_actuators();
    std::array<int32_t, 3> coefficients{};
    for(size_t i{0}; i < 4; ++i) {
      int16_t const amount{narrow16(divide(animation.values[i] * 16384, limits[i]))};
      for(size_t j{0}; j < 3; ++j) {
        coefficients[j] = narrow32(int64_t{coefficients[j]} + detail::scaled(actuator_coefficients[i][j], amount, 14));
      }
    }
    for(size_t i{0}; i < 3; ++i) {
      e.put(0x481d18 + static_cast<uint32_t>(i * 4), coefficients[i]);
    }
  }
};

player::player(game_data const &data, mission const &mission) : state{std::make_unique<implementation>(data, data.flight_tables(mission.mig29_mod))} {
  auto &s{*state};
  auto &p{s.aircraft};
  auto &e{s.environment};
  auto const &image{data.flight_tables(mission.mig29_mod)};
  e.motion.mig29_mod = mission.mig29_mod;
  auto const aircraft{std::ranges::find_if(mission.aircraft, [](aircraft_definition const &a){
    return std::ranges::find(a.skills, uint8_t{4}) != a.skills.end() && !a.route.empty();
  })};
  if(aircraft == mission.aircraft.end()) {
    throw format_error{"mission has no player aircraft"};
  }
  s.start_time = binary_view{mission.header}.read<int32_t>(2);
  s.weather_seed = binary_view{mission.header}.read<uint32_t>(6);
  detail::aerodynamic_initialise(e);
  e.put(0x4643f8, 0x35314d46);
  e.put(0x464400, mission.header[14] & 1);
  weather_words weather{16384, 16384, 16384, 16384};
  for(auto const &record : mission.records) {
    if(record.kind == 10) {
      binary_view const raw{record.payload};
      for(size_t i{0}; i < weather.size(); ++i) {
        weather[i] = raw.read<int16_t>(i * 2);
      }
      weather = derive_weather(weather, data.trigonometry);
      s.cloud_type = raw.read<int32_t>(48);
      s.cloud_base = raw.read<int32_t>(40);
      break;
    }
  }
  for(size_t i{0}; i < weather.size(); ++i) {
    e.put<int16_t>(0x465770 + static_cast<uint32_t>(i * 2), weather[i]);
  }
  auto const limits{image.read(0x465948, 14)};
  auto const coefficients{image.read(0x463868, 48)};
  for(size_t i{0}; i < 7; ++i) {
    s.limits[i] = binary_view{limits}.read<int16_t>(i * 2);
  }
  for(size_t i{0}; i < 4; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      s.actuator_coefficients[i][j] = binary_view{coefficients}.read<int32_t>((i * 3 + j) * 4);
    }
  }
  if(aircraft->type >= 40) {
    throw format_error{"unrecognised aircraft type"};
  }
  auto const definition{image.read(0x4663e0 + static_cast<uint32_t>(aircraft->type < 14 ? aircraft->type : 0) * 99, 99)};
  if(aircraft->type == f15_aircraft_type) {
    e.configure_f15(data.editor_image, binary_view{definition}.read<int32_t>(0x3b));
  }
  s.model = aircraft->type < 14 ? static_cast<uint16_t>(binary_view{definition}.read<uint32_t>(0)) : static_cast<uint16_t>(aircraft->type + 0x141);
  auto position{aircraft->route.front().position};
  bool const ground{position[1] < 320};
  size_t const next{std::clamp(size_t{aircraft->initial_waypoint}, size_t{1}, std::max(size_t{1}, aircraft->route.size() - 1))};
  int32_t heading{0};
  if(aircraft->route.size() > 1) {
    int64_t const x{int64_t{aircraft->route[next].position[0]} - position[0]};
    int64_t const z{int64_t{aircraft->route[next].position[2]} - position[2]};
    int64_t largest{std::max(std::abs(x), std::abs(z))};
    unsigned shift{0};
    while(largest >= 16384) {
      largest >>= 1;
      ++shift;
    }
    heading = angle_atan2(narrow32(-z >> shift), narrow32(x >> shift), e.motion.atan) & 16383;
  }
  if(aircraft->route.front().command == 1) {
    auto const &airport{s.airfields.nearest(position)};
    position = airport.runway_start(data.trigonometry);
    heading = -airport.heading;
  }
  auto basis{identity_basis()};
  rotate(basis, 1, heading, data.trigonometry);
  p.set_basis(0x13, basis);
  p.put(0x8d, heading);
  p.put(0x91, aircraft->route.front().speed);
  if(ground) {
    position[1] = binary_view{definition}.read<int32_t>(0x3b);
  }
  p.set_vector(0x25, position);
  p.put(0x83, 80 << std::min(int{mission.header[38]}, 3));
  p.put<uint8_t>(0x12, aircraft->side);
  p.put<uint32_t>(0x87, (data.metadata.at(s.model & 511).flags & 0x7ff) | 0x37000);
  p.put(0x7f, s.model);
  vector3s velocity;
  for(size_t i{0}; i < 3; ++i) {
    velocity[i] = narrow16(basis[0][i] * narrow16(p.get(0x91)) >> 14);
  }
  p.set_vector(0x95, velocity);
  p.put<int16_t>(0xef, p.get(0x91));
  s.animation = actuators::initialise(ground ? 1 : 0, 0, s.limits);
  s.apply_actuators();
  simulation::weapon_catalogue const weapons{image};
  auto const loadout{simulation::payloads::load(aircraft->payloads, weapons)};
  auto const layout{image.read(binary_view{definition}.read<uint32_t>(0x5b), 2)};
  s.stores = loadout.visible_models(weapons, binary_view{layout}.read<uint16_t>(0));
  std::vector<detail::payload_load> payloads;
  for(auto const &[quantity, id] : aircraft->payloads) {
    if(!id) {
      continue;
    }
    auto const &weapon{weapons.at(id)};
    payloads.push_back({quantity, weapon.mass, weapon.drag});
  }
  detail::initialise_flight(p, e, static_cast<int32_t>(aircraft->fuel), payloads);
  input.throttle = e.get<int16_t>(0x462a3a);
  input.left_throttle = input.throttle;
  input.right_throttle = input.throttle;
  e.terrain_bound = [&s](detail::player_state const &p){return s.terrain.height_bound(p.vector<int32_t>(0x25));};
  auto const *airport{s.airfields.landing_surface(p.vector<int32_t>(0x25))};
  p.put(0x1e8, airport ? airport->identifier : 0);
  e.ground_invalid = [&s](detail::player_state const &p){
    auto const *airport{s.airfields.find(p.get<uint32_t>(0x1e8))};
    return !airport || airport->outside(p.vector<int32_t>(0x25));
  };
  e.landing_surface = [&s](detail::player_state const &p){
    auto const *airport{s.airfields.landing_surface(p.vector<int32_t>(0x25))};
    return airport ? static_cast<int32_t>(airport->identifier) : 0;
  };
  p.set_basis(0x31, p.basis(0x13));
  p.set_vector(0x43, p.vector<int32_t>(0x25));
  s.route = aircraft->route;
  if(s.route.empty() || s.route.size() > 32) {
    throw format_error{"player route exceeds the original 32-waypoint display"};
  }
  auto &n{s.guidance};
  n.blocks.clear();
  n.blocks.emplace(0x481b58, bytes(0x5a8));
  n.blocks.emplace(0x462a00, bytes(0x60));
  n.blocks.emplace(0x462b48, image.read(0x462b48, 0x28));
  n.blocks.emplace(0x463388, image.read(0x463388, 0x398));
  n.blocks.emplace(0x51afec, bytes(8));
  n.blocks.emplace(s.route_address, bytes(s.route.size() * 18));
  for(size_t i{0}; i < s.route.size(); ++i) {
    uint32_t const at{s.route_address + static_cast<uint32_t>(i) * 18};
    auto const &w{s.route[i]};
    for(uint32_t j{0}; j < 3; ++j) {
      n.put(at + j * 4, w.position[j]);
    }
    n.put<int16_t>(at + 12, w.speed);
    n.put<uint16_t>(at + 14, w.command);
    n.put<uint16_t>(at + 16, w.argument);
  }
  p.put<int16_t>(0xff, aircraft->initial_waypoint);
  p.put<int16_t>(0x101, static_cast<int64_t>(s.route.size()));
  p.put<uint32_t>(0x103, s.route_address);
  s.navigation_inputs();
  detail::initialise_navigation(s.navigation_record(), n);
  p.put<uint32_t>(0x1e8, n.get<uint32_t>(0x481f38));
  s.navigation_outputs();
}

player::~player() = default;

void player::main_tick() {
  auto &s{*state};
  auto &p{s.aircraft};
  auto &e{s.environment};
  if(s.impacted) {
    return;
  }
  ++s.tick;
  e.put(0x462b70, s.tick);
  e.events.clear();
  input.update();
  s.navigation_tick();
  controller_sample const sample{e.get<uint32_t>(0x481d34), e.get<uint32_t>(0x4820e0), p.get(0x29), p.get(0x1b2), p.get(0x1b6), p.get(0x1ec), p.get(0x1f4), p.get(0x91), p.get<int16_t>(0xf3), p.get<int16_t>(0xf7), p.get<int16_t>(0xeb), p.get<int16_t>(0x21e)};
  s.automatic.update(input, sample, e.motion.sine);
  std::array<int16_t, 4> const raw{input.pitch, input.roll, input.rudder, input.throttle};
  for(size_t i{0}; i < raw.size(); ++i) {
    e.put<int16_t>(0x462a34 + static_cast<uint32_t>(i * 2), raw[i]);
  }
  for(size_t i{0}; i < 4; ++i) {
    e.put<int16_t>(0x481b70 + static_cast<uint32_t>(i * 2), s.automatic.output[i]);
  }
  if((s.tick & 7) == 0) {
    bool const afterburner{e.get(0x463c84) > 4100};
    if(afterburner != ((s.animation.desired & 32) != 0)) {
      s.animation.change(afterburner ? actuator_change::set : actuator_change::clear, 32, s.tick, s.limits);
      s.sync_actuators();
    }
  }
  if(s.animation.changing) {
    s.apply_actuators();
  }
  int32_t const old_height_countdown{p.get(0x1cc)};
  p.put(0x1cc, old_height_countdown - 1);
  if(old_height_countdown < 1) {
    auto position{p.vector<int32_t>(0x25)};
    auto const direction{p.vector(0x21c)};
    position[0] = narrow32(int64_t{position[0]} + (direction[0] >> 5));
    position[2] = narrow32(int64_t{position[2]} + (direction[2] >> 5));
    int32_t const height{s.terrain.height(position) >> 5};
    p.put(0x1be, std::max(height, 0));
    p.put(0x1cc, height < 1 ? 16 : 2);
  }
  detail::preparation(p, e);
  if(p.get(0x1ba) < 0) {
    e.impact();
    s.impacted = true;
  } else {
    s.impacted = detail::dynamics(p, e) == 2;
  }

}

void player::movement_step() {
  auto &s{*state};
  if(s.impacted) {
    return;
  }
  auto motion{s.environment.motion};
  motion.side_coefficient = s.environment.get(0x463ca8);
  motion.rudder = s.automatic.output[2];
  motion.ground_height = s.environment.get(0x463b84);
  motion.ground_origin = s.environment.get(0x463b88);
  detail::movement(s.aircraft, motion);
  s.aircraft.set_basis(0x31, s.aircraft.basis(0x13));
  s.aircraft.set_vector(0x43, s.aircraft.vector<int32_t>(0x25));
}

void player::action(player_action const action) {
  auto &s{*state};
  auto &p{s.aircraft};
  auto &e{s.environment};
  switch(action) {
  case player_action::navigation:
    s.navigation_actions |= 64;
    break;
  case player_action::navigation_mode:
    s.navigation_actions |= 2;
    break;
  case player_action::next_waypoint:
    s.navigation_actions |= 32;
    break;
  case player_action::gear:
    if(p.get(0x1d8) && (!(s.animation.desired & 1) ? p.get(0x30c) < 1800 : !(e.get(0x4820e0) & 16))) {
      s.animation.change(actuator_change::toggle, 1, s.tick, s.limits);
    }
    break;
  case player_action::flaps:
  case player_action::airbrake:
    if(!(e.get(0x4820e0) & 16)) {
      s.animation.change(actuator_change::toggle, action == player_action::flaps ? 2 : 4, s.tick, s.limits);
    }
    break;
  case player_action::cobra:
    {
    int32_t const pressure{p.get(0x30c)};
    if(p.get(0x1d8) == 1 && pressure > 500 && pressure < 1200 && p.get<int16_t>(0xf1) < 3481 && !(e.get(0x481d34) & 0x180) && !(e.get(0x4820e0) & 0xc0)) {
      int32_t const amount{divide(pressure * 20, p.get(0x91))};
      e.put(0x46244c, amount);
      p.put(0x1d8, 5);
      p.put(0x1ec, amount);
      p.put(0x1d0, 0);
      e.put(0x465964, 0);
    }
    break;
  }
  case player_action::autopilot:
  case player_action::altitude_hold:
    {
    int32_t const bit{action == player_action::autopilot ? 128 : 256};
    int32_t const other{bit == 128 ? 256 : 128};
    if(!(e.get(0x481d34) & other)) {
      bool const active{(e.get(0x481d34) & bit) != 0};
      s.automatic.active = active ? 2 : 1;
      e.put(0x481d34, e.get(0x481d34) ^ bit);
    }
    break;
  }
  }
  s.sync_actuators();
}

void player::wheel_brakes(bool const held) {
  state->environment.put(0x481d24, held ? 2048 : 0);
}

player_telemetry player::telemetry() const {
  auto const &p{state->aircraft};
  auto const &e{state->environment};
  return {p.vector<int32_t>(0x25), p.basis(0x13), p.get(0x91), p.get(0x300), p.get(0x1ba), p.get(0x8d), p.get(0x1b2), p.get(0x1b6), e.get(0x463c80), p.get<int16_t>(0xf1), p.get<int16_t>(0x2f6), {e.get(0x463c84), e.get(0x463c88)}, state->animation.values, p.get(0x1d8), state->model, e.get<uint32_t>(0x481d34), state->impacted, p.get<int16_t>(0xef), p.get<int16_t>(0xeb), p.get<int16_t>(0xed), p.vector(0x95), p.vector(0xf3), p.vector(0x2fa), p.basis(0x21c), {e.get(0x463c8c), e.get(0x463c90)}, p.get(0x304), p.get(0x1c2), static_cast<uint16_t>(state->animation.desired ^ ((state->tick & 2) ? state->animation.changing & 0x7f : 0)), p.get(0x33a), p.get<int16_t>(0x2f8), p.vector(0x2dc), p.basis(0x23a), state->navigation_display(), narrow32(int64_t{state->start_time} + state->tick), state->cloud_type, state->cloud_base, state->weather_seed, {p.get<uint32_t>(0x87), p.get<uint16_t>(0xf9), state->animation.desired, p.get<uint8_t>(0x12), p.get<uint8_t>(0xea), {e.get<int16_t>(0x481b72), e.get<int16_t>(0x481b70), e.get<int16_t>(0x481b74)}, e.get(0x463824), false, state->stores}};
}

int32_t player::ticks() const {
  return state->tick;
}

detail::player_snapshot detail::player_probe::snapshot(player const &player) {
  auto const &s{*player.state};
  auto blocks{s.environment.blocks};
  for(auto const &[address, length] : std::array<std::array<uint32_t, 2>, 6>{{{0x462b48, 0x28}, {0x463388, 0x398}, {0x481b58, 24}, {0x482090, 76}, {0x51afec, 8}, {s.route_address, static_cast<uint32_t>(s.route.size() * 18)}}}) {
    bytes b(length);
    for(uint32_t i{0}; i < length; ++i) {
      b[i] = s.guidance.get<uint8_t>(address + i);
    }
    blocks.emplace(address, std::move(b));
  }
  auto &controller{blocks.at(0x481b58)};
  state_record c{controller};
  c.put<uint16_t>(0, s.automatic.enabled);
  c.put<uint16_t>(2, s.automatic.active);
  c.put<int16_t>(4, s.automatic.bank_gain);
  c.put<int16_t>(6, s.automatic.pitch_gain);
  c.put<int16_t>(8, s.automatic.target_pitch);
  c.put<int16_t>(10, s.automatic.target_bank);
  for(size_t i{0}; i < 4; ++i) {
    c.put<int16_t>(16 + i * 2, s.automatic.correction[i]);
  }
  state_record{blocks.at(0x481b70)}.put(8, s.automatic.target_altitude);
  state_record{blocks.at(0x462a30)}.put<uint16_t>(0, s.guidance.get<uint16_t>(0x462a30));
  return {s.tick, player.input, s.automatic, s.animation, s.aircraft, std::move(blocks), s.environment.events};
}

} // namespace flanker::flight
