#pragma once
#include <cstdint>
#include <filesystem>
#include <vector>
#include "io/binary.h"

namespace flanker {

class data_tables {
public:
  explicit data_tables(std::filesystem::path const &path);
  explicit data_tables(bytes contents);
  bytes read(uint32_t address, size_t count) const;
  void write(uint32_t address, bytes const &values);

private:
  struct section {
    uint32_t address{0};
    uint32_t extent{0};
    uint32_t stored{0};
    size_t offset{0};
  };
  bytes data;
  std::vector<section> sections;
};

} // namespace flanker
