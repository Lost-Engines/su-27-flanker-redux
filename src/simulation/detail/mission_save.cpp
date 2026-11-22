#include "mission_save.h"
#include <algorithm>
#include "render/actor_animation.h"
#include "simulation/detail/formation.h"

namespace flanker::simulation::detail {
namespace {
void append(bytes &out, auto value) {
  using T = decltype(value);
  auto const bits{static_cast<std::make_unsigned_t<T>>(value)};
  for(size_t j{0}; j < sizeof(T); ++j) {
    out.push_back(static_cast<uint8_t>(bits >> (8 * j)));
  }
}
void copy(bytes &out,world_state const &e,uint32_t p,size_t n) {
  auto const b{e.read_bytes(p,n)};
  out.insert(out.end(),b.begin(),b.end());
}
void check_chain(size_t n) {
  if(n > 65536) { throw format_error{"cyclic mission export list"}; }
}
void check_aircraft(uint8_t route,uint8_t payload) {
  if(!route || route > 32 || payload > 12) { throw format_error{"invalid saved aircraft route or payload count"}; }
}
} // anonymous namespace
mission_record save_aircraft(world_state &e,uint32_t const actor) {
  auto const count{std::max(1,formation_depth(e,formation_tail(e,actor)))};
  if(count > 4) { throw format_error{"saved formation exceeds four aircraft"}; }
  e.put<uint32_t>(actor + 0xb6,0); e.put<uint8_t>(actor + 0xaa,count - 1);
  for(uint32_t j{static_cast<uint32_t>(count)}; j < 4; ++j) { e.put<uint8_t>(actor + 0xae + j,0); }
  auto const route_count{e.get<uint8_t>(actor + 0x101)}, payload_count{e.get<uint8_t>(actor + 0xad)}; check_aircraft(route_count,payload_count);
  e.put<uint8_t>(actor + 0xac,route_count); mission_record result{1,e.read_bytes(actor + 0xa6,20)};
  for(uint32_t j{0}; j < payload_count; ++j) { e.put<uint16_t>(actor + 0xba + j * 4,e.get<uint16_t>(actor + 0x129 + j * 6)); }
  copy(result.payload,e,actor + 0xba,payload_count * 4U);
  auto position{e.vector<int32_t>(actor + 0x25)}; bool const grounded{position[1] <= e.get(e.get<uint32_t>(actor + 0xfb) + 0x3b)};
  if(grounded) { position[1] = 0; } for(auto v : position) { append(result.payload,v); }
  append(result.payload,grounded ? int16_t{0} : e.get<int16_t>(actor + 0x91)); append(result.payload,static_cast<uint16_t>(grounded)); append(result.payload,static_cast<uint16_t>(count));
  copy(result.payload,e,e.get<uint32_t>(actor + 0x103) + 18,(route_count - 1U) * 18);
  append(result.payload,e.get<uint16_t>(actor + 0xff)); return result;
}
} // anonymous namespace
mission_record save_aircraft(world_state &e, uint32_t const actor) {
  auto const count{std::max(1, formation_depth(e, formation_tail(e, actor)))};
  if(count > 4) {
    throw format_error{"saved formation exceeds four aircraft"};
  }
  e.put<uint32_t>(actor + 0xb6, 0);
  e.put<uint8_t>(actor + 0xaa, count - 1);
  for(uint32_t j{static_cast<uint32_t>(count)}; j < 4; ++j) {
    e.put<uint8_t>(actor + 0xae + j, 0);
  }
  auto const route_count{e.get<uint8_t>(actor + 0x101)};
  auto const payload_count{e.get<uint8_t>(actor + 0xad)};
  check_aircraft(route_count, payload_count);
  e.put<uint8_t>(actor + 0xac, route_count);
  mission_record result{1, e.read_bytes(actor + 0xa6, 20)};
  for(uint32_t j{0}; j < payload_count; ++j) {
    e.put<uint16_t>(actor + 0xba + j * 4, e.get<uint16_t>(actor + 0x129 + j * 6));
  }
  copy(result.payload, e, actor + 0xba, payload_count * 4U);
  auto position{e.vector<int32_t>(actor + 0x25)};
  bool const grounded{position[1] <= e.get(e.get<uint32_t>(actor + 0xfb) + 0x3b)};
  if(grounded) {
    position[1] = 0;
  }
  for(auto v : position) {
    append(result.payload, v);
  }
  append(result.payload, grounded ? int16_t{0} : e.get<int16_t>(actor + 0x91));
  append(result.payload, static_cast<uint16_t>(grounded));
  append(result.payload, static_cast<uint16_t>(count));
  copy(result.payload, e, e.get<uint32_t>(actor + 0x103) + 18, (route_count - 1U) * 18);
  append(result.payload, e.get<uint16_t>(actor + 0xff));
  return result;
}
mission_record save_launch(world_state const &e, uint32_t const task) {
  auto const descriptor{e.get<uint32_t>(task + 12)};
  auto const route_count{e.get<uint8_t>(descriptor + 6)};
  auto const payload_count{e.get<uint8_t>(descriptor + 7)};
  check_aircraft(route_count, payload_count);
  mission_record result{1, e.read_bytes(descriptor, 16)};
  append(result.payload, e.get<uint32_t>(task + 8) - e.get<uint32_t>(0x462b70));
  copy(result.payload, e, descriptor + 20, payload_count * 4U);
  copy(result.payload, e, e.get<uint32_t>(task + 16), route_count * 18U);
  append(result.payload, e.get<uint16_t>(task + 24));
  return result;
}
mission_record save_failure(world_state const &e, uint32_t const task) {
  mission_record result{8, {}};
  append(result.payload, e.get<uint16_t>(task + 12));
  // 0x429460 subtracts the clock from its remaining-duration field, rather
  // than the scheduled deadline. Preserve the original saved-record arithmetic.
  auto const delay{e.get<uint32_t>(task + 14) - e.get<uint32_t>(0x462b70)};
  append(result.payload, delay);
  append(result.payload, delay);
  return result;
}
std::vector<mission_record> save_actors(world_state &e) {
  std::vector<mission_record> result;
  auto p{e.get<uint32_t>(0x482450)};
  for(size_t n{0}; p; p = e.get<uint32_t>(p + 8), ++n) {
    check_chain(n);
    auto const type{actor_class(e, p)};
    if(type == 0x3005 || type == 0x3006) {
      if(!e.get<uint16_t>(p + 0x175) && !e.get<uint32_t>(p + 0x171)) {
        result.push_back(save_aircraft(e, p));
      }
    } else if(type == 0x3009 || type == 0x300a || (type >= 0x3011 && type <= 0x3015)) {
      e.put<uint16_t>(p + 0xaa, e.get<uint16_t>(p + 0xaa) & ~64U);
      result.push_back({2, e.read_bytes(p + 0xaa, 21)});
    }
  }
  p = e.get<uint32_t>(0x46444c);
  for(size_t n{0}; p; p = e.get<uint32_t>(p + 4), ++n) {
    check_chain(n);
    auto const actor{e.get<uint32_t>(p)};
    if(actor_class(e, actor) == 0x3001) {
      result.push_back({2, e.read_bytes(actor + 0xaa, 21)});
    }
  }
  p = e.get<uint32_t>(0x464450);
  for(size_t n{0}; p; p = e.get<uint32_t>(p + 21),++n) { check_chain(n); e.put<uint8_t>(p,e.get<uint8_t>(p) | 128); result.push_back({2,e.read_bytes(p,21)}); }
  return result;
}
std::vector<mission_record> save_tasks(world_state const &e) {
  std::vector<mission_record> result; auto p{e.get<uint32_t>(0x47e270)};
  for(size_t n{0}; p; p = e.get<uint32_t>(p + 4),++n) {
    check_chain(n); auto const type{e.get<uint32_t>(p)};
    if(type == 0x45e5b0) { result.push_back(save_launch(e,p)); } else if(type == 0x45e5a0) { result.push_back(save_failure(e,p)); }
  }
  return result;
}
} // namespace flanker::simulation::detail
