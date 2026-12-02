#include <algorithm>
#include <iostream>
#include "flight/detail/player_probe.h"
#include "resources/editor_catalog.h"
#include "simulation/mission_runtime.h"

namespace {
void check(bool condition, char const *message) {
  if(!condition) throw std::runtime_error{message};
}

void check_flight(flanker::game_data const &data, flanker::mission scenario) {
  using flanker::simulation::mission_runtime;
  mission_runtime stock{data, scenario};
  scenario.mig29_mod = true;
  mission_runtime mod{data, scenario};
  check(stock.telemetry().model == 68 && stock.telemetry().visuals.stores.size() == 10, "stock Su-27 or pylons changed");
  check(mod.telemetry().model == 45 && mod.telemetry().visuals.stores.size() == 6, "MiG-29 model or pylons missing");
  for(int step{0}; step < 128; ++step) mod.step();
  auto const recording{flanker::decode_mission(flanker::encode_mission(mod.recorded_mission()))};
  check(recording.mig29_mod, "recording lost the aircraft conversion");
  mission_runtime replay{data, recording, true};
  for(int step{0}; step < 128; ++step) replay.step();
  check(replay.telemetry().model == 45 && replay.telemetry().position == mod.telemetry().position, "recorded MiG flight diverged");
  auto const saved{flanker::decode_mission(flanker::encode_mission(mod.saved_mission()))};
  check(saved.mig29_mod && mission_runtime{data, saved}.telemetry().model == 45, "saved situation lost its MiG");

  flanker::editor_catalog const planner{data.editor_tables(true)};
  auto const &mig{planner.aircraft.front()};
  check(mig.name == "MiG-29" && mig.fuel_capacity == 4000, "incorrect planner aircraft");
  auto const preset{std::ranges::find(mig.presets, std::string_view{"R-77,R-60"}, &flanker::payload_preset::name)};
  check(preset != mig.presets.end() && preset->payloads.size() == 7 && preset->payloads.back()[1] == 2, "missing MiG loadout");
}

void check_landing(flanker::game_data const &data, flanker::mission scenario) {
  using flanker::flight::detail::environment;
  using flanker::flight::detail::player_probe;
  using flanker::flight::detail::player_state;
  scenario.mig29_mod = true;
  flanker::flight::player flight{data, scenario};
  check(flight.telemetry().model == 45, "standalone player lost its MiG");
  flight.main_tick();
  auto const seed{player_probe::snapshot(flight)};
  auto const landed{[&](bool mod, int16_t speed, int height_above_contact, int16_t descent){
    environment e{data.flight_tables(mod)};
    e.motion.mig29_mod = mod;
    e.blocks = seed.blocks;
    auto p{seed.aircraft};
    p.set_basis(0x13, flanker::identity_basis());
    p.put(0x1d8, 1);
    p.put<uint16_t>(0x107, 0);
    p.put(0x91, speed);
    p.set_vector(0x95, flanker::vector3s{speed, descent, 0});
    p.put(0x232, e.get(0x463b84) + height_above_contact);
    p.put<int16_t>(0x1fa, 0);
    e.landing_surface = [](player_state const &){return 0;};
    e.ground_invalid = [](player_state const &){return true;};
    if(dynamics(p, e) != 0 || p.get(0x1d8) != 0) return false;
    return p.get(0x1e8) == 0x463588 && dynamics(p, e) == 0;
  }};
  check(landed(true, 198, -65, 0), "MiG could not settle and slide off the runway");
  check(!landed(true, 199, -65, 0), "MiG accepted a fast off-runway touchdown");
  check(!landed(true, 198, -64, 0), "MiG touched down before belly contact");
  check(!landed(true, 100, -65, -80), "MiG survived a hard impact");
  check(!landed(false, 198, -65, 0), "stock Su-27 accepted a wheels-up landing");
}
}

int main(int argc, char **argv) {
  if(argc != 2) return 1;
  std::filesystem::path const assets{argv[1]};
  flanker::game_data const data{assets};
  check_flight(data, flanker::decode_mission(flanker::read_file(assets / "mission/air1.mis")));
  check_landing(data, flanker::decode_mission(flanker::read_file(assets / "mission/air3.mis")));
  std::cout << "MiG-29 flight, editor presets, recording, tactical save and belly landing passed\n";
}
