#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include "flight/actuators.h"
#include "flight/atmosphere.h"
#include "flight/controller.h"
#include "flight/detail/environment.h"
#include "flight/detail/movement.h"
#include "flight/engines.h"
#include "flight/input.h"
#include "io/binary.h"
#include "resources/data_tables.h"

namespace {

using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::sine_table;

class writer {
public:
  bytes data;

  template<typename value_type>
  void put(value_type const value) {
    for(size_t i{0}; i < sizeof(value_type); ++i) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (8 * i)));
    }
  }
};

flanker::flight::controls read_controls(binary_reader &r) {
  flanker::flight::controls c;
  c.pitch = r.read<int16_t>();
  c.roll = r.read<int16_t>();
  c.rudder = r.read<int16_t>();
  c.throttle = r.read<int16_t>();
  c.trim_roll = r.read<int16_t>();
  c.trim_pitch = r.read<int16_t>();
  c.trim_rudder = r.read<int16_t>();
  c.held = r.read<uint16_t>();
  c.trim_held = r.read<uint16_t>();
  c.left_throttle = r.read<int16_t>();
  c.right_throttle = r.read<int16_t>();
  c.pitch_step = r.read<int16_t>();
  c.pitch_acceleration = r.read<int16_t>();
  return c;
}

void write_controls(writer &w, flanker::flight::controls const &c) {
  for(auto const v : {c.pitch, c.roll, c.rudder, c.throttle, c.trim_roll, c.trim_pitch, c.trim_rudder}) {
    w.put(v);
  }
  w.put(c.held);
  w.put(c.trim_held);
  for(auto const v : {c.left_throttle, c.right_throttle, c.pitch_step, c.pitch_acceleration}) {
    w.put(v);
  }
}

flanker::flight::weather_words read_weather(binary_reader &r) {
  flanker::flight::weather_words weather;
  for(auto &value : weather) {
    value = r.read<int16_t>();
  }
  return weather;
}

flanker::flight::engines read_engines(binary_reader &r) {
  flanker::flight::engines e;
  e.fuel = r.read<int32_t>();
  e.dry_limit = r.read<int32_t>();
  e.wet_limit = r.read<int32_t>();
  for(auto *values : {&e.thrust, &e.rpm, &e.temperature, &e.drag}) {
    for(auto &value : *values) {
      value = r.read<int32_t>();
    }
  }
  for(auto &value : e.running) {
    value = r.read<int32_t>() != 0;
  }
  e.flags = r.read<uint32_t>();
  e.segment_index = r.read<uint32_t>();
  return e;
}

void write_engines(writer &w, flanker::flight::engines const &e) {
  w.put(e.fuel);
  w.put(e.dry_limit);
  w.put(e.wet_limit);
  for(auto const *values : {&e.thrust, &e.rpm, &e.temperature, &e.drag}) {
    for(auto const value : *values) {
      w.put(value);
    }
  }
  for(auto const value : e.running) {
    w.put<int32_t>(value);
  }
  w.put(e.flags);
  w.put(static_cast<uint32_t>(e.segment_index));
}

