#pragma once
#include "math/attitude.h"
#include "flight/actuators.h"
#include "flight/airports.h"
#include "flight/terrain_queries.h"
#include "simulation/detail/actor_reference.h"
#include "simulation/detail/world_state.h"

namespace flanker::simulation::detail {

/// The AI uses its own integer steering model and waypoint phase machines.
class ai_aircraft {
public:
  ai_aircraft(world_state &world, uint32_t actor, angle_table const &angles)
    : e{world},
      a{actor},
      angles{angles} {}
  enum class preparation {
    behaviour,
    formation,
    delayed
  };
  std::function<void(int32_t)> message = [](int32_t){throw format_error{"AI message delivery is not connected"};};
  std::function<void(int32_t)> enter_waypoint = [](int32_t){throw format_error{"AI waypoint entry is not connected"};};
  std::function<uint32_t()> approach_for = []()->uint32_t {throw format_error{"AI approach lookup is not connected"};};
  std::function<void(int32_t, int32_t)> group_event = [](int32_t, int32_t){throw format_error{"AI group event is not connected"};};
  std::function<void()> group_complete = []{throw format_error{"AI group completion is not connected"};};
  std::function<void()> drop_brake_parachute = []{throw format_error{"AI brake parachute is not connected"};};
  std::function<void(int32_t)> player_wingman = [](int32_t){throw format_error{"AI wingman notification is not connected"};};
  int32_t takeoff();
  std::function<bool(uint32_t, uint32_t)> line_of_sight = [](uint32_t, uint32_t)->bool {throw format_error{"AI visibility query is not connected"};};
  std::function<void(int16_t)> leave_group;
  std::function<void(int16_t)> detach_group;
  std::function<void(actor_event const &)> emit_event;
  std::function<int32_t(int16_t)> random = [](int16_t)->int32_t {throw format_error{"AI random source is not connected"};};
  std::function<void()> fire_guns;
  std::function<void()> request_missile;
  std::function<void(uint32_t, int32_t)> launch_weapon = [](uint32_t, int32_t){throw format_error{"AI weapon creation is not connected"};};
  std::function<actor_reference(vector3i const &, int32_t, uint16_t, uint16_t)> find_ground_target = [](vector3i const &, int32_t, uint16_t, uint16_t)->uint32_t {throw format_error{"AI ground-target lookup is not connected"};};
  std::function<void(uint32_t, uint32_t, int32_t)> schedule_claim = [](uint32_t, uint32_t, int32_t){throw format_error{"AI target-claim scheduling is not connected"};};
  std::function<void(int32_t, uint32_t)> release_store = [](int32_t, uint32_t){throw format_error{"AI store release is not connected"};};
  std::function<void(uint32_t, vector3s const &, vector3i const &, int32_t)> spawn_gun = [](uint32_t, vector3s const &, vector3i const &, int32_t){throw format_error{"AI gun creation is not connected"};};
  std::function<void(uint32_t, int32_t)> enter_other_waypoint = [](uint32_t, int32_t){throw format_error{"AI wingman waypoint entry is not connected"};};
  std::function<void()> countermeasure = []{throw format_error{"AI countermeasure creation is not connected"};};
  std::function<void(int16_t, uint8_t)> record_contact = [](int16_t, uint8_t){throw format_error{"contact recording is not connected"};};
  std::function<bool()> collision = []()->bool {throw format_error{"AI collision scheduling is not connected"};};
  std::function<void(vector3i const &)> impact = [](vector3i const &){throw format_error{"AI impact creation is not connected"};};
  std::function<int32_t(int32_t)> other_behaviour = [](int32_t)->int32_t {throw format_error{"unrecognised AI behaviour"};};
  int32_t advance_route();
  int32_t manoeuvre(flight::terrain_queries const &terrain, flight::airports const &airports);
  int32_t tick(flight::terrain_queries const &terrain, flight::airports const &airports);
  std::function<void(int32_t)> eject = [](int32_t){throw format_error{"AI ejection is not connected"};};
  void assign_ground_target(uint32_t target);
  void direct_threat(actor_event const &event, uint32_t target);
  void group_departure();
  void reassign_wingman(int16_t identifier);
  void delegated_threat(actor_event const &event, uint32_t target);
  void handle_event(actor_event const &event);
  void incoming_missile(uint32_t missile);
  int32_t evade(flight::terrain_queries const &terrain);
  void report_contact(uint32_t country, uint32_t target, uint16_t flags);
  int32_t awacs();
  void after_manoeuvre();
  void defensive_target();
  void release_attack_target(int32_t delay);
  uint16_t select_definition(uint32_t definition);
  void reset_task();
  void claim_target(uint32_t target, uint32_t owner = 0);
  void target_timeout(uint32_t target, int32_t delay);
  std::pair<vector3s, vector3i> aim_weapon(uint32_t weapon, uint32_t target) const;
  void fire_cannon();
  void fire_ground_missile();
  void fire_rockets();
  int32_t ground_attack(flight::terrain_queries const &terrain);
  int32_t bombing_run(flight::terrain_queries const &terrain);
  uint16_t select_payload(uint32_t mask, uint32_t actor = 0);
  uint32_t acquire_air_target(uint32_t requested = 0, int32_t event = 0);
  int32_t air_combat(flight::terrain_queries const &terrain);
  void fire_missile();
  int32_t stable_follow(uint32_t leader, flight::terrain_queries const &terrain, flight::airports const &airports);
  int32_t follow_formation(flight::terrain_queries const &terrain, flight::airports const &airports);
  int32_t relative_geometry(uint32_t target);
  void target_geometry(uint32_t target);
  int32_t steer_tactic(uint32_t target, flight::terrain_queries const &terrain);
  int32_t pull_up_needed(int32_t ground);
  int32_t pull_up(flight::terrain_queries const &terrain);
  int32_t execute_tactic(uint32_t target, flight::terrain_queries const &terrain);
  void select_tactic(uint32_t target, flight::terrain_queries const &terrain);
  int32_t special_manoeuvre();
  int32_t release_formation(vector3i const &waypoint, int32_t command);
  int32_t land(flight::terrain_queries const &terrain);
  void landing_alignment();
  preparation prepare(flight::terrain_queries const &terrain);
  std::pair<int32_t, int32_t> terrain_following(flight::terrain_queries const &terrain, int32_t climb_limit, int32_t held_altitude, int32_t minimum_altitude, int32_t terrain_clearance = 0) const;
  int32_t bank_to_up();
  int32_t level_attitude();
  int32_t altitude(int32_t target, int32_t limit = 0);
  int32_t toward_waypoint(vector3i const &waypoint);
  int32_t pass_waypoint(vector3i const &waypoint);
  int32_t follow_route(vector3i const &waypoint, int32_t command);
  void correct_basis();
  void set_level_up();
  void set_forward(vector3s const &forward);

private:
  world_state &e;
  uint32_t a;
  angle_table const &angles;
  template<typename type = int32_t> type get(uint32_t offset) const {
    return e.get<type>(a + offset);
  }
  template<typename type = int32_t> void put(uint32_t offset, int64_t value) {
    e.put<type>(a + offset, value);
  }
  vector3s vector(uint32_t offset) const {
    return e.vector(a + offset);
  }
  void set_vector(uint32_t offset, vector3s const &v) {
    e.set_vector(a + offset, v);
  }
  template<typename type = int16_t>
  std::array<std::array<type, 3>, 3> flight_basis(uint32_t target) const {
    bool const player{e.get<uint32_t>(target) == 0x45e0e8};
    return e.basis<type>(target + (sizeof(type) == 4 ? (player ? 0x276 : 0x4f) : (player ? 0x21c : 0x13)));
  }
  std::pair<int16_t, vector3s> direction_change() const;
  void actuate(bool set, uint16_t mask);
  void actuate(flight::actuator_change operation, uint16_t mask);
  bool missile_guided(uint32_t missile) const;
  uint32_t assigned_member(int16_t target) const;
  void send(uint32_t recipient, int16_t code, int16_t value);
  void send_from(uint32_t sender, uint32_t recipient, int16_t code, int16_t value);
  void save_attack_count();
  void leave(int16_t target);
  void detach(int16_t target);
  void note_player_member(uint32_t actor);
};

bool reserve_runway(world_state &world, uint32_t approach, int32_t duration);

} // namespace flanker::simulation::detail
