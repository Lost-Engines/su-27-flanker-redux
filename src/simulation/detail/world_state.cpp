#include "world_state.h"
#include "math/fixed.h"

namespace flanker::simulation::detail {
namespace {
void check_chain(size_t count) {
  if(count > 65536) {
    throw format_error{"cyclic or oversized actor list"};
  }
}
}

world_state::world_state(data_tables const &image) : address_space{image} {
  for(auto const &[address, size] : std::array<std::pair<uint32_t, size_t>, 10>{{
    {0x462b70, 4}, {0x4643f8, 4}, {0x46444c, 4}, {0x4645dc, 36}, {0x4647c4, 4},
    {0x4654e8, 2}, {0x47bac0, 4}, {0x481e4f, 2}, {0x482450, 0x408}, {0x482860, 4}}}) {
    blocks.emplace(address, bytes(size));
  }
  put<uint32_t>(0x4643f8, 0x35314d46);
  put(0x4645e0, 1);
  allocate = [this](size_t size){
    if(size == 0 || size > 1048576 || next_address > 0x2fe00000) {
      throw format_error{"actor-state allocation limit"};
    }
    uint32_t const result{next_address};
    next_address += (static_cast<uint32_t>(size) + 15) & ~15U;
    blocks.emplace(result, bytes(size));
    return result;
  };
  allocate_temporary = [this](size_t size){return allocate(size);};
  destroy_actor = [this](uint32_t p){blocks.erase(p);};
  release_event = [this](uint32_t p){blocks.erase(p);};
  actor_tick = [](uint32_t)->int32_t {throw format_error{"actor tick is not connected"};};
  actor_move = [](uint32_t){throw format_error{"actor movement is not connected"};};
  dispatch_event = [](uint32_t, actor_event const &){throw format_error{"actor event delivery is not connected"};};
}

uint8_t world_state::bucket(int16_t const identifier) {
  return static_cast<uint8_t>((identifier >> 8) + identifier);
}

void world_state::reference(uint32_t const address, uint32_t const value) {
  auto const old{u(address)};
  if(value) {
    put(value + 4, int64_t{get(value + 4)} + 1);
  }
  if(old) {
    put(old + 4, int64_t{get(old + 4)} - 1);
    if(!get(old + 4)) {
      destroy_actor(old);
    }
  }
  put<uint32_t>(address, value);
}

uint32_t world_state::find(int16_t const identifier) const {
  auto p{u(0x482458 + bucket(identifier) * 4U)};
  for(size_t i{0}; p; ++i) {
    check_chain(i);
    if(get<int16_t>(p + 16) == identifier) {
      return p;
    }
    p = u(p + 12);
  }
  return 0;
}

uint32_t world_state::next_actor(uint32_t &cursor, uint32_t const mask) const {
  for(size_t i{0}; cursor; ++i) {
    check_chain(i);
    auto const p{cursor};
    cursor = u(p + 8);
    if((u(p + 0x87) & mask) == mask) {
      return p;
    }
  }
  return 0;
}

void world_state::register_actor(uint32_t const p) {
  insert_actor(p, {});
}
void world_state::register_remote_actor(uint32_t const p, uint16_t const identifier) {
  insert_actor(p, identifier);
}
void world_state::insert_actor(uint32_t const p, std::optional<uint16_t> const supplied) {
  if(!p) {
    return;
  }
  auto const flags{u(p + 0x87)};
  put<uint32_t>(p + 0x87, flags | 0x8000);
  if(flags & 0x800) {
    update_placement(p);
  }
  if(!(flags & 0x86000)) {
    auto const node{allocate(8)};
    blocks.insert_or_assign(node, bytes(8));
    reference(node, p);
    put<uint32_t>(node + 4, u(0x46444c));
    put<uint32_t>(0x46444c, node);
  } else {
    put<uint32_t>(p + 8, u(0x482450));
    reference(0x482450, p);
  }
  uint16_t identifier;
  if(supplied) {
    identifier = *supplied;
  } else {
    put(0x4645dc, int64_t{get(0x4645dc)} + 1);
    identifier = static_cast<uint16_t>(((u(0x4645e4) + u(0x4645e0)) & 0xfff) | get<uint16_t>(0x4645e8));
    put(0x4645e4, identifier);
  }
  uint32_t const address{0x482458 + bucket(narrow16(identifier)) * 4U};
  reference(p + 12, u(address));
  reference(address, p);
  put<uint16_t>(p + 16, identifier);
  if(supplied) {
    put(0x4645dc, int64_t{get(0x4645dc)} + 1);
  }
  if(u(p + 0x87) & 0x108) {
    log(0x44, p, 0);
  }
  if(!supplied && (get<uint8_t>(0x482860) & 1) && get<uint8_t>(p + 0xa1)) {
    send_created_actor(p);
  }
}

void world_state::remove_actor(uint32_t const p) {
  if(!p || (u(p + 0x87) & 0x200000)) {
    return;
  }
  if((u(p + 0x87) & 8) && get(p + 0x83) > 0) {
    log(0x84, p, 0);
  }
  put(p + 0x83, 0);
  put<uint32_t>(p + 0x87, u(p + 0x87) & 0xffff7f00);
  auto const head{u(0x482450)};
  if(head == p) {
    reference(0x482450, u(p + 8));
  } else {
    auto q{head};
    size_t count{0};
    while(q && u(q + 8) != p) {
      check_chain(++count);
      q = u(q + 8);
    }
    if(q) {
      if((get<uint8_t>(0x482860) & 1) && (u(p + 0x87) & 0x100000)) {
        send_removed_actor(get<uint16_t>(p + 16));
      }
      put<uint32_t>(q + 8, u(p + 8));
    }
  }
  put<uint32_t>(p + 0x87, u(p + 0x87) & 0xffff7f00);
  if((get<uint8_t>(0x482860) & 1) && (u(p + 0x87) & 0x100000)) {
    send_removed_actor(get<uint16_t>(p + 16));
  }
  auto node{u(0x46444c)};
  if(node) {
    if(u(node) == p) {
      put<uint32_t>(0x46444c, u(node + 4));
    } else {
      size_t count{0};
      while(u(node + 4) && u(u(node + 4)) != p) {
        check_chain(++count);
        node = u(node + 4);
      }
      if(u(node + 4)) {
        put<uint32_t>(node + 4, u(u(node + 4) + 4));
      }
    }
  }
  uint32_t const address{0x482458 + bucket(get<int16_t>(p + 16)) * 4U};
  put<int16_t>(p + 16, 0);
  auto other{u(address)};
  uint32_t previous{0};
  size_t count{0};
  while(other && other != p) {
    check_chain(++count);
    previous = other;
    other = u(other + 12);
  }
  if(other) {
    reference(previous ? previous + 12 : address, u(p + 12));
  }
}

void world_state::deactivate(uint32_t const p) {
  put<uint32_t>(p + 0x87, u(p + 0x87) & ~0x200000U);
  if(!(u(p + 0x87) & 0x8000)) {
    remove_actor(p);
  }
}

uint32_t world_state::enqueue(actor_event const &event) {
  if((get<uint8_t>(0x482860) & 4) && event.recipient && (static_cast<uint16_t>(event.recipient) & 0xf000) != get<uint16_t>(0x4645e8)) {
    // Codes 1–4 and 8 go down both channels in the original, in this order.
    if((event.code >= 1 && event.code <= 4) || event.code == 8) {
      send_event(event, false);
    }
    send_event(event, true);
    return 0;
  }
  auto const p{allocate(12)};
  blocks.insert_or_assign(p, bytes(12));
  put<uint32_t>(p, u(0x4645f0));
  put<int16_t>(p + 4, event.sender);
  put<int16_t>(p + 6, event.recipient);
  put<int16_t>(p + 8, event.code);
  put<int16_t>(p + 10, event.value);
  put<uint32_t>(0x4645f0, p);
  return p;
}

void world_state::dispatch() {
  for(size_t delivered{0}; u(0x4645f0); ++delivered) {
    if(delivered > 1000000) {
      throw format_error{"recursive actor events did not settle"};
    }
    auto const p{u(0x4645f0)};
    put<uint32_t>(0x4645f0, u(p));
    actor_event const event{get<int16_t>(p + 4), get<int16_t>(p + 6), get<int16_t>(p + 8), get<int16_t>(p + 10)};
    if(event.recipient == -1) {
      auto actor{u(0x482450)};
      size_t count{0};
      while(actor) {
        check_chain(++count);
        dispatch_event(actor, event);
        actor = u(actor + 8);
      }
    } else if(auto const actor{find(event.recipient)}) {
      dispatch_event(actor, event);
    }
    release_event(p);
  }
}

void world_state::main_tick(uint32_t const guard) {
  auto const original_head{u(0x482450)};
  auto p{original_head};
  auto const retire{[&](uint32_t actor){
    put(0x4645f8, int64_t{get(0x4645f8)} + 1);
    put<uint32_t>(actor + 0x87, u(actor + 0x87) & ~0x8000U);
  }};
  size_t count{0};
  while(p) {
    check_chain(++count);
    if(u(p + 0x87) & 0x2000) {
      int32_t const result{actor_tick(p)};
      if(result == 1) {
        retire(p);
      } else if(result == 2) {
        if(get(0x47bac0) == 5) {
          put<uint16_t>(0x481e4f, 0);
          put(0x47bac0, 0);
        } else {
          if(!get(0x47bac0)) {
            put(0x47bac0, 2);
          }
          int32_t const status{get(0x47bac0)};
          if(status == 2 || status == 3 || status == 6 || status == 9) {
            retire(p);
          }
        }
      }
    }
    p = u(p + 8);
  }
  p = u(0x482450);
  count = 0;
  while(p != original_head) {
    check_chain(++count);
    if(!p) {
      throw format_error{"actor tick removed the original list head"};
    }
    if((u(p + 0x87) & 0x2000) && actor_tick(p) == 1) {
      retire(p);
    }
    p = u(p + 8);
  }
  if(get(0x4645f8)) {
    p = u(0x482450);
    count = 0;
    while(p) {
      check_chain(++count);
      if(!(u(p + 0x87) & 0x8000)) {
        reference(guard, p);
        remove_actor(p);
      }
      p = u(p + 8);
    }
    put(0x4645f8, 0);
  }
  dispatch();
  if(u(0x4643f8) < 0x35314d46) {
    p = u(0x482450);
    count = 0;
    while(p) {
      check_chain(++count);
      if(u(p + 0x87) & 0x4000) {
        actor_move(p);
      }
      p = u(p + 8);
    }
  }
  put<int16_t>(0x4654e8, get<int16_t>(0x4654e8) + 8);
  put(0x462b70, int64_t{get(0x462b70)} + 1);
}

int32_t world_state::ownership_check(uint32_t const task) {
  auto const target{u(task + 16)};
  auto const owner{u(task + 12)};
  if((u(target + 0x87) & 8) && (u(owner + 0x87) & 0x8000)) {
    uint16_t const deadline{get<uint16_t>(target + 0xa2)};
    if(deadline == 65535) {
      return 64;
    }
    auto const delay{narrow32(int64_t{deadline} - get(0x462b70))};
    if(delay > 0) {
      return delay;
    }
  }
  put<int16_t>(target + 0xa2, 0);
  reference(task + 12, 0);
  reference(task + 16, 0);
  return 0;
}

} // namespace flanker::simulation::detail
