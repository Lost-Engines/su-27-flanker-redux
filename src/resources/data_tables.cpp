#include "data_tables.h"
#include <algorithm>
#include <utility>

namespace flanker {

data_tables::data_tables(std::filesystem::path const &path) : data_tables{read_file(path)} {
}

data_tables::data_tables(bytes contents) : data{std::move(contents)} {
  /// Read extracted SCE 1.5 tables; stored addresses are data keys, never host pointers
  binary_view const file{data, "SCE 1.5 data tables"};
  binary_reader reader{file};
  file.require(file.string(0, 8) == "SCE15T01", "unsupported table format");
  reader.take(8);
  auto const count{reader.read<uint32_t>()};
  file.require(count > 0 && count <= 16, "invalid section count");
  for(uint32_t i{0}; i < count; ++i) {
    section value;
    value.address = reader.read<uint32_t>();
    value.extent = reader.read<uint32_t>();
    value.stored = reader.read<uint32_t>();
    value.offset = reader.position();
    file.require(value.extent > 0 && value.extent <= 16U * 1024U * 1024U && value.stored <= value.extent, "invalid section size");
    file.require(uint64_t{value.address} + value.extent <= (uint64_t{1} << 32), "wrapped section address");
    reader.take(value.stored);
    sections.push_back(value);
  }
  reader.done();
  std::ranges::sort(sections, {}, &section::address);
  for(size_t i{1}; i < sections.size(); ++i) {
    file.require(uint64_t{sections[i - 1].address} + sections[i - 1].extent <= sections[i].address, "overlapping sections");
  }
}

bytes data_tables::read(uint32_t const address, size_t const count) const {
  /// Preserve the zero-initialised tail of each original data section
  for(auto const &value : sections) {
    if(address >= value.address && address - value.address <= value.extent && count <= value.extent - (address - value.address)) {
      size_t const delta{address - value.address};
      bytes result(count, 0);
      if(delta < value.stored) {
        auto const length{std::min(count, value.stored - delta)};
        std::copy_n(data.data() + value.offset + delta, length, result.begin());
      }
      return result;
    }
  }
  throw format_error{"table lies outside the bundled data sections"};
}

void data_tables::write(uint32_t const address, bytes const &values) {
  for(auto const &s : sections) {
    if(address >= s.address && address - s.address <= s.stored && values.size() <= s.stored - (address - s.address)) {
      std::ranges::copy(values, data.data() + s.offset + (address - s.address));
      return;
    }
  }
  throw format_error{"table edit lies outside the stored data"};
}

} // namespace flanker
