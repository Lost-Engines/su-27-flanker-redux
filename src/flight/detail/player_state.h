#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include "io/binary.h"

namespace flanker::flight::detail {

class player_state {
public:
  /// Private compatibility representation for comparing entire original state records.
  std::array<uint8_t, 0x340> data{};

  template<typename value_type = int32_t>
  value_type get(size_t const offset) const {
    return binary_view{data}.read<value_type>(offset);
  }

  template<typename value_type = int32_t>
  void put(size_t const offset, int64_t const value) {
    binary_view{data}.range(offset, sizeof(value_type));
    for(size_t i{0}; i < sizeof(value_type); ++i) {
      data[offset + i] = static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8));
    }
  }

  bool gear_down() const { return (get<uint16_t>(0x107) & 1) != 0; }

  template<typename value_type = int16_t>
  std::array<value_type, 3> vector(size_t const offset) const {
    return {get<value_type>(offset), get<value_type>(offset + sizeof(value_type)), get<value_type>(offset + sizeof(value_type) * 2)};
  }

  template<typename value_type>
  void set_vector(size_t const offset, std::array<value_type, 3> const &values) {
    for(size_t i{0}; i < 3; ++i) {
      put<value_type>(offset + i * sizeof(value_type), values[i]);
    }
  }

  template<typename value_type = int16_t>
  std::array<std::array<value_type, 3>, 3> basis(size_t const offset) const {
    return {vector<value_type>(offset), vector<value_type>(offset + sizeof(value_type) * 3), vector<value_type>(offset + sizeof(value_type) * 6)};
  }

  template<typename value_type>
  void set_basis(size_t const offset, std::array<std::array<value_type, 3>, 3> const &values) {
    for(size_t i{0}; i < 3; ++i) {
      set_vector(offset + i * sizeof(value_type) * 3, values[i]);
    }
  }
};

} // namespace flanker::flight::detail
