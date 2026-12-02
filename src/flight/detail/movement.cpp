#include "movement.h"
#include <algorithm>
#include <cstdlib>

namespace flanker::flight::detail {
namespace {

int32_t scaled(int32_t const a, int32_t const b, unsigned const shift) {
  return narrow32(int64_t{a} * b) >> shift;
}

} // anonymous namespace

motion_environment::motion_environment(data_tables const &image) {
  auto const sines{image.read(0x462454, 514)};
  auto const atans{image.read(0x462658, 514)};
  for(size_t i{0}; i < sine.size(); ++i) {
    sine[i] = binary_view{sines}.read<uint16_t>(i * 2);
    atan[i] = binary_view{atans}.read<uint16_t>(i * 2);
  }
  side_coefficient = binary_view{image.read(0x463ca8, 4)}.read<int32_t>(0);
  auto const ground{image.read(0x463b84, 14)};
  ground_height = binary_view{ground}.read<int32_t>(0);
  ground_origin = binary_view{ground}.read<int32_t>(4);
  for(size_t i{0}; i < 3; ++i) {
    wheel_offset[i] = binary_view{ground}.read<int16_t>(8 + i * 2);
  }
}

void body_transform(player_state &p, motion_environment const &e) {
  /// Convert the flight-path frame to the aircraft body, including the wheel contact offset.
  auto relative{identity_basis()};
  rotate(relative, 1, p.get<int16_t>(0xed), e.sine);
  rotate(relative, 2, p.get<int16_t>(0xeb), e.sine);
  p.set_basis(0x2d6, relative);
  if(p.get(0x1d8) != 3) {
    auto b{p.basis(0x21c)};
    rotate(b, 1, p.get<int16_t>(0xed), e.sine);
    int16_t const angle{p.get<int16_t>(0xeb)};
    if(narrow16(std::abs(int{angle})) < 227) {
      int16_t const rate{narrow16(divide(angle * 16384, 2607))};
      for(size_t i{0}; i < 3; ++i) {
        b[0][i] = narrow16(b[0][i] + (b[1][i] * rate >> 14));
      }
      b = orthonormalise14(b);
    } else {
      rotate(b, 2, angle, e.sine);
    }
    p.set_basis(0x13, b);
  }
  vector3i position;
  if(p.get(0x1d8) == 0) {
    p.put(0x232, e.ground_height);
    p.put(0x29e, shift_left(e.ground_height, 3));
    auto const b{p.basis(0x13)};
    vector3s offset;
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += int64_t{b[j][i]} * e.wheel_offset[j];
      }
      offset[i] = narrow16(narrow32(sum) >> 14);
    }
    position = {narrow32(int64_t{p.get(0x22e)} - offset[0]), narrow32(int64_t{e.ground_origin} - offset[1]), narrow32(int64_t{p.get(0x236)} - offset[2])};
    if(e.on_belly(p)) {
      position[1] = narrow32(int64_t{position[1]} - e.belly_drop);
    }
  } else {
    position = p.vector<int32_t>(0x22e);
  }
  p.set_vector(0x25, position);
  p.set_vector(0x2e8, p.vector<int32_t>(0x22e));
  basis3i precise;
  auto const body{p.basis(0x13)};
  for(size_t i{0}; i < 3; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      precise[i][j] = body[i][j] * 8;
    }
    position[i] = shift_left(position[i], 3);
  }
  p.set_basis(0x4f, precise);
  p.set_vector(0x73, position);
}

