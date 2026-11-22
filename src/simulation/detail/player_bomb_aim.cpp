#include <algorithm>
#include <cstdlib>
#include "player_sensors.h"
#include "simulation/ballistics.h"
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation::detail {
namespace {
int32_t horizontal_speed(world_state const &e) {
  auto const v{e.vector(0x481f48)};
  return integer_sqrt(static_cast<uint32_t>(v[0] * v[0] + v[2] * v[2]));
}
vector3s horizontal_course(world_state const &e) {
  return normalise14({e.get<int16_t>(0x481f6c), 0, e.get<int16_t>(0x481f70)}).first;
}
vector3s horizontal_course(world_state const &e) {
  return normalise14({e.get<int16_t>(0x481f6c), 0, e.get<int16_t>(0x481f70)}).first;
}
}
void player_sensors::bomb_solution() {
  if(!get<uint16_t>(0xd0)) {
    return;
  }
  auto const estimate{predict_bomb(e.vector<int32_t>(0x481d75), e.vector(0x481f48), e.get<uint32_t>(e.get<uint32_t>(0x481e6f) + 1))};
  e.set_vector(s + 0xc2, estimate.impacts[0]);
  weapon_sight_track();
  put<int16_t>(0x88, get<int16_t>(0x78));
  put<int16_t>(0x80, get<int16_t>(0x78));
  put<int16_t>(0x8a, get<int16_t>(0x7a));
  put<int16_t>(0x82, get<int16_t>(0x7a));
  put<int16_t>(0x70, 0);
  put<int16_t>(0x6e, 0);
  if(get(0x68) > 0) {
    int mode{0}; auto const pitch{get<int16_t>(0x7a)};
    if(e.get<int16_t>(0x481d6b) > 0 && e.get<int16_t>(0x463912) > pitch && e.get(0x481de1) < 600) { mode = e.get<int16_t>(0x463914) >= pitch ? 2 : 1; }
    if(mode == 1 && e.get<int16_t>(0x482046) > 0) { put<int16_t>(0x94, 1); e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 16); } else if(mode == 2) {
      int32_t factor{sine(pitch + 4096, sin)}; factor = factor < 0 ? 0 : factor * factor >> 14; factor = factor * factor >> 14; put<int16_t>(0x80, factor * get<int16_t>(0x80) >> 14);
      if((e.get<uint16_t>(0x462a30) & 1) && narrow16(int64_t{e.get(0x462b70)} - get<int16_t>(0x96)) > 32) {
        int32_t const yaw{get<int16_t>(0x80)};
        vector3s const local{narrow16(sine(yaw + 4096, sin) * 16135 >> 14), -2845, narrow16(sine(yaw, sin) * 16135 >> 14)};
        auto const basis{e.basis(0x481d63)};
        vector3s direction;
        for(size_t i{0}; i < 3; ++i) {
          direction[i] = narrow16((int64_t{basis[0][i]} * local[0] + int64_t{basis[1][i]} * local[1] + int64_t{basis[2][i]} * local[2]) >> 14);
        }
        auto point{e.vector<int32_t>(s + 0xc2)};
        if(sight_ground_intersection(point, e.vector<int32_t>(0x481d75), direction)) {
          e.set_vector(s + 0xc2, point);
          put<uint8_t>(0xd5, 9);
        }
      }
    }
  }
  put<int16_t>(0x82, std::max(get<int16_t>(0x82), e.get<int16_t>(0x463914)));
}
void player_sensors::release_point_solution() {
  auto const events{e.get<uint16_t>(0x462a30)};
  e.put<uint16_t>(0x462a30, events & ~16);
  if(events & 16) {
    put<uint8_t>(0xd5, 8);
    return;
  }
  if(!get<uint16_t>(0xd0)) {
    return;
  }
  e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 128);
  auto const point{e.vector<int32_t>(s + 0xc2)};
  auto const player{e.vector<int32_t>(0x481d75)};
  auto const estimate{predict_bomb(player, e.vector(0x481f48), e.get<uint32_t>(e.get<uint32_t>(0x481e6f) + 1))};
  auto const error{ai_difference(point, estimate.impacts[0])};
  auto const error_direction{ai_direction(error)};
  int32_t const remaining{narrow32(int64_t{approximate_distance(error)} * dot14(error_direction, horizontal_course(e)) >> 14)};
  put(0x90, narrow16(std::abs(int{narrow16(divide(remaining, horizontal_speed(e)))})));
  auto target_delta{ai_difference(point, player)};
  auto impact_delta{ai_difference(estimate.impacts[0], player)};
  put(0x68, approximate_distance(target_delta));
  put<int16_t>(0x70, approximate_distance(impact_delta) >> 8);
  target_delta[1] = 0;
  impact_delta[1] = 0;
  auto const target_direction{ai_direction(target_delta)};
  auto const impact_direction{ai_direction(impact_delta)};
  auto const cross{cross14(target_direction, impact_direction)};
  auto const angle{angle_atan2(cross[1], dot14(target_direction, impact_direction), atan)};
  int32_t const cue{std::clamp(angle, -1001, 1001) >> 1};
  put<int16_t>(0x88, cue);
  put<int16_t>(0x80, cue);
  for(auto off : {0x8aU, 0x82U, 0x6eU, 0x94U}) {
    put<int16_t>(off, 0);
  }
  if(get(0x68) > 0) {
    e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 16);
    if(e.get<int16_t>(0x481d6b) > 0 && get(0x90) < 8 && e.get<int16_t>(0x482046) > 0) {
      put<int16_t>(0x94, 1);
    }
  } else {
    e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 256);
  }
  if(get(0x90) > 1520 || (!get<int16_t>(0x94) && e.get<int16_t>(0x4628b0) == 1) || narrow16(std::abs(angle)) > 4096) {
    put(0x68, 0);
    put<uint8_t>(0xd5, 8);
    put<int16_t>(0x70, 0);
  }
  e.put<int16_t>(0x4628b0, get<int16_t>(0x94));
}
void player_sensors::cluster_solution() {
  if(!get<uint16_t>(0xd0)) {
    if(!weapon_sight_slew() || get(0x68) > 640000) {
      return;
    }
    auto const events{e.get<uint16_t>(0x462a30)};
    e.put<uint16_t>(0x462a30, events & ~16);
    if(!(events & 16)) {
      return;
    }
    auto const target{find_ground_target(e.vector<int32_t>(s + 0xc2), narrow32(int64_t{get(0x68)} * 1427 >> 14), get<uint16_t>(0x9a), 0)};
    e.reference(s + 0x5a, target);
    if(target) {
      put<uint16_t>(0xd0, get<uint16_t>(0xd2));
    }
    return;
  }
  auto const target{get<uint32_t>(0x5a)};
  auto const point{e.vector<int32_t>(target + 0x25)};
  auto const player{e.vector<int32_t>(0x481d75)};
  e.set_vector(s + 0xc2, point);
  weapon_sight_track();
  auto const estimate{predict_bomb(player, e.vector(0x481f48), e.get<uint32_t>(e.get<uint32_t>(0x481e6f) + 1))};
  if(estimate.count != 2) {
    throw format_error{"cluster sight needs two impact estimates"};
  }
  put<int16_t>(0x70, approximate_distance(ai_difference(player, estimate.impacts[0])) >> 8);
  put<int16_t>(0x6e, approximate_distance(ai_difference(player, estimate.impacts[1])) >> 8);
  put<int16_t>(0x80, get<int16_t>(0x78));
  put<int16_t>(0x82, divide(get<int16_t>(0x7a), 3));
  auto const remaining{narrow32(int64_t{approximate_distance(ai_difference(point, estimate.impacts[1]))} * dot14(e.vector(s + 0x62), horizontal_course(e)) >> 14)};
  auto const time{divide(remaining, horizontal_speed(e))};
  put(0x90, time < 0 ? -int64_t{time} : time);
  e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 128);
  if(!get<int16_t>(0xb8) || get(0x68) > 640000 || get<int16_t>(0x78) > 682 || get<int16_t>(0x78) < -682 || get<int16_t>(0x7a) > 0 || get<int16_t>(0x7a) < -1365) {
    reset_weapon();
    return;
  }
  auto const events{e.get<uint16_t>(0x462a30)};
  e.put<uint16_t>(0x462a30, events & ~16);
  if(events & 16) {
    reset_weapon();
    return;
  }
  int16_t const range{narrow16(get(0x68) >> 8)};
  if(range <= get<int16_t>(0x70) && range >= get<int16_t>(0x6e) && narrow16(std::abs(int{get<int16_t>(0x80)})) < 227 && e.get<int16_t>(0x481d6b) > 0 && e.get<int16_t>(0x482046) > 0) {
    put<int16_t>(0x94, 1);
    e.put<uint32_t>(0x481d30, e.get<uint32_t>(0x481d30) | 16);
  }
}

} // namespace flanker::simulation::detail