bytes evaluate(uint32_t const kind, binary_view const input, flanker::flight::engine_tables const &tables, sine_table const &sines, flanker::flight::detail::motion_environment const &motion, data_tables const &image) {
  binary_reader r{input};
  writer w;
  switch(kind) {
  case 1:
    {
    auto c{read_controls(r)};
    c.update();
    write_controls(w, c);
    break;
  }
  case 2:
    {
    std::array<int16_t, 4> calibration;
    for(auto &value : calibration) {
      value = r.read<int16_t>();
    }
    w.put(flanker::flight::joystick_response(calibration, r.read<int16_t>()));
    break;
  }
  case 3:
    {
    auto const weather{flanker::flight::derive_weather(read_weather(r), sines)};
    int32_t const altitude{r.read<int32_t>()};
    int32_t const speed{r.read<int32_t>()};
    int32_t const y{r.read<int32_t>()};
    auto const [mach, density]{flanker::flight::air_data(weather, altitude, speed)};
    auto const [turbulence, wind]{flanker::flight::wind_at(weather, y)};
    for(auto const value : weather) {
      w.put(value);
    }
    w.put(mach);
    w.put(density);
    w.put(turbulence);
    for(auto const value : wind) {
      w.put(value);
    }
    break;
  }
  case 4:
    {
    auto e{read_engines(r)};
    auto const weather{read_weather(r)};
    int32_t const mach{r.read<int32_t>()};
    int32_t const altitude{r.read<int32_t>()};
    int32_t const left{r.read<int32_t>()};
    int32_t const right{r.read<int32_t>()};
    int32_t const home{r.read<int32_t>()};
    w.put(e.limits_and_fuel(tables, mach, altitude, weather));
    w.put<int32_t>(e.running_tick(0, left, home));
    w.put<int32_t>(e.running_tick(1, right, home));
    write_engines(w, e);
    break;
  }
  case 5:
    {
    int32_t const mach{r.read<int32_t>()};
    std::array<size_t, 2> const indices{r.read<uint32_t>(), r.read<uint32_t>()};
    auto const result{flanker::flight::aerodynamic_coefficients(tables, mach, indices)};
    for(auto const value : result.coefficients) {
      w.put(value);
    }
    for(auto const value : result.segments) {
      w.put(static_cast<uint32_t>(value));
    }
    break;
  }
  case 6:
  case 7:
  case 8:
    {
    auto environment{motion};
    environment.side_coefficient = r.read<int32_t>();
    environment.rudder = r.read<int32_t>();
    environment.ground_height = r.read<int32_t>();
    environment.ground_origin = r.read<int32_t>();
    for(auto &value : environment.wheel_offset) {
      value = r.read<int16_t>();
    }
    flanker::flight::detail::player_state p;
    auto const data{r.take(p.data.size())};
    std::copy(data.begin(), data.end(), p.data.begin());
    if(kind == 6) {
      flanker::flight::detail::body_transform(p, environment);
    } else {
      flanker::flight::detail::movement(p, environment, kind == 7);
    }
    w.data.assign(p.data.begin(), p.data.end());
    break;
  }
  case 9:
  case 10:
  case 11:
    {
    flanker::flight::detail::environment environment{image};
    int32_t const bound{r.read<int32_t>()};
    int32_t const invalid{r.read<int32_t>()};
    int32_t const surface{r.read<int32_t>()};
    environment.home_distance = r.read<int32_t>();
    environment.terrain_bound = [bound](flanker::flight::detail::player_state const &){
      return bound;
    };
    environment.ground_invalid = [invalid](flanker::flight::detail::player_state const &){
      return invalid != 0;
    };
    environment.landing_surface = [surface](flanker::flight::detail::player_state const &){
      return surface;
    };
    auto const count{r.read<uint32_t>()};
    if(count > 64) {
      throw format_error{"too many flight fixture blocks"};
    }
    environment.blocks.clear();
    for(size_t i{0}; i < count; ++i) {
      auto const address{r.read<uint32_t>()};
      auto const length{r.read<uint32_t>()};
      auto const data{r.take(length)};
      environment.blocks.emplace(address, bytes{data.begin(), data.end()});
    }
    flanker::flight::detail::player_state p;
    auto const data{r.take(p.data.size())};
    std::copy(data.begin(), data.end(), p.data.begin());
    int32_t result{0};
    if(kind == 9) {
      flanker::flight::detail::preparation(p, environment);
    } else if(kind == 10) {
      result = flanker::flight::detail::dynamics(p, environment);
    } else {
      int32_t const fuel{r.read<int32_t>()};
      auto const payload_count{r.read<uint32_t>()};
      if(payload_count > 12) {
        throw format_error{"too many fixture payloads"};
      }
      std::vector<flanker::flight::detail::payload_load> payloads;
      for(size_t i{0}; i < payload_count; ++i) {
        payloads.push_back({r.read<uint16_t>(), r.read<int32_t>(), r.read<uint8_t>()});
      }
      flanker::flight::detail::initialise_flight(p, environment, fuel, payloads);
    }
    w.put(result);
    w.data.insert(w.data.end(), p.data.begin(), p.data.end());
    for(auto const &[address, block] : environment.blocks) {
      static_cast<void>(address);
      w.data.insert(w.data.end(), block.begin(), block.end());
    }
    w.put(static_cast<uint32_t>(environment.events.size()));
    for(auto const &event : environment.events) {
      w.put(static_cast<uint32_t>(event.kind));
      w.put(event.first);
      w.put(event.second);
    }
    break;
  }
  case 12:
    {
    flanker::flight::controller c;
    c.enabled = r.read<uint16_t>();
    c.active = r.read<uint16_t>();
    c.bank_gain = r.read<int16_t>();
    c.pitch_gain = r.read<int16_t>();
    c.target_pitch = r.read<int16_t>();
    c.target_bank = r.read<int16_t>();
    for(auto &v : c.correction) {
      v = r.read<int16_t>();
    }
    for(auto &v : c.output) {
      v = r.read<int16_t>();
    }
    c.target_altitude = r.read<int32_t>();
    flanker::flight::controls manual;
    manual.pitch = r.read<int16_t>();
    manual.roll = r.read<int16_t>();
    manual.rudder = r.read<int16_t>();
    manual.throttle = r.read<int16_t>();
    flanker::flight::controller_sample sample;
    sample.system_flags = r.read<uint32_t>();
    sample.damage = r.read<uint32_t>();
    sample.altitude = r.read<int32_t>();
    sample.bank = r.read<int32_t>();
    sample.pitch = r.read<int32_t>();
    sample.pitch_acceleration = r.read<int32_t>();
    sample.precise_speed = r.read<int32_t>();
    sample.speed = r.read<int32_t>();
    sample.roll_rate = r.read<int16_t>();
    sample.pitch_rate = r.read<int16_t>();
    sample.angle_of_attack = r.read<int16_t>();
    sample.vertical_basis = r.read<int16_t>();
    c.update(manual, sample, sines);
    w.put(c.enabled);
    w.put(c.active);
    w.put(c.bank_gain);
    w.put(c.pitch_gain);
    w.put(c.target_pitch);
    w.put(c.target_bank);
    for(auto const v : c.correction) {
      w.put(v);
    }
    for(auto const v : c.output) {
      w.put(v);
    }
    w.put(c.target_altitude);
    for(auto const v : {manual.pitch, manual.roll, manual.rudder, manual.throttle}) {
      w.put(v);
    }
    break;
  }
  case 13:
    {
    flanker::flight::actuators a;
    a.desired = r.read<uint16_t>();
    a.changing = r.read<uint16_t>();
    a.tick = r.read<int32_t>();
    for(auto &v : a.values) {
      v = r.read<int16_t>();
    }
    flanker::flight::actuator_values limits;
    for(auto &v : limits) {
      v = r.read<int16_t>();
    }
    auto const operation{r.read<uint32_t>()};
    auto const mask{r.read<uint16_t>()};
    auto const tick{r.read<int32_t>()};
    if(operation == 4) {
      a.update(tick, limits);
    } else if(operation < 4) {
      a.change(static_cast<flanker::flight::actuator_change>(operation), mask, tick, limits);
    } else {
      throw format_error{"unknown actuator fixture operation"};
    }
    w.put(a.desired);
    w.put(a.changing);
    w.put(a.tick);
    for(auto const v : a.values) {
      w.put(v);
    }
    break;
  }
  default:
    throw format_error{"unknown flight fixture kind"};
  }
  r.done();
  return w.data;
}

} // anonymous namespace

