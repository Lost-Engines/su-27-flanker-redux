#include "mission_rules.h"
#include <algorithm>

namespace flanker::editor {
uint32_t permissions(uint8_t const classification) {
  std::array<uint32_t, 5> constexpr masks{0xfffff, 0x3951c, 0, 0x38520, 0x3fd63};
  return classification < masks.size() ? masks[classification] : 0;
}
uint16_t classify_object(uint16_t const flags, uint16_t const kind, uint8_t const side, uint8_t const leader, uint8_t const mission_side, uint8_t const classification) {
  if(flags & 1) {
    return flags | 0x30;
  }
  if(kind == 1) {
    if(side != mission_side || (classification != 4 && (classification != 3 || leader != 4))) {
      return flags | 0x10;
    }
  } else if(kind == 2) {
    if(side != mission_side || classification != 4) {
      return flags | 0x10;
    }
  } else {
    return flags | 0x10;
  }
  return flags;
}
bytes encode_password(std::string_view const password) {
  if(password.size() > 7 || password.find('\0') != std::string_view::npos) {
    throw format_error{"password must contain at most seven non-NUL characters"};
  }
  bytes result;
  for(auto i{password.rbegin()}; i != password.rend(); ++i) {
    result.push_back(static_cast<uint8_t>(static_cast<unsigned char>(*i) + 0x7a));
  }
  return result;
}
namespace {
void object_flags(mission &value, bool restrict) {
  for(auto &a : value.aircraft) {
    a.flags = static_cast<uint16_t>(a.flags & ~0x30U);
    if(restrict) {
      a.flags = classify_object(a.flags, 1, a.side, a.skills[0], value.header[10], value.header[11]);
    }
  }
  for(auto &r : value.records) {
    if(r.kind != 2 || r.payload.size() != 21) {
      continue;
    }
    auto flags{static_cast<uint16_t>(binary_view{r.payload}.read<uint16_t>(0) & ~0x30U)};
    if(restrict) {
      flags = classify_object(flags, 2, r.payload[2], 0, value.header[10], value.header[11]);
    }
    r.payload[0] = static_cast<uint8_t>(flags);
    r.payload[1] = static_cast<uint8_t>(flags >> 8);
  }
}
}
bool declassify(mission &value, std::string_view const password) {
  auto const encoded{encode_password(password)};
  if(encoded.size() != binary_view{value.header}.read<uint16_t>(28) || !std::ranges::equal(encoded, std::span{value.header}.subspan(30, encoded.size()))) {
    return false;
  }
  value.header[11] = 0;
  value.header[28] = value.header[29] = value.header[30] = 0;
  object_flags(value, false);
  return true;
}
void classify(mission &value, uint8_t const classification, std::string_view const password) {
  if(classification > 4) {
    throw format_error{"invalid mission classification"};
  }
  auto const encoded{encode_password(password)};
  value.header[11] = classification;
  std::fill(value.header.begin() + 28, value.header.begin() + 38, 0);
  if(classification) {
    value.header[28] = static_cast<uint8_t>(encoded.size());
    std::ranges::copy(encoded, value.header.begin() + 30);
  }
  object_flags(value, classification != 0);
}
} // namespace flanker::editor
