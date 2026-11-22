#include "object_contact.h"
#include <algorithm>
#include "math/attitude.h"

namespace flanker::simulation::detail {

int32_t box_sweep(vector3s const &extents, vector3i const &start, vector3i const &end) {
  auto const code{[&](vector3i const &point){
    uint32_t out{0};
    for(size_t j{0}; j < 3; ++j) {
      if(point[j] > extents[j]) {
        out |= 2U << (j * 2);
      } else if(point[j] < -extents[j]) {
        out |= 1U << (j * 2);
      }
    }
    return out;
  }};
  auto const source{code(start)};
  auto dest{code(end)};
  if(source & dest) {
    return -16384;
  }
  if(!source) {
    return 0;
  }
  int32_t latest{0};
  int32_t earliest{16384};
  for(size_t j{0}; j < 3; ++j) {
    if(source & (3U << (j * 2))) {
      int32_t const radius{(source & (1U << (j * 2))) ? -extents[j] : extents[j]};
      auto const time{divide(narrow32((int64_t{radius} - start[j]) * 16384), narrow32(int64_t{end[j]} - start[j]))};
      if(latest < time) {
        latest = time;
        dest = 255U ^ (1U << (j * 2));
      }
      earliest = std::min(earliest, time);
    }
  }
  for(size_t j{0}; j < 3; ++j) {
    if(dest & (1U << (j * 2))) {
      auto const value{narrow32(int64_t{start[j]} + (narrow32((int64_t{end[j]} - start[j]) * latest) >> 14))};
      if(value < -extents[j] || value > extents[j]) {
        return -earliest;
      }
    }
  }
  return latest;
}

int32_t oriented_contact(world_state &e, uint32_t const actor, uint32_t const target) {
  basis3s source;
  basis3s inverse;
  for(uint32_t j{0}; j < 3; ++j) {
    source[j] = e.vector<int16_t>(actor + 0x13 + j * 6);
    inverse[j] = e.vector<int16_t>(target + 0x13 + j * 6);
  }
  inverse = transpose(inverse);
  auto const position{e.vector<int32_t>(target + 0x25)};
  auto const origin{e.vector<int32_t>(actor + 0x25)};
  auto const velocity{e.vector<int16_t>(actor + 0x95)};
  auto const other_velocity{e.vector<int16_t>(target + 0x95)};
  vector3i translation;
  vector3i relative;
  basis3s basis;
  for(size_t i{0}; i < 3; ++i) {
    int64_t shift{0};
    int64_t move{0};
    int64_t location{0};
    for(size_t j{0}; j < 3; ++j) {
      shift -= int64_t{inverse[j][i]} * position[j] >> 14;
      move += int64_t{inverse[j][i]} * (velocity[j] - other_velocity[j]) * 8;
      location += int64_t{inverse[j][i]} * origin[j];
    }
    translation[i] = narrow32((location >> 14) + shift);
    relative[i] = narrow32(move) >> 14;
    for(size_t j{0}; j < 3; ++j) {
      int64_t sum{0};
      for(size_t k{0}; k < 3; ++k) {
        sum += int64_t{inverse[k][i]} * source[j][k];
      }
      basis[j][i] = narrow16(narrow32(sum) >> 14);
    }
  }
  auto const model{e.get<uint32_t>(target + 0x7f)};
  if(model >= 364) {
    throw format_error{"collision target model outside original extent table"};
  }
  vector3s const extents{e.get<int16_t>(0x480330 + model * 2), e.get<int16_t>(0x4808e0 + model * 2), e.get<int16_t>(0x480608 + model * 2)};
  int32_t best{16384};
  auto const points{actor == 0x481d50 ? 5U : 1U};
  for(uint32_t n{0}; n < points; ++n) {
    vector3s const point{actor == 0x481d50 ? e.vector<int16_t>(0x4638d8 + n * 6) : vector3s{}};
    vector3i start;
    vector3i end;
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += int64_t{basis[j][i]} * point[j];
      }
      start[i] = narrow32((narrow32(sum) >> 14) + int64_t{translation[i]});
      end[i] = narrow32(int64_t{start[i]} + relative[i]);
    }
    auto fraction{box_sweep(extents, start, end)};
    if(fraction < 0) {
      fraction = -fraction;
    } else if(fraction < 2048) {
      vector3i position;
      vector3i precise;
      for(size_t j{0}; j < 3; ++j) {
        position[j] = narrow32(int64_t{origin[j]} + (velocity[j] * (fraction * 8) >> 14));
        precise[j] = shift_left(position[j], 3);
      }
      e.set_vector(actor + 0x25, position);
      e.set_vector(actor + 0x73, precise);
      return 0;
    }
    best = std::min(best, fraction);
  }
  return std::max(1, best >> 11);
}

} // namespace flanker::simulation::detail