int main(int const argc, char **argv) {
  try {
    if(argc != 3) {
      throw std::runtime_error{"usage: flanker_flight_check ASSETS FIXTURES"};
    }
    flanker::data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    flanker::flight::engine_tables const tables{image};
    flanker::flight::detail::motion_environment const motion{image};
    auto const sine_bytes{image.read(0x462454, 514)};
    flanker::binary_reader sr{flanker::binary_view{sine_bytes}};
    flanker::sine_table sines;
    for(auto &value : sines) {
      value = sr.read<uint16_t>();
    }
    auto const data{flanker::read_file(argv[2])};
    flanker::binary_reader r{flanker::binary_view{data}};
    if(r.read<uint32_t>() != 0x31434646) {
      throw flanker::format_error{"not an FFC1 flight fixture file"};
    }
    size_t count{0};
    while(r.remaining()) {
      auto const kind{r.read<uint32_t>()};
      auto const input_size{r.read<uint32_t>()};
      auto const output_size{r.read<uint32_t>()};
      auto const input{r.take(input_size)};
      auto const expected{r.take(output_size)};
      auto const actual{evaluate(kind, flanker::binary_view{input}, tables, sines, motion, image)};
      if(actual.size() != expected.size() || !std::equal(actual.begin(), actual.end(), expected.begin())) {
        size_t first{0};
        while(first < actual.size() && first < expected.size() && actual[first] == expected[first]) {
          ++first;
        }
        if(first < actual.size() && first < expected.size()) {
          std::cerr << "expected byte " << unsigned{expected[first]} << ", actual " << unsigned{actual[first]} << '\n';
        }
        throw std::runtime_error{"fixture " + std::to_string(count) + " kind " + std::to_string(kind) + " differs at byte " + std::to_string(first)};
      }
      ++count;
    }
    std::cout << count << " flight fixtures matched\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
