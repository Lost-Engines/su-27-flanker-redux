// Generates local, asset-bearing traces for comparison with the original x86.
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/mission_runtime_state.h"
#include "simulation/mission_preparation.h"

namespace flanker::simulation {
struct mission_probe {
  static auto &state(mission_runtime &run) {
    return *run.state;
  }
};
}
namespace {
void word(std::ostream &out, uint32_t value) {
  for(unsigned shift{0}; shift < 32; shift += 8) {
    out.put(static_cast<char>(value >> shift));
  }
}
void block(std::ostream &out, uint32_t address, std::span<uint8_t const> data) {
  word(out, address);
  word(out, static_cast<uint32_t>(data.size()));
  out.write(reinterpret_cast<char const *>(data.data()), static_cast<std::streamsize>(data.size()));
}
}
int main(int argc, char **argv) {
  try {
    if(argc != 9) {
      std::cerr << "Usage: flanker_landing_trace INSTALL AIRPORT FUEL_KG WIND_HALF_MS LATERAL_M TICKS OUTPUT GEAR\n"
        "AIRPORT is 0..5. OUTPUT and OUTPUT.csv contain local original-game state.\n";
      return 2;
    }
    using flanker::bytes;
    using flanker::decode_mission;
    using flanker::format_error;
    using flanker::game_data;
    using flanker::narrow16;
    using flanker::narrow32;
    using flanker::read_file;
    using flanker::sine;
    using flanker::vector3i;
    game_data data{argv[1]};
    flanker::flight::airports airports{data.image};
    int const index{std::stoi(argv[2])};
    int const fuel{std::stoi(argv[3])};
    int const wind{std::stoi(argv[4])};
    int const lateral{std::stoi(argv[5])};
    int const ticks{std::stoi(argv[6])};
    int const gear{std::stoi(argv[8])};
    if(index < 0 || index >= 6 || fuel < 0 || fuel > 9400 || wind < 0 || wind > 60 || ticks < 1 || (gear != 0 && gear != 1)) {
      throw format_error{"invalid landing trace configuration"};
    }
    auto const &airport{airports.entries[static_cast<size_t>(index)]};
    auto scenario{decode_mission(read_file(std::filesystem::path{argv[1]} / "MISSION" / "AIR3.MIS"))};
    scenario.aircraft.resize(1);
    scenario.recording.clear();
    scenario.header[14] = 0;
    auto &aircraft{scenario.aircraft.front()};
    aircraft.fuel = static_cast<uint32_t>(fuel);
    aircraft.payloads = {{150, 1}};
    aircraft.initial_waypoint = 1;
    int32_t const c{sine(airport.heading + 4096, data.trigonometry)};
    int32_t const s{sine(airport.heading, data.trigonometry)};
    int32_t const distance{airport.half_length - 9600 + 320000};
    vector3i const initial{airport.centre[0] - narrow32(int64_t{distance} * c >> 14) - narrow32(int64_t{lateral} * 32 * s >> 14),
      airport.centre[1] + 16720, airport.centre[2] - narrow32(int64_t{distance} * s >> 14) + narrow32(int64_t{lateral} * 32 * c >> 14)};
    vector3i const next{initial[0] + c, initial[1], initial[2] + s};
    aircraft.route = {{initial, 250, 0, 0}, {next, 250, 0, 0}, {airport.centre, 0, 2, 0}};
    // Preserve the supplied weather except for a specified, uniform crosswind.
    for(auto &record : scenario.records) {
      if(record.kind != 10) {
        continue;
      }
      int const direction{((airport.heading * 360 / 16384) + 90) % 360};
      for(auto const [offset, value] : std::array<std::pair<size_t, int>, 7>{{{8, 0}, {10, 0}, {12, 0}, {32, wind}, {34, direction}, {36, wind}, {38, direction}}}) {
        record.payload[offset] = static_cast<uint8_t>(value);
        record.payload[offset + 1] = static_cast<uint8_t>(value >> 8);
      }
    }
    scenario = flanker::simulation::prepare_live_mission(scenario, data.trigonometry);
    flanker::simulation::mission_runtime run{data, scenario};
    auto &state{flanker::simulation::mission_probe::state(run)};
    auto &e{state.e};
    if(gear && !(e.get<uint16_t>(0x481e57) & 1)) {
      state.player.system_key(0x22);
    }
    if(!(e.get<uint16_t>(0x481e57) & 2)) {
      state.player.system_key(0x21);
    }
    e.put(0x481d28, 2);
    state.player.next_navigation();
    if(!(e.get<uint32_t>(0x481d34) & 128)) {
      state.player.system_key(0x1e);
    }
    run.take_events();
    std::string const partial{std::string{argv[7]} + ".partial"};
    std::ofstream out{partial, std::ios::binary};
    std::ofstream csv{std::string{argv[7]} + ".csv"};
    word(out, static_cast<uint32_t>(e.blocks.size()));
    for(auto const &[p, b] : e.blocks) {
      block(out, p, b);
    }
    word(out, state.guard);
    word(out, static_cast<uint32_t>(state.scenery.cells.size()));
    for(auto const &[key, p] : state.scenery.cells) {
      word(out, key[0]);
      word(out, key[1]);
      word(out, p);
    }
    csv << "tick,x,y,z,speed_half_ms,vertical_half_ms,flight_state,health,landing_phase,approach_distance,desired_height,desired_speed,mass_q14,system_flags,controller_flags,ground_airport,status,actuators,throttle\n";
    auto sample{[&](int tick){
      csv << tick;
      for(auto const address : {0x481d75U, 0x481d79U, 0x481d7dU, 0x481de1U}) {
        csv << ',' << e.get(address);
      }
      csv << ',' << e.get<int16_t>(0x481de7) << ',' << e.get(0x481f28) << ',' << e.get(0x481dd3)
        << ',' << int{e.get<uint8_t>(0x48209c)} << ',' << e.get(0x4820af) << ',' << e.get(0x4820a7)
        << ',' << e.get<int16_t>(0x4820a1) << ',' << e.get(0x48207c) << ',' << e.get(0x481d34)
        << ',' << e.get<uint16_t>(0x481b58) << ',' << e.get<uint32_t>(0x481f38) << ',' << e.get(0x47bac0) << ',' << e.get<uint16_t>(0x481e57) << ',' << e.get<int16_t>(0x462a3a) << '\n';
    }};
    sample(0);
    std::vector<std::array<uint32_t, 2>> allocations;
    auto allocate{e.allocate};
    e.allocate = [&](size_t size){
      auto const p{allocate(size)};
      allocations.push_back({p, static_cast<uint32_t>(size)});
      return p;
    };
    int throttle_integral{1500};
    int grounded{0};
    for(int tick{1}; tick <= ticks; ++tick) {
      // Scripted pilot input, not an added autothrottle: the original autopilot
      // controls attitude only. Replay these exact inputs through original code.
      int const desired{std::max(145, int{e.get<int16_t>(0x4820a1)})};
      int const error{desired - e.get(0x481de1)};
      throttle_integral = std::clamp(throttle_integral + error / 4, 0, 3560);
      run.input.throttle = narrow16(std::clamp(throttle_integral + error * 24, 0, 3560));
      if(!e.get(0x481f28)) {
        run.input.throttle = 0;
        if(!grounded++) {
          run.key(0x11);
          run.key(0x19);
        }
      }
      allocations.clear();
      for(int j{0}; j < 8; ++j) {
        run.step();
      }
      run.take_events();
      std::map<uint32_t, bytes> selected;
      for(auto const &[p, n] : std::array<std::array<uint32_t, 2>, 9>{{{0x462a30, 24}, {0x462b70, 4}, {0x463818, 0x508}, {0x4645dc, 36}, {0x4654e8, 2}, {0x465760, 12}, {0x464450, 4}, {0x481b58, 0x58c}, {0x482450, 0x408}}}) {
        bytes b(n);
        for(uint32_t j{0}; j < n; ++j) {
          b[j] = e.get<uint8_t>(p + j);
        }
        selected.emplace(p, std::move(b));
      }
      for(auto const &[p, b] : e.blocks) {
        if(p >= 0x20000000) {
          selected.emplace(p, b);
        }
      }
      word(out, static_cast<uint32_t>(allocations.size()));
      for(auto const &a : allocations) {
        word(out, a[0]);
        word(out, a[1]);
      }
      word(out, static_cast<uint32_t>(selected.size()));
      for(auto const &[p, b] : selected) {
        block(out, p, b);
      }
      sample(tick);
      if(e.get(0x481dd3) <= 0 || (grounded > 160 && e.get(0x481de1) == 0)) {
        break;
      }
    }
    if(!out || !csv) {
      throw format_error{"cannot write landing trace"};
    }
    out.close();
    auto const replay{state.recorder.finish()};
    std::ifstream body{partial, std::ios::binary};
    std::ofstream final{argv[7], std::ios::binary};
    final.write("MRT3", 4);
    word(final, static_cast<uint32_t>(replay.size()));
    final.write(reinterpret_cast<char const *>(replay.data()), static_cast<std::streamsize>(replay.size()));
    final << body.rdbuf();
    final.close();
    if(!final) {
      throw format_error{"cannot finish landing trace"};
    }
    std::filesystem::remove(partial);
    return EXIT_SUCCESS;
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
