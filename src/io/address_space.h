#pragma once
#include <array>
#include <map>
#include "resources/data_tables.h"

namespace flanker {

/// Bounded original-address data records with read-only bundled tables.
/// Stored addresses are keys, never host pointers or executable code.
class address_space {
public:
  explicit address_space(data_tables const &image) : image{image} {}
  data_tables const &image;
  std::map<uint32_t, bytes> blocks;

  std::span<uint8_t> mutable_bytes(uint32_t address, size_t size) {
    auto it{blocks.upper_bound(address)};
    if(it == blocks.begin()) {
      throw format_error{"unmapped compatibility record"};
    }
    --it;
    size_t const offset{address - it->first};
    binary_view{it->second}.range(offset, size);
    return std::span{it->second}.subspan(offset, size);
  }

  bytes read_bytes(uint32_t address, size_t size) const {
    auto it{blocks.upper_bound(address)};
    if(it != blocks.begin()) {
      --it;
      size_t const offset{address - it->first};
      if(offset <= it->second.size() && size <= it->second.size() - offset) {
        auto const source{std::span{it->second}.subspan(offset, size)};
        return {source.begin(), source.end()};
      }
    }
    return image.read(address, size);
  }

  void copy_from(address_space const &source, uint32_t address, size_t size) {
    auto const copy{source.read_bytes(address, size)};
    auto dest{mutable_bytes(address, size)};
    std::copy(copy.begin(), copy.end(), dest.begin());
  }

  template<typename value_type = int32_t>
  value_type get(uint32_t address) const {
    auto it{blocks.upper_bound(address)};
    if(it != blocks.begin()) {
      --it;
      if(address - it->first <= it->second.size() && sizeof(value_type) <= it->second.size() - (address - it->first)) {
        return binary_view{it->second}.read<value_type>(address - it->first);
      }
    }
    auto const data{image.read(address, sizeof(value_type))};
    return binary_view{data}.read<value_type>(0);
  }

  template<typename value_type = int16_t>
  std::array<value_type, 3> vector(uint32_t address) const {
    return {get<value_type>(address), get<value_type>(address + sizeof(value_type)), get<value_type>(address + sizeof(value_type) * 2)};
  }
  template<typename value_type>
  void set_vector(uint32_t address, std::array<value_type, 3> const &v) {
    for(uint32_t i{0}; i < 3; ++i) {
      put<value_type>(address + static_cast<uint32_t>(sizeof(value_type)) * i, v[i]);
    }
  }
  template<typename value_type = int16_t>
  std::array<std::array<value_type, 3>, 3> basis(uint32_t address) const {
    return {vector<value_type>(address), vector<value_type>(address + sizeof(value_type) * 3), vector<value_type>(address + sizeof(value_type) * 6)};
  }
  template<typename value_type>
  void set_basis(uint32_t address, std::array<std::array<value_type, 3>, 3> const &b) {
    for(uint32_t i{0}; i < 3; ++i) {
      set_vector(address + i * static_cast<uint32_t>(sizeof(value_type)) * 3, b[i]);
    }
  }

  template<typename value_type = int32_t>
  void put(uint32_t address, int64_t value) {
    auto it{blocks.upper_bound(address)};
    if(it == blocks.begin()) {
      throw format_error{"unmapped compatibility state"};
    }
    --it;
    size_t const offset{address - it->first};
    binary_view{it->second}.range(offset, sizeof(value_type));
    for(size_t i{0}; i < sizeof(value_type); ++i) {
      it->second[offset + i] = static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8));
    }
  }
};

} // namespace flanker
