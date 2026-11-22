#include "tactical_map.h"
#include <algorithm>
#include "render/world.h"

namespace flanker::detail {

tactical_map_state::tactical_map_state(address_space &state) : e{state} {
  for(uint32_t j{0}; j < atans.size(); ++j) {
    atans[j] = e.get<uint16_t>(0x462658 + j * 2);
  }
}
void tactical_map_state::reset() {
  e.set_vector(controller + 0x16, vector3i{0xee096, 0x4f5857, 0x14bd67});
  e.set_basis(controller + 4, basis3s{{{0, -16384, 0}, {16384, 0, 0}, {0, 0, 16384}}});
}
void tactical_map_state::key(int const code) {
  auto const c{controller};
  int const step{e.get(c + 0x1a) >> (e.get<uint32_t>(0x462da0) & 0x3c ? 3 : 5)};
  switch(code) {
  case 0x37:
    e.put(c + 0x1a, std::max(1050, narrow32(int64_t{e.get(c + 0x1a)} - step)));
    break;
  case 0x74:
    e.put(c + 0x1a, std::min(6000000, narrow32(int64_t{e.get(c + 0x1a)} + step)));
    break;
  case 0x48:
    e.put(c + 0x16, std::min(7000000, narrow32(int64_t{e.get(c + 0x16)} + step)));
    break;
  case 0x50:
    e.put(c + 0x16, std::max(-4500000, narrow32(int64_t{e.get(c + 0x16)} - step)));
    break;
  case 0x4b:
    e.put(c + 0x1e, std::max(-8500000, narrow32(int64_t{e.get(c + 0x1e)} - step)));
    break;
  case 0x4d:
    e.put(c + 0x1e, std::min(10000000, narrow32(int64_t{e.get(c + 0x1e)} + step)));
    break;
  case 0x4c:
    reset();
    break;
  default:
    break;
  }
  e.put<uint8_t>(flags_address, e.get<uint8_t>(flags_address) | 2);
}
void tactical_map_state::click(int const x, int const y) {
  if(e.get<uint8_t>(flags_address) & 1) {
    e.put(controller + 0x4b02c, narrow16(x));
    e.put(controller + 0x4b030, narrow16(y));
    e.put<uint8_t>(flags_address, (e.get<uint8_t>(flags_address) | 8) & ~4U);
  }
}
std::optional<std::array<int32_t, 4>> tactical_map_state::marker(uint32_t const a, uint32_t const type) {
  uint32_t const flags{e.get<uint32_t>(a + 0x87)};
  uint32_t const model{e.get<uint32_t>(a + 0x7f)};
  if(!(flags & 0x8000)) {
    return {};
  }
  model_transform const transform{e.basis(0x51aef8), e.vector<int32_t>(0x51af0a)};
  auto p{transform_position(transform, e.vector<int32_t>(a + 0x25))};
  if(p[2] < 10000) {
    return {};
  }
  for(uint32_t j{0}; j < 3; ++j) {
    p[j] = narrow32(int64_t{p[j]} * e.get<int16_t>(0x51aeea + j * 2) >> 14);
  }
  int const radius{e.get<int16_t>(0x47e9ac + model * 18) * 32};
  int const extent{narrow32(int64_t{radius} * e.get<int16_t>(0x51aeee) >> 14)};
  int const limit{narrow32(int64_t{radius} * 3 + p[2])};
  if(narrow32(int64_t{p[2]} + extent) < 1 || limit <= p[1] || p[1] <= -int64_t{limit} || limit <= p[0] || p[0] <= -int64_t{limit}) {
    return {};
  }
  int const x{divide(narrow32(int64_t{p[0] >> 5} * e.get<int16_t>(0x51aef0)), p[2] >> 5) + 320};
  int const y{divide(narrow32(int64_t{p[1] >> 5} * e.get<int16_t>(0x51aef2)), p[2] >> 5) + 240};
  if(x > 530 && y > 404) {
    return {};
  }
  if((e.get<uint8_t>(flags_address) & 8) && (type == 0x3007 || (flags & 0x10800))) {
    int const dx{narrow16(std::abs(int64_t{e.get(controller + 0x4b02c)} - x))};
    int const dy{narrow16(std::abs(int64_t{e.get(controller + 0x4b030)} - y))};
    // The original resets its nearest-distance local for every actor. Overlapping
    // hit boxes therefore select the last eligible object in traversal order.
    if(dx < 10 && dy < 10 && narrow16(dx + dy) < 100) {
      e.put<int16_t>(controller + 0x4b03c, e.get<int16_t>(a + 16));
      e.put<uint8_t>(flags_address, e.get<uint8_t>(flags_address) | 4);
    }
  }
  if((e.get<uint8_t>(flags_address) & 4) && e.get<uint16_t>(a + 16) == e.get<uint16_t>(controller + 0x4b03c)) {
    e.put(controller + 0x4b034, x);
    e.put(controller + 0x4b038, y);
    e.put<uint8_t>(flags_address, e.get<uint8_t>(flags_address) | 16);
  }
  uint32_t bitmap{0};
  if(type == 0x3007) {
    bitmap = 0x469cc0;
  } else if(flags & 0x10000) {
    int const angle{angle_atan2(e.get<int16_t>(a + 0x99), e.get<int16_t>(a + 0x95), atans)};
    int const group{(e.get(e.get<uint32_t>(a + 0xfb) + 4) & 15) - 1};
    if(group < 0 || group > 13) {
      throw format_error{"invalid tactical aircraft symbol group"};
    }
    bitmap = e.get<uint32_t>(0x469018 + static_cast<uint32_t>(((angle + 1024) & 0x3800) >> 9) + static_cast<uint32_t>(group) * 32);
  } else if(flags & 512) {
    switch(model) {
    case 34:
    case 35:
    case 188:
    case 250:
      bitmap = 0x47a6a8;
      break;
    case 103:
    case 175:
    case 225:
    case 241:
    case 242:
    case 243:
    case 244:
    case 264:
    case 270:
      bitmap = 0x47a2b0;
      break;
    default:
      break;
    }
  } else if(flags & 2048) {
    switch(model) {
    case 94:
    case 95:
      bitmap = 0x478ed8;
      break;
    case 41:
    case 199:
    case 216:
      bitmap = 0x4796c8;
      break;
    case 40:
    case 201:
    case 215:
    case 322:
      bitmap = 0x4792d0;
      break;
    case 272:
      bitmap = 0x479ac0;
      break;
    case 54:
    case 66:
    case 172:
    case 177:
    case 217:
    case 218:
      bitmap = 0x478ae0;
      break;
    default:
      break;
    }
  }
  if(!bitmap) {
    return {};
  }
  return std::array<int32_t, 4>{narrow32(bitmap), x, y, e.get<uint8_t>(controller + 0x26 + e.get<uint8_t>(a + 18))};
}

std::vector<uint32_t> tactical_map_state::visible(std::function<uint32_t(int16_t)> const &lookup) const {
  std::vector<uint32_t> out;
  auto const linked{[&](int side){
    auto p{e.get<uint32_t>(0x482450)};
    size_t visited{0};
    while(p) {
      if(++visited > 65536) {
        throw format_error{"cyclic tactical actor list"};
      }
      if(side < 0 || e.get<uint8_t>(p + 18) == side) {
        out.push_back(p);
      }
      p = e.get<uint32_t>(p + 8);
    }
  }};
  if(e.get<uint8_t>(flags_address) & 32) {
    linked(-1);
    return out;
  }
  int side{e.get<int16_t>(0x4643fc)};
  auto const enemy{[&](uint32_t p){
    if(p && e.get<uint8_t>(p + 18) != side) {
      out.push_back(p);
    }
  }};
  if(e.get<uint32_t>(0x481dd7) & 32768) {
    side = e.get<uint8_t>(0x481d62);
    int const count{e.get<uint16_t>(0x481b80) & 0x50 ? e.get<int16_t>(0x481b82) : 0};
    if(count > 10) {
      throw format_error{"invalid tactical sensor contact count"};
    }
    if(count > 0) {
      for(int j{0}; j < count; ++j) {
        enemy(e.get<uint32_t>(0x481b86 + static_cast<uint32_t>(j) * 8));
      }
    } else {
      enemy(e.get<uint32_t>(0x481bd6));
    }
    int const threats{e.get(0x481cc0)};
    if(threats < 0 || threats > 10) {
      throw format_error{"invalid tactical RWR contact count"};
    }
    for(int j{0}; j < threats; ++j) {
      enemy(e.get<uint32_t>(0x481c70 + static_cast<uint32_t>(j) * 8));
    }
  }
  auto const country{e.get<uint32_t>(0x468fd0 + static_cast<uint32_t>(side & 7) * 4)};
  if(country) {
    int remaining{e.get(country + 1)};
    uint32_t p{country + 5};
    for(int j{0}; remaining; ++j, p += 22) {
      if(j >= 40 || remaining < 0 || remaining > 40) {
        throw format_error{"invalid shared tactical contact table"};
      }
      if(auto const identifier = e.get<int16_t>(p)) {
        --remaining;
        enemy(lookup(identifier));
      }
    }
  }
  linked(side);
  return out;
}
} // namespace flanker::detail