void movement(player_state &p, motion_environment const &e, bool const fine) {
  /// Called eight times per 16 Hz tick for SCE's fine movement path.
  int32_t const old_roll{std::abs(int{p.get<int16_t>(0xf3)})};
  if(p.get(0x1d8) == 0) {
    p.put<int16_t>(0xf5, !e.on_belly(p) && p.get(0x91) >= 8 ? divide(e.rudder * 2, p.get(0x91)) : 0);
    p.put<int16_t>(0xf7, 0);
    p.put<int16_t>(0x2f8, 0);
  } else {
    int32_t const slip{std::clamp(int{p.get<int16_t>(0xed)}, -910, 910)};
    int32_t const lateral{narrow32(int64_t{scaled(scaled(e.side_coefficient, slip, 12), p.get(0x320), 12)} + scaled(p.get<int16_t>(0x2da), p.get(0x314), 14))};
    p.put<int16_t>(0x2f8, lateral);
    int32_t const factor{divide(20090, std::max(8, p.get(0x91)))};
    p.put(0x1e4, factor);
    int16_t const yaw{narrow16(int64_t{(p.get<int16_t>(0x244) >> 5) - p.get<int16_t>(0x2f8) * 4} * factor >> 9)};
    p.put<int16_t>(0xf5, narrow16(std::abs(int{yaw})) < 2 ? 0 : yaw);
    p.put<int16_t>(0xf7, int64_t{p.get<int16_t>(0x2f6) * 4 - (p.get<int16_t>(0x224) >> 5)} * factor >> 9);
    if(old_roll < 10) {
      p.put<int16_t>(0xf3, 0);
    }
  }
  size_t const position_offset{fine ? 0x210U : 0x204U};
  auto position{p.vector<int32_t>(position_offset)};
  auto const velocity{p.vector(0x1fe)};
  for(size_t i{0}; i < 3; ++i) {
    position[i] = narrow32(int64_t{position[i]} + velocity[i]);
  }
  p.set_vector(position_offset, position);
  if(fine) {
    auto precise{position};
    for(auto &v : precise) {
      v >>= 2;
    }
    p.set_vector(0x29a, precise);
  }
  for(auto &v : position) {
    v >>= fine ? 5 : 2;
  }
  p.set_vector(0x22e, position);
  int32_t const acceleration{(p.get<int16_t>(0x2f4) - (p.get<int16_t>(0x21e) >> 7)) * 156};
  p.put(0x1f4, int64_t{p.get(0x1f4)} + (fine ? acceleration >> 3 : acceleration));
  if(fine && p.get(0x1d8) == 0 && p.get(0x91) == 0 && p.get<int16_t>(0x2f4) == 0) {
    p.put(0x1f4, 0);
  }
  auto rates{p.vector(0xf3)};
  int32_t const count{e.flight_model != model::retail || old_roll <= 512 ? 0 : (old_roll - 1) >> 9};
  int32_t const sign{rates[0] < 0 ? -1 : 1};
  if(count != 0) {
    rates[0] = narrow16(sign * (old_roll - count * 512));
  }
  auto b{p.basis(0x23a)};
  auto precise{p.basis<int32_t>(0x2a6)};
  for(int32_t chunk{0}; chunk <= count; ++chunk) {
    if(fine) {
      vector3i const rate{rates[0], rates[1], rates[2]};
      for(size_t i{0}; i < 2; ++i) {
        auto const change{cross17(precise[i], rate)};
        for(size_t j{0}; j < 3; ++j) {
          precise[i][j] = narrow32(int64_t{precise[i][j]} + change[j]);
        }
      }
      precise = correct_basis17(precise);
    } else {
      for(size_t i{0}; i < 2; ++i) {
        auto const change{cross14(b[i], rates)};
        for(size_t j{0}; j < 3; ++j) {
          b[i][j] = narrow16(b[i][j] + change[j]);
        }
      }
      b = correct_basis14(b);
    }
    rates = {narrow16(sign * 512), 0, 0};
  }
  if(fine) {
    precise[2] = cross17(precise[0], precise[1]);
    p.set_basis(0x2a6, precise);
    p.set_basis(0x276, transpose(precise));
    auto side{p.vector<int32_t>(0x2ca)};
    for(auto &v : side) {
      v >>= 3;
    }
    p.set_vector(0x24c, side);
    for(size_t i{0}; i < 3; ++i) {
      for(size_t j{0}; j < 3; ++j) {
        b[i][j] = narrow16(precise[i][j] >> 3);
      }
    }
  } else {
    b[2] = cross14(b[0], b[1]);
  }
  p.set_basis(0x23a, b);
  p.set_basis(0x21c, transpose(b));
  body_transform(p, e);
  b = p.basis(0x13);
  p.put(0x8d, angle_atan2(-b[0][2], b[0][0], e.atan) & 16383);
  p.put(0x1b2, angle_atan2(-b[2][1], b[1][1], e.atan));
  p.put(0x1b6, angle_atan2(b[0][1], integer_sqrt(static_cast<uint32_t>(b[0][0] * b[0][0] + b[0][2] * b[0][2])), e.atan));
}

} // namespace flanker::flight::detail
