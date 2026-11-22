#include "mission_runtime_state.h"
#include "simulation/detail/mission_rules.h"
#include "simulation/detail/shared_contacts.h"
#include "simulation/detail/temporary_state.h"

namespace flanker::simulation {
void mission_runtime::implementation::connect_network() {
  auto const slot{online ? std::optional{online->slot} : playback ? scenario.network_slot : std::nullopt};
  if(slot && (*slot >= 16 || (online && playback))) {
    throw format_error{"invalid mission network configuration"};
  }
  if(online && (!online->send || !online->peer_active || !online->pending || !online->milliseconds || !online->service)) {
    throw format_error{"mission transport is not connected"};
  }
  network_flow.send = network_outbox.send = network_clock.send = [this](auto const &packet){
    if(online) {
      online->send(packet);
    }
  };
  network_flow.service = network_outbox.service = [this]{
    if(online) {
      online->service();
    }
  };
  network_flow.peer_active = [this](uint8_t peer){return online && online->peer_active(peer);};
  network_flow.pending = [this](uint8_t peer){return online ? online->pending(peer) : 0;};
  network_clock.platform_time = [this]{return online ? online->milliseconds() : e.get<uint32_t>(0x462b88);};
  network_clock.set_time = network_commands.set_time = [this](uint32_t time){set_network_time(time);};
  network_commands.broadcast_clock = [this]{network_clock.broadcast();};
  network_commands.reply_clock = [this](uint8_t peer){network_clock.reply(peer);};
  network_commands.accept_clock = [this](uint32_t time){network_clock.accept(time);};
  network_commands.host_left = [this]{record(runtime_event::kind::feedback, {10});};
  network_commands.reset_world = [this]{
    detail::initialise_mission_rules(e);
    start_tick = e.get<uint32_t>(0x462b70);
  };
  network_commands.seed_random = [this](uint32_t seed){e.put<uint32_t>(0x465768, seed);};
  network_commands.load_world = [this](uint32_t){populate(true);};
  network_commands.direct_damage = [this](uint32_t a, int16_t power, uint16_t source){damage.direct(a, power, source);};
  network_commands.area_damage = [this](auto const &p, int16_t power, int16_t radius, int16_t kind, uint16_t source){damage.area(p, power, radius, kind, source);};
  network_commands.create_scenery = [this](int16_t model, auto const &p, int16_t heading, uint8_t side){network::create_session_scenery(e, model, p, heading, side);};
  network_commands.mark_scenery = [this](auto const &p, uint8_t side){
    auto actor{ground_target(p, 96000, 8, 0)};
    if(auto const a = static_cast<uint32_t>(actor)) {
      e.put<uint8_t>(a + 18, side);
      e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x40000);
    }
  };
  network_commands.contact_log = [this](uint8_t side, uint32_t a, uint16_t flags){
    register_side(side);
    detail::report_shared_contact(e, angles, e.get<uint32_t>(0x468fd0 + (side & 7U) * 4), a, flags, surface_sensors.record_contact);
  };
  network_flow.schedule_contacts = [this](uint32_t delay, uint32_t repeat){
    auto const p{make_task(0x45e590, 16, delay)};
    e.put<uint32_t>(p + 12, repeat);
  };
  network_actors.connect_registry();
  network_actors.defer_activation = [this](uint16_t id, uint32_t delay){
    auto const p{make_task(0x45e580, 14, delay)};
    e.put<uint16_t>(p + 12, id);
  };
  network_actors.move_fine = [this](uint32_t a){move_actor(a);};
  network_actors.missile_trail = [this](uint32_t a){make_trail(a, 15, 0, 0, 3);};
  network_codec.attach_effect_trail = [this](uint32_t a){make_trail(a, 7, 4, 16, 3);};
  network_codec.select_ground_target = [this](uint32_t out, int32_t x, int32_t z){scenery.select_target(out, {x, 0, z}, 160, 0, 0);};
  spawner.network_slot = [this]{return online ? online->slot : scenario.network_slot.value_or(0);};
  special_tasks.record_target = [this](auto const &p, uint8_t side){network_actions.mark_scenery(p, side);};
  surface_sensors.record_contact = [this](int16_t id, uint8_t mask){
    record(runtime_event::kind::contact, {id, mask});
    network_actions.contact(id, mask);
  };
  explosions.network_retire = [this](uint16_t id){network_actions.retire(id);};
  explosions.network_direct_damage = [this](uint16_t id, int16_t power, uint16_t source){network_actions.direct_damage(id, power, source);};
  explosions.network_area_damage = [this](auto const &p, int16_t power, int16_t radius, int16_t kind, uint16_t source){network_actions.area_damage(p, power, radius, kind, source);};
  if(playback) {
    playback->packet = [this](recorded_packet const &p){receive_network(static_cast<uint8_t>(p.first), p.second, p.payload);};
  }
  if(!slot) {
    return;
  }
  network_clock.initialise();
  e.put<uint8_t>(0x482860, (online ? 1 : 8) | (*slot ? 0 : 2));
  e.put<uint16_t>(0x4645e8, *slot << 12);
  std::ranges::copy(scenario.header, e.mutable_bytes(0x482360, 39).begin());
  auto const length{std::min(scenario.title.size(), size_t{128})};
  auto const name{e.allocate(length + 1)};
  std::copy_n(scenario.title.begin(), length, e.mutable_bytes(name, length).begin());
  e.put<uint8_t>(name + static_cast<uint32_t>(length), 0);
  e.put<uint32_t>(0x464420, name);
}
void mission_runtime::implementation::set_network_time(uint32_t const milliseconds) {
  network_time_base = milliseconds;
  network_elapsed = 0;
  if(online) {
    network_wall_base = online->milliseconds();
  }
  e.put<uint64_t>(0x462b88, milliseconds);
  auto const fine_tick{narrow32(int64_t{milliseconds} * 16 / 125)};
  e.put(0x462b90, fine_tick >> 3);
  e.put(0x462b94, fine_tick - (fine_tick >> 3) * 8);
  e.put(0x462b7c, 0);
}
void mission_runtime::implementation::receive_network(uint8_t const sender, uint32_t const received_at, std::span<uint8_t const> const payload) {
  bool const active{(e.get<uint8_t>(0x482860) & 4) != 0};
  if(online && (e.get<uint8_t>(0x482860) & 16)) {
    recorder.packet({sender, received_at, bytes{payload.begin(), payload.end()}});
  }
  network_flow.receive(sender, received_at, payload);
  if(!active && (e.get<uint8_t>(0x482860) & 4)) {
    start_tick = e.get<uint32_t>(0x462b70);
  }
}
bool mission_runtime::network_ready() const {
  return !state->online || (state->e.get<uint8_t>(0x482860) & 4) != 0;
}
void mission_runtime::network_receive(uint8_t const sender, std::span<uint8_t const> const payload) {
  auto &s{*state};
  if(!s.online) {
    throw format_error{"no live network mission"};
  }
  if(sender >= 16 || payload.size() > 500) {
    throw format_error{"invalid network mission packet"};
  }
  if(network_ready()) {
    s.incoming_packets.push_back({sender, 0, bytes{payload.begin(), payload.end()}});
  } else {
    s.receive_network(sender, s.e.get<uint32_t>(0x462b88), payload);
  }
}
void mission_runtime::network_update() {
  if(state->online) {
    state->network_flow.update();
  }
}
void mission_runtime::network_advance() {
  auto &s{*state};
  if(!s.online || !network_ready()) {
    return;
  }
  s.network_driven = true;
  auto const elapsed{static_cast<uint32_t>(s.online->milliseconds() - s.network_wall_base)};
  auto const time{s.network_time_base + elapsed};
  s.e.put<uint64_t>(0x462b88, static_cast<int64_t>(time));
  auto const target{narrow32(static_cast<int64_t>(time) * 16 / 125)};
  s.e.put(0x462b90, target >> 3);
  s.e.put(0x462b94, target - (target >> 3) * 8);
  // Clock corrections change the target, never skip physics. Limit each call
  // so a suspended window can still process input and receive peer traffic.
  for(int j{0}; j < 128 && network_ready(); ++j) {
    auto const completed{narrow32(int64_t{s.e.get(0x462b70)} * 8 - (s.fine ? 8 - s.fine : 0))};
    auto const wanted{narrow32(int64_t{s.e.get(0x462b90)} * 8 + s.e.get(0x462b94))};
    if(narrow32(int64_t{wanted} - completed) <= 0) {
      break;
    }
    s.step();
  }
}
void mission_runtime::network_join_request() {
  auto &s{*state};
  if(!s.online || !s.online->slot || network_ready()) {
    return;
  }
  bytes const body{2, 7, 0, 'S', 'U', '2', '7', '_', '1', '2'};
  s.online->send({network::session_message(s.e.get<uint32_t>(0x462b88), 0xf000, body), 0, false});
}
void mission_runtime::network_leave() {
  auto &s{*state};
  if(!s.online) {
    return;
  }
  s.network_outbox.flush();
  s.online->send({network::session_message(s.e.get<uint32_t>(0x462b88), 0xf000, std::array<uint8_t, 3>{0, 0x13, 4}), 255, true});
  s.e.put<uint8_t>(0x482860, s.e.get<uint8_t>(0x482860) & ~5U);
}
} // namespace flanker::simulation
