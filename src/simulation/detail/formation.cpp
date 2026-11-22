#include "formation.h"

namespace flanker::simulation::detail {
namespace {
void check_chain(size_t count) {
  if(count > 65536) {
    throw format_error{"cyclic aircraft formation"};
  }
}
}

uint32_t formation_root(world_state const &e, uint32_t p) {
  for(size_t n{0}; e.get<uint32_t>(p + 0x171); ++n) {
    check_chain(n);
    p = e.get<uint32_t>(p + 0x171);
  }
  return p;
}

uint32_t formation_tail(world_state const &e, uint32_t const p) {
  return e.find(e.get<int16_t>(formation_root(e, p) + 0x177));
}

uint32_t formation_follower(world_state const &e, uint32_t const p) {
  auto b{formation_tail(e, p)};
  for(size_t n{0}; b; ++n) {
    check_chain(n);
    auto const leader{e.get<uint32_t>(b + 0x171)};
    if(leader == p) {
      return b;
    }
    b = leader;
  }
  return 0;
}

int32_t formation_depth(world_state const &e, uint32_t p) {
  int32_t depth{0};
  while(p) {
    check_chain(static_cast<size_t>(depth));
    ++depth;
    p = e.get<uint32_t>(p + 0x171);
  }
  return depth;
}

void leave_formation(world_state &e, uint32_t const a, int16_t const target) {
  if(!(e.get<uint16_t>(a + 0x17b) & 1)) {
    return;
  }
  e.put<int16_t>(a + 0x179, target);
  e.put<uint16_t>(a + 0x17b, e.get<uint16_t>(a + 0x17b) & ~2);
  auto const head{formation_root(e, a)};
  auto const next{formation_follower(e, a)};
  auto const last{formation_tail(e, a)};
  if(!target) {
    e.put<uint8_t>(a + 0x17b, e.get<uint8_t>(a + 0x17b) & ~1);
    if(head == a) {
      if(next) {
        e.reference(next + 0x171, 0);
        if(e.get<int16_t>(next + 0x10) == e.get<int16_t>(a + 0x177)) {
          e.put<int16_t>(next + 0x177, 0);
          e.put<uint8_t>(next + 0x17b, e.get<uint8_t>(next + 0x17b) & ~3);
        } else {
          e.put<int16_t>(next + 0x177, e.get<int16_t>(a + 0x177));
          e.put<uint8_t>(next + 0x17b, e.get<uint8_t>(next + 0x17b) & ~2);
        }
      }
    } else {
      auto const leader{e.get<uint32_t>(a + 0x171)};
      if(last == a) {
        if(head == leader) {
          e.put<int16_t>(head + 0x177, 0);
          e.put<uint8_t>(head + 0x17b, e.get<uint8_t>(head + 0x17b) & ~3);
        } else {
          e.put<int16_t>(head + 0x177, e.get<int16_t>(leader + 0x10));
        }
      } else {
        e.reference(next + 0x171, leader);
      }
    }
    e.reference(a + 0x171, 0);
  } else if(next) {
    e.put<int16_t>(head + 0x177, e.get<int16_t>(a + 0x10));
    e.reference(next + 0x171, e.get<uint32_t>(a + 0x171));
    e.reference(a + 0x171, last);
  }
}

void detach_formation(world_state &e, uint32_t const a, int16_t const target) {
  if(!(e.get<uint8_t>(a + 0x17b) & 1)) {
    return;
  }
  auto const head{formation_root(e, a)};
  auto const last{formation_tail(e, a)};
  auto const next{formation_follower(e, a)};
  e.put<uint8_t>(a + 0x17b, e.get<uint8_t>(a + 0x17b) & ~2);
  e.put<int16_t>(a + 0x179, target);
  if(!target) {
    auto const leader{e.get<uint32_t>(a + 0x171)};
    if(!leader) {
      throw format_error{"cannot split formation before its leader"};
    }
    e.put<int16_t>(head + 0x177, e.get<int16_t>(leader + 0x10));
    if(e.get<int16_t>(head + 0x10) == e.get<int16_t>(head + 0x177)) {
      e.put<uint8_t>(head + 0x17b, e.get<uint8_t>(head + 0x17b) & ~1);
      e.put<int16_t>(head + 0x177, 0);
    }
    e.reference(a + 0x171, 0);
    if(!next) {
      e.put<uint8_t>(a + 0x17b, e.get<uint8_t>(a + 0x17b) & ~1);
      e.put<int16_t>(a + 0x177, 0);
    } else {
      e.put<int16_t>(a + 0x177, e.get<int16_t>(last + 0x10));
    }
  } else if(next && next != last) {
    e.reference(a + 0x171, last);
    e.put<int16_t>(head + 0x177, e.get<int16_t>(next + 0x10));
    e.reference(last + 0x171, head);
  }
}

bool request_follower(world_state &e, uint32_t const a, int16_t const event, int16_t const value, std::function<void(actor_event const &)> const &deliver) {
  auto b{formation_tail(e, a)};
  for(size_t count{0}; b && b != a; ++count) {
    check_chain(count);
    if(e.get<uint16_t>(b + 0x17b) & 2) {
      actor_event const order{e.get<int16_t>(a + 0x10), e.get<int16_t>(b + 0x10), event, value};
      if(deliver) {
        deliver(order);
      } else {
        e.enqueue(order);
      }
      return true;
    }
    b = e.get<uint32_t>(b + 0x171);
  }
  return false;
}

} // namespace flanker::simulation::detail
