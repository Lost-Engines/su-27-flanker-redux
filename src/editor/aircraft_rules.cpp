#include "aircraft_rules.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace flanker::editor {
route_validation validate_route(aircraft_definition &aircraft, aircraft_limits const &limits,
                                std::span<vector3i const, 6> airports, int16_t const selected) {
  auto &route{aircraft.route};
  route_validation result{selected};
  if(route.size() > 32) {
    throw format_error{"aircraft route exceeds 32 points"};
  }
  if(selected < 0) {
    result.selected = 0;
  } else if(route.empty()) {
    result.selected = 0;
    return result;
  } else {
    result.selected = static_cast<int16_t>(std::min<size_t>(static_cast<size_t>(selected), route.size() - 1));
  }
  if(!route.empty()) {
    if(route.front().command == 2) {
      route.front().command = 1;
    }
    if(route.size() > 1 && route.back().command == 1) {
      route.back().command = 2;
    }
    for(size_t j{1}; j + 1 < route.size(); ++j) {
      if(route[j].command == 1 || route[j].command == 2) {
        route[j].command = 0;
      }
    }
    if(route.front().command != 1) {
      route.front().command = 0;
    }
  }
  for(auto &point : route) {
    if(point.command == 1 || point.command == 2) {
      point.position[1] = 0;
      point.speed = 0;
      size_t nearest{0};
      int32_t best{std::numeric_limits<int32_t>::max()};
      for(size_t j{0}; j < airports.size(); ++j) {
        vector3i delta;
        for(size_t k{0}; k < 3; ++k) {
          delta[k] = narrow32(int64_t{airports[j][k]} - point.position[k]);
        }
        auto const distance{approximate_distance(delta)};
        if(distance < best) {
          best = distance;
          nearest = j;
        }
      }
      if(point.position[0] != airports[nearest][0] || point.position[2] != airports[nearest][2]) {
        point.position[0] = airports[nearest][0];
        point.position[2] = airports[nearest][2];
        result.airport_moved = true;
      }
      if(best > 0) {
        ++result.map_invalidations;
      }
      continue;
    }
    if(point.position[1] <= 320 && point.speed < 10) {
      point.position[1] = int32_t{limits.cruising_altitude} * 32;
      point.speed = narrow16(limits.cruising_speed);
      continue;
    }
    // Keep the pre-clamp 16-bit height: the original uses it again for Mach limits.
    auto const altitude{static_cast<uint16_t>(point.position[1] >> 5)};
    point.position[1] = int32_t{std::clamp(altitude, limits.minimum_altitude, limits.maximum_altitude)} * 32;
    auto const height{static_cast<double>(std::clamp(point.position[1] >> 5, 0, 24000))};
    double const density{std::sqrt((25000.0 - height) / (25000.0 + height))};
    auto const indicated{static_cast<uint16_t>(static_cast<int64_t>(point.speed * density))};
    if(indicated < limits.minimum_speed) {
      point.speed = narrow16(static_cast<int64_t>(limits.minimum_speed / density));
      continue;
    }
    if(indicated > limits.maximum_speed) {
      point.speed = narrow16(static_cast<int64_t>(limits.maximum_speed / density));
    }
    auto const sonic{altitude >= 11000 ? 565 : ((4096 - (int32_t{altitude} >> 4)) * 680 >> 12)};
    auto const maximum{int32_t{limits.maximum_mach} * sonic >> 10};
    if(point.speed > maximum) {
      point.speed = narrow16(maximum);
    }
  }
  if(narrow16(aircraft.initial_waypoint) <= 0 || aircraft.initial_waypoint >= route.size()) {
    aircraft.initial_waypoint = 1;
  }
  return result;
}
} // namespace flanker::editor
