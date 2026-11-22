#include "actor_codec.h"
#include <algorithm>
#include "flight/actuators.h"
#include "render/actor_animation.h"

namespace flanker::network {
namespace {
template<typename T> void append(bytes &output, T value) {
  for(size_t i{0}; i < sizeof(T); ++i) {
    output.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8)));
  }
}
uint16_t length(vector3s const &v) {
  uint32_t square{0};
  for(auto n : v) {
    square += static_cast<uint32_t>(n * n);
  }
  return integer_sqrt(square);
}
}
vector3s actor_codec::orientation(uint32_t const a) const {
  auto const b{e.basis(a + 0x13)};
  auto const horizontal{integer_sqrt(static_cast<uint32_t>(b[0][0] * b[0][0]) + static_cast<uint32_t>(b[0][2] * b[0][2]))};
  return {narrow16(angle_atan2(-b[0][2], b[0][0], angles) & 16383),
    narrow16(angle_atan2(b[0][1], horizontal, angles)), narrow16(angle_atan2(-b[2][1], b[1][1], angles))};
}
basis3s actor_codec::basis(vector3s const &v) const {
  auto b{identity_basis()};
  rotate(b, 1, v[0], sines);
  rotate(b, 2, v[1], sines);
  rotate(b, 0, v[2], sines);
  return b;
}
void actor_codec::write_base(uint32_t const a, bytes &out, bool const moving) {
  auto const flags{e.get<uint8_t>(a + 0xa1)};
  append(out, flags);
  if(flags & 1) {
    append(out, static_cast<uint8_t>(actor_class(e, a)));
    append(out, e.get<uint32_t>(a + 0x7f));
    append(out, e.get<uint8_t>(a + 0x12));
    append(out, e.get<uint32_t>(a + 0x83));
    append(out, e.get<uint32_t>(a + 0x87));
  }
  if(flags & 4) {
    for(auto v : e.vector<int32_t>(a + 0x25)) {
      append(out, v);
    }
    for(auto v : e.vector(a + 0x95)) {
      append(out, v);
    }
    for(auto v : orientation(a)) {
      append(out, v);
    }
  }
  if(flags & 2) {
    append(out, e.get<uint8_t>(a + 0x8c));
    append(out, e.get<uint8_t>(a + 0x8b));
  }
  if(moving && (flags & 1)) {
    append(out, e.get<uint32_t>(a + 0xa2));
  }
}
uint32_t actor_codec::read_base(uint32_t const a, binary_reader &in, bool const moving) {
  auto const flags{in.read<uint8_t>()};
  if(flags & 1) {
    in.read<uint8_t>();
    e.put<uint32_t>(a + 0x7f, in.read<uint32_t>());
    e.put<uint8_t>(a + 0x12, in.read<uint8_t>());
    e.put<uint32_t>(a + 0x83, in.read<uint32_t>());
    e.put<uint32_t>(a + 0x87, in.read<uint32_t>() | 0x280000U);
  }
  if(flags & 4) {
    for(uint32_t i{0}; i < 3; ++i) {
      e.put(a + 0x25 + i * 4, in.read<int32_t>());
    }
    for(uint32_t i{0}; i < 3; ++i) {
      e.put<int16_t>(a + 0x95 + i * 2, in.read<int16_t>());
    }
    vector3s const attitude{in.read<int16_t>(), in.read<int16_t>(), in.read<int16_t>()};
    auto const b{basis(attitude)};
    e.set_basis(a + 0x13, b);
    e.set_basis(a + 0x31, b);
    e.set_vector(a + 0x43, e.vector<int32_t>(a + 0x25));
    e.put(a + 0x91, narrow16(length(e.vector(a + 0x95))));
    for(uint32_t i{0}; i < 9; ++i) {
      e.put(a + 0x4f + i * 4, b[i / 3][i % 3] * 8);
    }
    for(uint32_t i{0}; i < 3; ++i) {
      e.put(a + 0x73 + i * 4, shift_left(e.get(a + 0x25 + i * 4), 3));
    }
  }
  if(flags & 2) {
    e.put<uint8_t>(a + 0x8c, in.read<uint8_t>());
    e.put<uint8_t>(a + 0x8b, in.read<uint8_t>());
  }
  if(moving && (flags & 1)) {
    e.put<uint32_t>(a + 0xa2, in.read<uint32_t>());
  }
  return flags;
}
void actor_codec::write_aircraft(uint32_t const a, bytes &out) {
  auto stores{static_cast<uint16_t>(e.get<uint16_t>(a + 0x11d) & 0xfff)};
  e.put<uint16_t>(a + 0x11d, 0);
  auto flags{e.get<uint8_t>(a + 0xa1)};
  if(flags & 32) {
    stores = 0xfff;
  } else if(stores) {
    flags |= 32;
  }
  auto changing{e.get<uint16_t>(a + 0x109)};
  if((changing & 0x8000) || e.get<uint8_t>(a + 0x181)) {
    e.put<uint16_t>(a + 0x109, changing & 0x7fff);
    flags |= 16;
  }
  if(e.get<uint8_t>(a + 0x8c) & 0xc0) {
    e.put<uint8_t>(a + 0x8c, e.get<uint8_t>(a + 0x8c) & 0x3f);
    flags |= 2;
  }
  e.put<uint8_t>(a + 0xa1, flags);
  write_base(a, out, true);
  if(flags & 1) {
    e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x100000U);
    auto const definition{e.get<uint32_t>(a + 0xfb)};
    uint8_t index{0};
    if(definition) {
      if(definition < 0x4663e0 || (definition - 0x4663e0) % 99 || (definition - 0x4663e0) / 99 >= 14) {
        throw format_error{"invalid network aircraft definition"};
      }
      index = static_cast<uint8_t>((definition - 0x4663e0) / 99);
    }
    append(out, e.get<uint8_t>(a + 0xea));
    append(out, index);
    auto const name{e.get<uint32_t>(a + 0x17d)};
    bytes text;
    if(name) {
      for(uint32_t i{0}; ; ++i) {
        if(i > 65535) {
          throw format_error{"oversized aircraft name"};
        }
        auto const c{e.get<uint8_t>(name + i)};
        if(!c) {
          break;
        }
        text.push_back(c);
      }
    }
    append(out, static_cast<uint16_t>(text.size()));
    out.insert(out.end(), text.begin(), text.end());
    flags &= 0x3f;
    e.put<uint8_t>(a + 0xa1, flags);
  }
  if(flags & 16) {
    append(out, e.get<uint8_t>(a + 0x107));
    append(out, e.get<uint8_t>(a + 0x181));
    e.put<uint8_t>(a + 0x181, 0);
  }
  if(flags & 32) {
    append(out, stores);
    for(uint32_t i{0}; i < 12; ++i) {
      if(stores & (1U << i)) {
        auto const p{a + 0x129 + i * 6};
        auto const weapon{e.get<uint32_t>(p + 2)};
        append(out, weapon ? e.get<uint8_t>(weapon) : uint8_t{0});
        append(out, e.get<uint16_t>(p));
      }
    }
  }
  if(flags & 0xc0) {
    for(auto v : orientation(a)) {
      append(out, v);
    }
    if(flags & 64) {
      for(uint32_t i{0}; i < 3; ++i) {
        append(out, e.get<int16_t>(a + 0x25 + i * 4));
      }
      for(auto v : e.vector(a + 0x95)) {
        append(out, v);
      }
      if(!(e.get<uint32_t>(a + 0x87) & 0x20000)) {
        append(out, e.get<int16_t>(a + 0xeb));
      }
    } else {
      for(auto v : e.vector<int32_t>(a + 0x25)) {
        append(out, v);
      }
    }
  }
  auto const tick{e.get(0x462b70)};
  if(e.get(0x46564c) != tick) {
    e.put(0x46564c, tick);
    auto const next{narrow32(int64_t{e.get(0x465650)} - 1)};
    e.put(0x465650, next < 0 ? 6 : next);
  }
  e.put<uint8_t>(a + 0xa1, e.get<uint32_t>(0x465650) < 1 ? 128 : 64);
}
uint32_t actor_codec::read_aircraft(uint32_t const a, binary_reader &in) {
  auto const flags{read_base(a, in, true)};
  if(flags & 1) {
    e.put<uint8_t>(a + 0xea, in.read<uint8_t>());
    auto const index{in.read<uint8_t>()};
    auto const n{in.read<uint16_t>()};
    auto const text{in.take(n)};
    if(!text.empty() && text[0]) {
      auto const p{e.allocate(static_cast<size_t>(n) + 1)};
      auto b{e.mutable_bytes(p, static_cast<size_t>(n) + 1)};
      std::copy(text.begin(), text.end(), b.begin());
      b[n] = 0;
      e.put<uint32_t>(a + 0x17d, p);
    } else {
      auto const p{e.allocate(static_cast<size_t>(n) + 1)};
      e.blocks.erase(p);
    } // Original allocates and frees even an empty string.
    if(index >= 14) {
      return 0xffffff00;
    }
    auto const definition{0x4663e0U + index * 99U};
    e.put<uint32_t>(a + 0xfb, definition);
    e.put<uint32_t>(a + 0x125, e.get<uint32_t>(definition + 0x5b));
  }
  if(flags & 16) {
    auto const mask{in.read<uint8_t>()};
    flight::actuator_values limits;
    for(uint32_t i{0}; i < limits.size(); ++i) {
      limits[i] = e.get<int16_t>(0x465948 + i * 2);
    }
    flight::actuators v;
    if(flags & 1) {
      v = flight::actuators::initialise(mask, e.get(0x462b70), limits);
    } else {
      v = {e.get<uint16_t>(a + 0x107), e.get<uint16_t>(a + 0x109), e.get(a + 0x10b), {}};
      for(uint32_t i{0}; i < limits.size(); ++i) {
        v.values[i] = e.get<int16_t>(a + 0x10f + i * 2);
      }
      v.change(flight::actuator_change::replace, mask, e.get(0x462b70), limits);
    }
    e.put<uint16_t>(a + 0x107, v.desired);
    e.put<uint16_t>(a + 0x109, v.changing);
    e.put(a + 0x10b, v.tick);
    for(uint32_t i{0}; i < limits.size(); ++i) {
      e.put<int16_t>(a + 0x10f + i * 2, v.values[i]);
    }
    auto const event{in.read<uint8_t>()};
    e.put<uint8_t>(a + 0x181, event);
    if(event & 128) {
      e.put<uint16_t>(a + 0x17b, e.get<uint16_t>(a + 0x17b) | 0x8000);
    }
  }
  if(flags & 32) {
    auto const mask{in.read<uint16_t>() & 0xfffU};
    if(mask & 1) {
      e.put<uint8_t>(a + 0xf9, e.get<uint8_t>(a + 0xf9) | 32);
    }
    for(uint32_t i{0}; i < 12; ++i) {
      if(mask & (1U << i)) {
        auto const weapon{in.read<uint8_t>()};
        e.put<uint16_t>(a + 0x129 + i * 6, in.read<uint16_t>());
        e.put<uint32_t>(a + 0x12b + i * 6, e.get<uint32_t>(0x467d30 + weapon * 4U));
      }
    }
  }
  return flags;
}
uint32_t actor_codec::read_remote_aircraft(uint32_t const a, binary_reader &in) {
  e.put(a + 0x1c0, 0);
  auto flags{read_aircraft(a, in)};
  if(flags & 1) {
    e.set_vector(a + 0x186, e.vector<int32_t>(a + 0x25));
    e.set_vector(a + 0x192, e.vector(a + 0x95));
    e.set_vector(a + 0x198, e.vector(a + 0x13));
    e.set_vector(a + 0x19e, e.vector(a + 0x19));
    flags &= ~0xc0U;
  }
  if(flags & 0xc0) {
    vector3s const attitude{in.read<int16_t>(), in.read<int16_t>(), in.read<int16_t>()};
    auto const b{basis(attitude)};
    e.set_vector(a + 0x198, b[0]);
    e.set_vector(a + 0x19e, b[1]);
    if(flags & 64) {
      for(uint32_t i{0}; i < 3; ++i) {
        auto const p{a + 0x186 + i * 4};
        auto const old{e.get(p)};
        auto const low{in.read<int16_t>()};
        e.put(p, narrow32(int64_t{old} - narrow16(old) + low));
      }
      for(uint32_t i{0}; i < 3; ++i) {
        e.put<int16_t>(a + 0x192 + i * 2, in.read<int16_t>());
      }
      e.put(a + 0x91, narrow16(length(e.vector(a + 0x192))));
      if(!(e.get<uint32_t>(a + 0x87) & 0x20000)) {
        e.put<int16_t>(a + 0xeb, in.read<int16_t>());
      }
    } else {
      for(uint32_t i{0}; i < 3; ++i) {
        e.put(a + 0x186 + i * 4, in.read<int32_t>());
      }
    }
  }
  e.put<int16_t>(a + 0xef, e.get(a + 0x91));
  e.put(a + 0x182, e.get(0x482885));
  for(uint32_t i{0}; i < 6; ++i) {
    e.put(a + 0x1a4 + i * 4, e.get<int16_t>(a + 0x198 + i * 2) * 8);
  }
  return flags;
}
void actor_codec::write_special(uint32_t const a, actor_layout const layout, bytes &out) {
  write_base(a, out, layout != actor_layout::surface);
  if(e.get<uint8_t>(a + 0xa1) & 1) {
    auto const word{[&](uint32_t p){append(out, e.get<uint16_t>(a + p));}};
    auto const dword{[&](uint32_t p){append(out, e.get<uint32_t>(a + p));}};
    auto const byte{[&](uint32_t p){append(out, e.get<uint8_t>(a + p));}};
    auto const timer{[&](uint32_t p){
      byte(p + 2);
      word(p);
    }};
    switch(layout) {
    case actor_layout::surface:
      {
      e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x100000U);
      auto const p{e.get<uint32_t>(a + 0xbf)};
      if(p && (p < 0x468b90 || (p - 0x468b90) % 36 || (p - 0x468b90) / 36 >= 30)) {
        throw format_error{"invalid network surface definition"};
      }
      append(out, static_cast<uint8_t>(p ? (p - 0x468b90) / 36 : 0));
      break;
    }
    case actor_layout::bomb:
      for(auto p : {0xa8U, 0xacU, 0xdcU}) {
        word(p);
      }
      for(auto p : {0xaeU, 0xceU, 0xd2U}) {
        dword(p);
      }
      timer(0xd6);
      append(out, e.get<uint8_t>(e.get<uint32_t>(a + 0xb2)));
      byte(0xa6);
      for(auto p : {0xbeU, 0xcaU, 0xc6U}) {
        word(p);
      }
      break;
    case actor_layout::ballistic:
      dword(0xa2);
      dword(0xa6);
      append(out, e.get<uint8_t>(e.get<uint32_t>(a + 0xb6)));
      timer(0xba);
      word(0xc0);
      break;
    case actor_layout::effect:
      for(auto p : {0xa6U, 0xaaU, 0xaeU, 0xb2U}) {
        word(p);
      }
      for(auto p : {0xb6U, 0xbaU, 0xbeU}) {
        dword(p);
      }
      break;
    case actor_layout::missile:
      {
      auto const owner{e.get<uint32_t>(a + 0xb4)};
      auto const target{e.get<uint32_t>(a + 0xb0)};
      word(0xce);
      timer(0xc0);
      dword(0xb8);
      append(out, static_cast<uint32_t>(e.get<uint16_t>(owner + 0x10)));
      append(out, e.get<uint8_t>(e.get<uint32_t>(a + 0xc6)));
      byte(0xae);
      word(0xaa);
      word(0xa6);
      word(0xbc);
      if(e.get<uint8_t>(a + 0xae) & 16) {
        append(out, e.get<int32_t>(target + 0x25));
        append(out, e.get<int32_t>(target + 0x2d));
      } else {
        append(out, target ? static_cast<uint32_t>(e.get<uint16_t>(target + 0x10)) : 0U);
      }
      break;
    }
    case actor_layout::ejection:
      break;
    default:
      throw format_error{"unknown network actor extension"};
    }
  } else if(layout == actor_layout::missile && (e.get<uint8_t>(a + 0xa1) & 16)) {
    auto const target{e.get<uint32_t>(a + 0xb0)};
    append(out, e.get<uint8_t>(a + 0xae));
    append(out, target ? static_cast<uint32_t>(e.get<uint16_t>(target + 0x10)) : 0U);
    append(out, e.get<int16_t>(a + 0xa6));
  }
  e.put<uint8_t>(a + 0xa1, 0);
}
uint32_t actor_codec::read_special(uint32_t const a, actor_layout const layout, binary_reader &in) {
  auto const old_flags{e.get<uint32_t>(a + 0x87)};
  auto const flags{read_base(a, in, layout != actor_layout::surface)};
  auto const word{[&](uint32_t p){e.put<uint16_t>(a + p, in.read<uint16_t>());}};
  auto const dword{[&](uint32_t p){e.put<uint32_t>(a + p, in.read<uint32_t>());}};
  auto const widened{[&](uint32_t p){e.put(a + p, in.read<int16_t>());}};
  auto const timer{[&](uint32_t p){
    e.put<uint8_t>(a + p + 2, in.read<uint8_t>());
    word(p);
    for(uint32_t i{3}; i < 6; ++i) {
      e.put<uint8_t>(a + p + i, 1);
    }
  }};
  if(layout == actor_layout::effect && !(old_flags & 0x80000) && e.get<uint32_t>(a + 0x7f) == 20) {
    attach_effect_trail(a);
  }
  if(flags & 1) {
    switch(layout) {
    case actor_layout::surface:
      {
      auto const index{in.read<uint8_t>()};
      if(index >= 30) {
        return 0xffffff00;
      }
      e.put<uint32_t>(a + 0xbf, 0x468b90U + index * 36U);
      e.put(a + 0x8d, -(angle_atan2(-e.get<int16_t>(a + 0x17), e.get<int16_t>(a + 0x13), angles) & 16383));
      break;
    }
    case actor_layout::bomb:
      {
      for(auto p : {0xa8U, 0xacU, 0xdcU}) {
        word(p);
      }
      for(auto p : {0xaeU, 0xceU, 0xd2U}) {
        dword(p);
      }
      timer(0xd6);
      auto const weapon{in.read<uint8_t>()};
      auto const definition{e.get<uint32_t>(0x467d30U + weapon * 4U)};
      // Original's contradictory zero/range condition never rejects an ID here.
      e.put<uint32_t>(a + 0xb2, definition);
      e.put<uint16_t>(a + 0xa6, in.read<uint8_t>());
      for(auto p : {0xbeU, 0xcaU, 0xc6U}) {
        widened(p);
      }
      e.put<uint16_t>(a + 0xaa, 0);
      auto const kind{e.get<uint32_t>(definition + 1)};
      e.put(a + 0xb6, kind == 0x221 || kind == 0x224 ? -70 : -100);
      e.put(a + 0xba, kind == 0x221 || kind == 0x224 ? 102 : 51);
      auto const x{e.get<int16_t>(a + 0x95)};
      auto const z{e.get<int16_t>(a + 0x99)};
      e.put(a + 0xc2, integer_sqrt(static_cast<uint32_t>(x * x) + static_cast<uint32_t>(z * z)));
      break;
    }
    case actor_layout::ballistic:
      {
      dword(0xa2);
      dword(0xa6);
      auto const weapon{in.read<uint8_t>()};
      timer(0xba);
      word(0xc0);
      auto const delay{e.get(0x482885)};
      if(delay > 0) {
        e.put<uint16_t>(a + 0xba, e.get<uint16_t>(a + 0xba) + delay);
      }
      if(!weapon || weapon >= 69) {
        return 0xffffff00;
      }
      e.put<uint32_t>(a + 0xb6, e.get<uint32_t>(0x467d30U + weapon * 4U));
      break;
    }
    case actor_layout::effect:
      for(auto p : {0xa6U, 0xaaU, 0xaeU, 0xb2U}) {
        widened(p);
      }
      for(auto p : {0xb6U, 0xbaU, 0xbeU}) {
        dword(p);
      }
      e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) & ~0x200000U);
      break;
    case actor_layout::missile:
      {
      word(0xce);
      timer(0xc0);
      dword(0xb8);
      auto const owner{in.read<uint32_t>()};
      auto const weapon{in.read<uint8_t>()};
      if(!weapon || weapon >= 69) {
        return 0xffffff00;
      }
      auto const delay{e.get(0x482885)};
      if(delay > 0) {
        e.put<uint16_t>(a + 0xc0, e.get<uint16_t>(a + 0xc0) + delay);
      }
      auto const definition{e.get<uint32_t>(0x467d30U + weapon * 4U)};
      e.put<uint32_t>(a + 0xc6, definition);
      auto const mode{in.read<uint8_t>()};
      e.put<uint16_t>(a + 0xae, mode);
      widened(0xaa);
      widened(0xa6);
      widened(0xbc);
      if(mode & 16) {
        auto const x{in.read<int32_t>()};
        auto const z{in.read<int32_t>()};
        if(!select_ground_target) {
          throw format_error{"network ground-target lookup is not connected"};
        }
        select_ground_target(a + 0xb0, x, z);
      } else {
        e.reference(a + 0xb0, e.find(narrow16(in.read<uint32_t>())));
      }
      if(!e.get<uint32_t>(a + 0xb0)) {
        return 0xffffff00;
      }
      e.put<uint32_t>(a + 0xca, e.get<uint32_t>(definition + 0x40));
      e.reference(a + 0xb4, e.find(narrow16(owner)));
      if(e.get<uint32_t>(a + 0xb4) == e.get<uint32_t>(0x51afdc)) {
        e.reference(0x51afd8, a);
      }
      break;
    }
    case actor_layout::ejection:
      e.put<uint16_t>(a + 0xa6, 1);
      e.put<uint8_t>(a + 0xa8, 1);
      e.put<uint32_t>(a + 0xb9, 0x465718);
      e.put(a + 0xa9, 0);
      for(uint32_t i{0}; i < 3; ++i) {
        e.put(a + 0xad + i * 4, shift_left(e.get<int16_t>(a + 0x95 + i * 2), 14));
      }
      break;
    default:
      throw format_error{"unknown network actor extension"};
    }
  }
  if(!(flags & 1) && layout == actor_layout::missile && (flags & 16)) {
    e.put<uint16_t>(a + 0xae, in.read<uint8_t>());
    e.reference(a + 0xb0, e.find(narrow16(in.read<uint32_t>())));
    widened(0xa6);
  }
  if(layout == actor_layout::ballistic) {
    for(uint32_t i{0}; i < 3; ++i) {
      e.put(a + 0xaa + i * 4, shift_left(e.get<int16_t>(a + 0x95 + i * 2), 14));
    }
  }
  return flags;
}
bytes actor_codec::encode(uint32_t const a, actor_layout const layout) {
  bytes result;
  switch(layout) {
  case actor_layout::base:
    write_base(a, result, false);
    break;
  case actor_layout::moving:
    write_base(a, result, true);
    break;
  case actor_layout::aircraft:
  case actor_layout::remote_aircraft:
    write_aircraft(a, result);
    break;
  default:
    write_special(a, layout, result);
    break;
  }
  return result;
}
uint32_t actor_codec::decode(uint32_t const a, actor_layout const layout, binary_reader &input) {
  switch(layout) {
  case actor_layout::base:
    return read_base(a, input, false);
  case actor_layout::moving:
    return read_base(a, input, true);
  case actor_layout::aircraft:
    return read_aircraft(a, input);
  case actor_layout::remote_aircraft:
    return read_remote_aircraft(a, input);
  default:
    return read_special(a, layout, input);
  }
}

} // namespace flanker::network
