#include "session_commands.h"
#include "render/actor_animation.h"
#include "simulation/detail/aircraft.h"

namespace flanker::network {
namespace {
void call(auto const &callback, auto const &...arguments) {
  if(!callback) {
    throw format_error{"session gameplay callback is not connected"};
  }
  callback(arguments...);
}
}
void create_session_scenery(simulation::detail::world_state &e, int16_t const model, vector3i const &position, int16_t const heading, uint8_t const side) {
  auto const a{e.allocate(191)};
  e.put(a + 4, 0x1c42);
  simulation::detail::construct_actor(e, a, static_cast<uint32_t>(model), false);
  e.put<uint32_t>(a, 0x45e068);
  e.put<uint16_t>(a + 0xa2, 0);
  e.put<int16_t>(a + 0xa8, -1);
  e.put<uint16_t>(a + 0xaa, 0);
  e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x800);
  e.set_vector(a + 0x25, position);
  e.put(a + 0x8d, heading);
  e.put<uint8_t>(a + 18, side);
  e.register_actor(a);
}
bool persistent_network_actor(uint32_t const kind) {
  return kind == 0x3005 || kind == 0x3006 || kind == 0x3009 || kind == 0x300a || (kind >= 0x3011 && kind <= 0x3015);
}
void session_commands::copy(binary_reader &input, uint32_t const destination, size_t const length) {
  auto const data{input.take(length)};
  std::ranges::copy(data, e.mutable_bytes(destination, length).begin());
}
uint32_t session_commands::read_string(binary_reader &input) {
  auto const n{input.read<uint16_t>()};
  auto const data{input.take(n)};
  auto const p{e.allocate(static_cast<size_t>(n) + 1)};
  std::ranges::copy(data, e.mutable_bytes(p, n).begin());
  e.put<uint8_t>(p + n, 0);
  return p;
}
void session_commands::mark_local_actors() {
  auto cursor{e.get<uint32_t>(0x482450)};
  size_t guard{0};
  while(cursor) {
    if(++guard > 65536) {
      throw format_error{"cyclic network actor list"};
    }
    if(!(e.get<uint32_t>(cursor + 0x87) & 0x80000) && persistent_network_actor(actor_class(e, cursor))) {
      e.put<uint8_t>(cursor + 0xa1, 255);
    }
    cursor = e.get<uint32_t>(cursor + 8);
  }
}
void session_commands::depart() {
  auto const sender{e.get<uint32_t>(0x48287d)};
  if(!sender) {
    e.put(0x47bac0, 10);
    e.put<uint16_t>(0x462ba8, 0);
    e.put(0x462b7c, 0);
    call(host_left);
    return;
  }
  auto a{e.get<uint32_t>(0x482450)};
  size_t guard{0};
  while(a) {
    if(++guard > 65536) {
      throw format_error{"cyclic network actor list"};
    }
    auto const flags{e.get<uint32_t>(a + 0x87)};
    if((flags & 0x80000) && (e.get<uint16_t>(a + 16) >> 12) == sender) {
      switch(actor_class(e, a)) {
      case 0x3002:
        e.put<uint32_t>(a + 0x87, flags & 0xffd77ff7U);
        break;
      case 0x3003:
      case 0x3007:
      case 0x3008:
      case 0x300f:
      case 0x3010:
      case 0x3016:
      case 0x3017:
        e.put<uint32_t>(a + 0x87, flags & 0xffd7ffffU);
        break;
      default:
        break;
      }
    }
    a = e.get<uint32_t>(a + 8);
  }
}
void session_commands::receive(binary_reader &input) {
  auto const command{input.read<uint8_t>()};
  auto const flags{e.get<uint8_t>(0x482860)};
  switch(command) {
  case 0:
    if(input.read<uint16_t>() == 0x413) {
      depart();
    }
    break;
  case 1:
  case 2:
    {
    e.blocks.erase(read_string(input));
    if(command == 2 && (flags & 3) == 3) {
      auto const sender{e.get<uint32_t>(0x48287d)};
      if(sender >= 16) {
        throw format_error{"invalid session peer slot"};
      }
      if(!e.get<uint8_t>(0x482861 + sender)) {
        e.put<uint8_t>(0x482861 + sender, 1);
      }
    }
    break;
  }
  case 3:
    if(!(flags & 0x12)) {
      call(reset_world);
      call(seed_random, e.get<uint32_t>(0x482366));
      e.put<uint8_t>(0x482860, e.get<uint8_t>(0x482860) | 16);
      call(load_world, e.get<uint32_t>(0x4650a0));
    }
    break;
  case 4:
    if(!(flags & 0x12)) {
      e.put<uint16_t>(0x4643fc, e.get<uint8_t>(0x48236a));
      copy(input, 0x482360, 39);
      e.put<uint32_t>(0x464420, read_string(input));
      e.put<uint8_t>(0x48236a, e.get<uint8_t>(0x4643fc));
    }
    break;
  case 5:
    if(!(flags & 0x12)) {
      copy(input, 0x465770, 52);
    }
    break;
  case 6:
    if(!(flags & 0x12)) {
      copy(input, e.get<uint32_t>(0x464418), 68);
    }
    break;
  case 7:
    if(!(flags & 0x12)) {
      auto const index{input.read<uint8_t>()};
      copy(input, e.get<uint32_t>(0x46441c) + index * 18U, 18);
    }
    break;
  case 8:
    if((flags & 3) == 3) {
      call(broadcast_clock);
    }
    break;
  case 9:
    {
    auto const time{input.read<uint32_t>()};
    if(!(flags & 6)) {
      call(set_time, time);
      e.put<uint32_t>(0x462b70, e.get<uint32_t>(0x462b90));
    }
    break;
  }
  case 10:
    input.take(2);
    break;
  case 13:
    e.put<uint8_t>(0x482860, flags | 4);
    if(flags & 1) {
      mark_local_actors();
    }
    break;
  case 15:
    {
    auto const id{input.read<uint16_t>()};
    if((flags & 1) && (id & 0xf000) == e.get<uint16_t>(0x4645e8)) {
      if(auto const a{e.find(narrow16(id))}) {
        e.put<uint8_t>(a + 0xa1, 255);
        actors.send_update(a, true);
      }
    }
    break;
  }
  case 16:
    {
    auto const id{input.read<int16_t>()};
    auto const power{input.read<int16_t>()};
    auto const source{input.read<uint16_t>()};
    if(auto const a{e.find(id)}) {
      call(direct_damage, a, power, source);
    }
    break;
  }
  case 17:
    {
    vector3i const p{input.read<int32_t>(), input.read<int32_t>(), input.read<int32_t>()};
    auto const power{input.read<int16_t>()};
    auto const radius{input.read<int16_t>()};
    auto const kind{input.read<int16_t>()};
    auto const source{input.read<uint16_t>()};
    call(area_damage, p, power, radius, kind, source);
    break;
  }
  case 18:
    if(auto const a{e.find(input.read<int16_t>())}) {
      e.log(0x104, a, 0);
      e.deactivate(a);
    }
    break;
  case 19:
    {
    auto const index{input.read<uint8_t>()};
    auto const value{input.read<uint32_t>()};
    if(index < 6) {
      e.put<uint32_t>(e.get<uint32_t>(0x463708 + index * 4U) + 6, value);
    }
    break;
  }
  case 21:
    {
    auto const model{input.read<int16_t>()};
    vector3i const p{input.read<int32_t>(), input.read<int32_t>(), input.read<int32_t>()};
    auto const heading{input.read<int16_t>()};
    auto const side{input.read<uint8_t>()};
    call(create_scenery, model, p, heading, side);
    break;
  }
  case 22:
    {
    // 0x427f4e omits these reads and uses uninitialised stack fields. Consume
    // the fields actually emitted by 0x42a5ee instead of using arbitrary memory.
    vector3i const p{input.read<int32_t>(), input.read<int32_t>(), input.read<int32_t>()};
    auto const side{input.read<uint8_t>()};
    call(mark_scenery, p, side);
    break;
  }
  case 23:
    {
    auto const id{input.read<int16_t>()};
    auto const mask{input.read<uint8_t>()};
    auto const a{e.find(id)};
    if(!a) {
      break;
    }
    for(uint8_t i{0}; i < 7; ++i) {
      if(mask & (1U << i)) {
        uint16_t category{0};
        if(e.get<uint32_t>(a + 0x87) & 0x10000) {
          category = e.get<uint8_t>(a + 18) == i ? 2 : 1;
        }
        call(contact_log, static_cast<uint8_t>(0x80 | i), a, static_cast<uint16_t>(category | 8));
      }
    }
    break;
  }
  case 24:
    if(flags & 2) {
      call(reply_clock, static_cast<uint8_t>(e.get<uint32_t>(0x48287d)));
    }
    break;
  case 25:
    {
    auto const time{input.read<uint32_t>()};
    if(!(flags & 2)) {
      call(accept_clock, time);
    }
    break;
  }
  default:
    break;
  }
}
} // namespace flanker::network
