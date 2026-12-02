#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <vector>
#include "flight/detail/movement.h"
#include "flight/engines.h"

namespace flanker::flight::detail {

enum class event_kind : uint32_t {
  sound,
  mission_event,
  detach_engine_effect
};

struct simulation_event {
  event_kind kind;
  int32_t first{0};
  int32_t second{0};
};

class environment {
  std::map<uint32_t, bytes> owned_blocks;
public:
  explicit environment(data_tables const &image);
  environment(data_tables const &image, std::map<uint32_t, bytes> &shared_blocks);
  environment(environment const &) = delete;
  environment &operator=(environment const &) = delete;
  motion_environment motion;
  engine_tables tables;
  std::map<uint32_t, bytes> &blocks;
  std::vector<simulation_event> events;
  std::function<bool(player_state const &)> ground_invalid;
  std::function<int32_t(player_state const &)> landing_surface;
  std::function<int32_t(player_state const &)> terrain_bound;
  int32_t home_distance{0};
  int32_t refuelling_limit{9000 * 1024};

  template<typename value_type = int32_t>
  value_type get(uint32_t const address) const {
    auto it{blocks.upper_bound(address)};
    if(it == blocks.begin()) {
      throw format_error{"unmapped flight state"};
    }
    --it;
    return binary_view{it->second}.read<value_type>(address - it->first);
  }

  template<typename value_type = int32_t>
  void put(uint32_t const address, int64_t const value) {
    auto it{blocks.upper_bound(address)};
    if(it == blocks.begin()) {
      throw format_error{"unmapped flight state"};
    }
    --it;
    size_t const offset{address - it->first};
    binary_view{it->second}.range(offset, sizeof(value_type));
    for(size_t i{0}; i < sizeof(value_type); ++i) {
      it->second[offset + i] = static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8));
    }
  }

  void select_model(model variant, std::span<uint8_t const> tables);
  void configure_f15(data_tables const &editor_tables, int32_t standing_height);
  int32_t impact();
};

struct payload_load {
  uint16_t quantity{0};
  int32_t mass{0};
  uint8_t drag{0};
};

engines read_engines(environment const &environment);
void write_engines(environment &environment, engines const &engines);
void aerodynamic_initialise(environment &environment);
void initialise_flight(player_state &player, environment &environment, int32_t fuel, std::span<payload_load const> payloads);
int32_t mul(int32_t a, int32_t b);
int32_t scaled(int32_t a, int32_t b, unsigned shift);
int32_t dynamics(player_state &player, environment &environment);
void preparation(player_state &player, environment &environment);

} // namespace flanker::flight::detail
