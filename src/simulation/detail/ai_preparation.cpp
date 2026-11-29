#include <algorithm>
#include <cstdlib>
#include "ai_aircraft.h"
#include "flight/atmosphere.h"

namespace flanker::simulation::detail {

std::pair<int32_t, int32_t> ai_aircraft::terrain_following(flight::terrain_queries const &world, int32_t const climb_limit, int32_t const held_altitude, int32_t const minimum_altitude, int32_t const terrain_clearance) const {
  auto const flight_floor{[=](int32_t ground_height) {
    return std::max(minimum_altitude, ground_height + terrain_clearance);
  }};
  auto const start{e.vector<int32_t>(a + 0x25)};
  vector3i step{get<int16_t>(0x13) * 32, 0, get<int16_t>(0x17) * 32};
  vector3i end;
  for(size_t i{0}; i < 3; ++i) {
    end[i] = narrow32(int64_t{start[i]} + step[i]);
  }
  end[1] = 0;
  int32_t ticks{0};
  int32_t target{flight_floor(world.maximum_along_segment(start, end))};
  if(target < held_altitude) {
    if(held_altitude < start[1]) {
      target = held_altitude;
    } else {
      ticks = 160;
    }
  } else {
    auto point{start};
    for(auto &v : step) {
      v >>= 2;
    }
    std::array<int32_t, 4> heights;
    std::array<int32_t, 4> slopes;
    int32_t maximum{0};
    size_t index{0};
    for(size_t j{0}; j < 4; ++j) {
      for(size_t i{0}; i < 3; ++i) {
        point[i] = narrow32(int64_t{point[i]} + step[i]);
      }
      heights[j] = std::max(flight_floor(world.height_bound(point, true)), held_altitude);
      slopes[j] = narrow16(divide(narrow32(int64_t{heights[j]} - start[1]), 4 + 8 * static_cast<int>(j)));
      if(slopes[j] > maximum) {
        maximum = slopes[j];
        index = j;
      }
    }
    target = heights[0];
    if(slopes[0] < -285) {
      for(size_t i{0}; i < 3; ++i) {
        end[i] = narrow32(int64_t{start[i]} + step[i]);
      }
      end[1] = 0;
      target = flight_floor(world.maximum_along_segment(start, end));
      if(target < held_altitude) {
        ticks = 80;
        target = start[1];
      }
    } else if(maximum < climb_limit && index) {
      ticks = std::min(160, narrow32(int64_t{divide((static_cast<int>(index) * 4 + 2) * 16384, get(0x91))} * (16384 - divide(maximum * 16384, climb_limit))) >> 14);
      target = start[1];
    }
  }
  if(!ticks && std::abs(int64_t{narrow32(int64_t{target} - start[1])}) <= 479) {
    ticks = 80;
  }
  return {ticks, target};
}

ai_aircraft::preparation ai_aircraft::prepare(flight::terrain_queries const &world) {
  set_vector(0x1f8, {0, 0, 0});
  auto const definition{get<uint32_t>(0xfb)};
  if(get(0x1ec) == 0) {
    int32_t minimum{std::min(e.get(definition + 0x23), e.get(definition + 0x27))};
    int32_t endurance{get(0x19c)};
    if(endurance > 8) {
      put(0x19c, endurance - 1);
    }
    if(get(0x216) & 8) {
      put(0x19c, int64_t{get(0x19c)} - 4);
    }
    int32_t const height{get(0x29)};
    if(height < 1280) {
      minimum = narrow32((int64_t{height} - 256) * minimum * 16) >> 14;
    } else {
      int32_t const high{e.get(definition + 0x43)};
      minimum = height < 16384 ? narrow32(int64_t{minimum} + (int64_t{height} * narrow16(high - minimum) >> 14)) : high;
    }
    put(0x1d0, minimum);
    int32_t const row{std::min(height >> 16, 7)};
    put(0x1d4, e.get<int16_t>(static_cast<uint32_t>(int64_t{e.get<uint32_t>(definition + 0x57)} + row * 2)));
  }
  if(get(0x242) == 4 && get(0x1e4) == 3) {
    put(0x1ec, int64_t{get(0x1ec)} - 1);
    if(get(0x1ec) < 0) {
      put(0x1ec, 15);
    }
    return preparation::formation;
  }
  auto velocity{vector(0x13)};
  for(auto &v : velocity) {
    v = narrow16(v * narrow16(get(0x91)) >> 14);
  }
  set_vector(0x95, velocity);
  if(get(0x246) > 0) {
    put(0x246, get(0x246) - 1);
    return preparation::delayed;
  }
  put(0x1f4, 0);
  put<int16_t>(0xf3, 0);
  put(0x1ec, int64_t{get(0x1ec)} - 1);
  if(get(0x1ec) < 0) {
    int32_t const skill{get(0x188)};
    put(0x18c, shift_left(16, static_cast<unsigned>(skill) & 31));
    if(get(0x19c) < 10 && get(0x19c)) {
      message(6);
      put(0x19c, 0);
      if(get<int16_t>(0xff) < get<int16_t>(0x101) - 1) {
        put<int16_t>(0xff, get<int16_t>(0x101) - 1);
        auto const route{get<uint32_t>(0x103)};
        enter_waypoint(e.get<int16_t>(route + static_cast<uint32_t>(get<int16_t>(0xff)) * 18 + 14));
      }
    }
    int32_t const height{std::clamp(get(0x29) >> 5, 1, 20000)};
    flight::weather_words weather;
    for(uint32_t i{0}; i < weather.size(); ++i) {
      weather[i] = e.get<int16_t>(0x465770 + i * 2);
    }
    auto const [mach, density]{flight::air_data(weather, height, get(0x91))};
    put<int16_t>(0xf1, mach);
    int16_t const root{narrow16(integer_sqrt(static_cast<uint32_t>(shift_left(density, 12))))};
    int16_t const indicated{narrow16(narrow32(int64_t{get(0x91)} * root) >> 12)};
    put<int16_t>(0xef, indicated);
    int32_t const minimum{get(0x1d0)};
    if(indicated < minimum) {
      put(0x91, integer_sqrt(static_cast<uint32_t>(int64_t{divide(shift_left(minimum, 12), density)} * minimum)));
    } else if(get(0x91) > get(0x1d4)) {
      put(0x1c8, get(0x1d4));
    }
    int32_t base{narrow32(int64_t{e.get(definition + 0x47)} * root) >> 12};
    put(0x190, base);
    int32_t const optimum{narrow32(int64_t{e.get(definition + 0x4b)} + shift_left(12, static_cast<unsigned>(skill) & 31))};
    int32_t const speed{get(0x91)};
    int32_t const capability{speed < optimum ? divide(narrow32(int64_t{speed} * base), optimum) : divide(narrow32(int64_t{optimum} * base), speed)};
    put(0x1cc, std::max(71, capability));
    int16_t deceleration{narrow16(divide(indicated, -40) - (get<int16_t>(0x15) >> 10))};
    int16_t acceleration{narrow16(divide(indicated, -70) - (get<int16_t>(0x15) >> 10))};
    int32_t const request{get(0x1f0)};
    if(request < 0) {
      deceleration = narrow16(request);
    } else {
      acceleration = narrow16(acceleration + narrow16(request));
    }
    if(get(0x216) & 32) {
      int16_t const term{narrow16((narrow32(int64_t{(get<int16_t>(0x1b) >> 5) - 512} * divide(20090, speed)) >> 10) + get<int16_t>(0xf7))};
      if((e.get(definition + 4) & 15) == 6 && skill < 2) {
        put(0x1cc, divide(narrow32(int64_t{get(0x1cc)} * (skill == 0 ? 14 : 12)), 10));
      }
      base = narrow32(int64_t{base} + (base >> 4));
      put(0x190, base);
      int16_t const ratio{narrow16(divide(term * 16384, base))};
      int16_t const square{narrow16(ratio * ratio >> 14)};
      int16_t const multiplier{square < 0 ? int16_t{-16384} : narrow16(16384 - square)};
      int32_t const adjusted{narrow32(int64_t{shift_left(request, 10)} * multiplier >> 14) >> 10};
      acceleration = narrow16(acceleration - narrow16(request) + narrow16(adjusted));
      if(get(0x216) & 8) {
        acceleration = narrow16(acceleration + narrow16(e.get(definition + 0x37) >> 1));
      } else {
        put(0x19c, int64_t{get(0x19c)} - 2);
      }
    }
    if(get(0x1e0) == 12 || get(0x1e0) == 2) {
      put(0x1cc, narrow32(int64_t{get(0x190)} * 3) >> 1);
    }
    int32_t change{narrow32(int64_t{get(0x1c8)} - get(0x91))};
    change = change < deceleration ? deceleration : std::min(change, int32_t{acceleration});
    put(0x91, int64_t{get(0x91)} + change);
    put(0x1ec, 15);
    if(!(get(0x216) & 256) && (get(0x216) & 64)) {
      put(0x1a0, int64_t{get(0x1a0)} - 16);
      if(get(0x1a0) < 1) {
        constexpr int32_t minimum_height{45 * 32};
        int32_t const clearance{e.terrain_relative_routes ? minimum_height : 0};
        auto const [ticks, target]{terrain_following(world, e.get(definition + 0x1b), get(0x202), minimum_height, clearance)};
        put(0x1a0, ticks);
        put(0x1a4, target);
        if(!ticks) {
          put(0x1e8, 2);
        }
      }
    }
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~96U);
  }
  put(0x198, int64_t{get(0x198)} - 1);
  put(0x194, int64_t{get(0x194)} - 1);
  return preparation::behaviour;
}

} // namespace flanker::simulation::detail
