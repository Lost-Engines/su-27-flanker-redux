#include "attitude.h"
#include <algorithm>
#include <cstdlib>

namespace flanker {

int32_t dot14(vector3s const &a, vector3s const &b) {
  int64_t sum{0};
  for(size_t i{0}; i < 3; ++i) {
    sum += int64_t{a[i]} * b[i];
  }
  return narrow32(sum) >> 14;
}

vector3s cross14(vector3s const &a, vector3s const &b) {
  vector3s result;
  for(size_t i{0}; i < 3; ++i) {
    size_t const j{(i + 1) % 3};
    size_t const k{(i + 2) % 3};
    result[i] = narrow16(narrow32(int64_t{a[j]} * b[k] - int64_t{a[k]} * b[j]) >> 14);
  }
  return result;
}

std::pair<vector3s, uint32_t> normalise14(vector3s vector) {
  int32_t maximum{std::max({narrow16(std::abs(int{vector[0]})), narrow16(std::abs(int{vector[1]})), narrow16(std::abs(int{vector[2]}))})};
  if(maximum <= 0) {
    vector[0] = 16384;
    return {vector, static_cast<uint16_t>(maximum)};
  }
  int shift{0};
  if(maximum >= 16384) {
    for(auto &value : vector) {
      value = narrow16(value >> 1);
    }
    shift = -1;
  } else if(maximum < 8192) {
    while(maximum < 8192) {
      maximum *= 2;
      ++shift;
    }
    for(auto &value : vector) {
      value = narrow16(shift_left(value, static_cast<unsigned>(shift)));
    }
  }
  uint32_t square{0};
  for(auto const value : vector) {
    square += static_cast<uint32_t>(value * value);
  }
  uint32_t const length{integer_sqrt(square)};
  for(auto &value : vector) {
    value = narrow16(divide(value * 16384, length));
  }
  return {vector, shift < 0 ? length * 2 : length >> shift};
}

basis3s orthonormalise14(basis3s const &basis) {
  auto const a{normalise14(basis[0]).first};
  auto b{normalise14(basis[1]).first};
  int16_t const correction{narrow16(-narrow16(dot14(b, a)))};
  for(size_t i{0}; i < 3; ++i) {
    b[i] = narrow16(b[i] + (a[i] * correction >> 14));
  }
  b = normalise14(b).first;
  return {a, b, cross14(a, b)};
}

basis3s correct_basis14(basis3s const &basis) {
  /// The legacy path uses one Newton correction, preserving its rounding order.
  auto const &a{basis[0]};
  auto const &b{basis[1]};
  int32_t const aa{dot14(a, a)};
  int32_t const bb{dot14(b, b)};
  int32_t const correction{divide(int64_t{dot14(a, b) >> 1} * 16384, (aa >> 1) + (bb >> 1))};
  int32_t const sa{divide(0x8000000, aa) + 8192};
  int32_t const sb{divide(0x8000000, bb) + 8192};
  basis3s result;
  for(size_t i{0}; i < 3; ++i) {
    result[0][i] = narrow16((int64_t{sa} * a[i] >> 14) - (int64_t{correction} * b[i] >> 14));
    result[1][i] = narrow16((int64_t{sb} * b[i] >> 14) - (int64_t{correction} * a[i] >> 14));
  }
  result[2] = cross14(result[0], result[1]);
  return result;
}

int32_t multiply17(int32_t const a, int32_t const b) {
  return narrow32(int64_t{a} * b >> 17);
}

int32_t divide17(int32_t const a, int32_t const b) {
  return divide(int64_t{a} * 131072, b);
}

int32_t dot17(vector3i const &a, vector3i const &b) {
  int64_t sum{0};
  for(size_t i{0}; i < 3; ++i) {
    sum += multiply17(a[i], b[i]);
  }
  return narrow32(sum);
}

vector3i cross17(vector3i const &a, vector3i const &b) {
  vector3i result;
  for(size_t i{0}; i < 3; ++i) {
    size_t const j{(i + 1) % 3};
    size_t const k{(i + 2) % 3};
    result[i] = narrow32(int64_t{multiply17(a[j], b[k])} - multiply17(a[k], b[j]));
  }
  return result;
}

basis3i correct_basis17(basis3i const &basis) {
  auto const &a{basis[0]};
  auto const &b{basis[1]};
  int32_t const aa{dot17(a, a)};
  int32_t const bb{dot17(b, b)};
  int32_t const correction{divide17(dot17(a, b), narrow32(int64_t{aa} + bb))};
  int32_t const sa{divide17(narrow32(int64_t{aa} + 131072), narrow32(int64_t{2} * aa))};
  int32_t const sb{divide17(narrow32(int64_t{bb} + 131072), narrow32(int64_t{2} * bb))};
  basis3i result;
  for(size_t i{0}; i < 3; ++i) {
    result[0][i] = narrow32(int64_t{multiply17(sa, a[i])} - multiply17(correction, b[i]));
    result[1][i] = narrow32(int64_t{multiply17(sb, b[i])} - multiply17(correction, a[i]));
  }
  result[2] = cross17(result[0], result[1]);
  return result;
}

vector3i normalise17(vector3i const &vector) {
  uint64_t square{0};
  for(auto const value : vector) {
    square += static_cast<uint64_t>(int64_t{value} * value);
  }
  uint64_t remainder{square};
  uint64_t root{0};
  uint64_t bit{uint64_t{1} << 62};
  while(bit > remainder) {
    bit >>= 2;
  }
  while(bit != 0) {
    if(remainder >= root + bit) {
      remainder -= root + bit;
      root = (root >> 1) + bit;
    } else {
      root >>= 1;
    }
    bit >>= 2;
  }
  vector3i result;
  for(size_t i{0}; i < 3; ++i) {
    result[i] = divide(int64_t{vector[i]} * 131072, static_cast<int64_t>(root));
  }
  return result;
}

basis3i orthonormalise17(basis3i const &basis) {
  auto const a{normalise17(basis[0])};
  auto b{normalise17(basis[1])};
  int32_t const correction{narrow32(-int64_t{dot17(b, a)})};
  for(size_t i{0}; i < 3; ++i) {
    b[i] = narrow32(int64_t{b[i]} + multiply17(correction, a[i]));
  }
  b = normalise17(b);
  return {a, b, cross17(a, b)};
}

void rotate17(basis3i &basis, size_t const axis, int32_t const angle, sine_table const &table) {
  int32_t const s{sine(angle, table) * 8};
  int32_t const c{sine(angle + 4096, table) * 8};
  size_t const a{(axis + 1) % 3};
  size_t const b{(axis + 2) % 3};
  auto const left{basis[a]};
  auto const right{basis[b]};
  for(size_t i{0}; i < 3; ++i) {
    basis[a][i] = narrow32(int64_t{multiply17(left[i], c)} + multiply17(right[i], s));
    basis[b][i] = narrow32(int64_t{multiply17(right[i], c)} - multiply17(left[i], s));
  }
}

int32_t angle_atan2(int32_t y, int32_t x, angle_table const &table) {
  y = std::max(-32767, int{narrow16(y)});
  x = std::max(-32767, int{narrow16(x)});
  uint32_t flags{(y < 0 ? 16U : 0U) | (x < 0 ? 8U : 0U)};
  y = std::abs(y);
  x = std::abs(x);
  int32_t angle{0};
  if(x == y) {
    angle = x != 0 ? 2048 : 0;
  } else {
    if(x < y) {
      std::swap(x, y);
      flags |= 4;
    }
    uint32_t const ratio{static_cast<uint32_t>(y) * 65536U / static_cast<uint32_t>(x)};
    size_t const index{ratio >> 8};
    angle = table[index] + (((table[index + 1] - table[index]) & 255) * static_cast<int32_t>(ratio & 255) >> 8);
  }
  switch(flags) {
  case 0:
    return angle;
  case 4:
    return 4096 - angle;
  case 8:
    return 8192 - angle;
  case 12:
    return angle + 4096;
  case 16:
    return -angle;
  case 20:
    return angle - 4096;
  case 24:
    return angle - 8192;
  default:
    return -(angle + 4096);
  }
}

} // namespace flanker
