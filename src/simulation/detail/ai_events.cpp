#include <algorithm>
#include "ai_aircraft.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/formation.h"

namespace flanker::simulation::detail {
namespace {
uint16_t actor_type(world_state const &e, uint32_t const p) {
  if(!p) {
    return 0;
  }
  auto const v{e.get<uint32_t>(p)};
  return v == 0x45e710 ? 0x3006 : v == 0x45e0e8 ? 0x3005 : 0;
}
constexpr uint32_t demo_ground_order_store{0x467d30 + 11 * 4};
void check_chain(size_t const count) {
  if(count > 65536) {
    throw format_error{"cyclic aircraft order chain"};
  }
}
}

void ai_aircraft::save_attack_count() {
  e.put<int16_t>(get<uint32_t>(0x103) + static_cast<uint32_t>(get<int16_t>(0xff)) * 18 + 16, get(0x236));
}

void ai_aircraft::assign_ground_target(uint32_t const target) {
  if(!get(0x19c)) {
    return;
  }
  auto const previous{get<uint32_t>(0x11f)};
  if(!(e.showcase != demo_edition::none ? select_definition(e.get<uint32_t>(demo_ground_order_store)) : select_payload(0x480))) {
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~1U);
    if(e.showcase != demo_edition::none && previous) {
      select_definition(previous);
    }
    return;
  }
  if(!(get(0x216) & 2)) {
    save_attack_count();
  }
  release_attack_target(0);
  reset_task();
  e.reference(a + 0x24a, target);
  put<int16_t>(0x179, e.get<int16_t>(target + 0x10));
  // The original passes the target as both owner and subject of this claim.
  claim_target(target, target);
  put(0x1e4, 3);
  put(0x236, 1);
  put(0x242, 7);
  put(0x216, get(0x216) | (e.get<uint32_t>(0x4643f8) <= 0x32314d46 ? 6 : 2));
}

void ai_aircraft::direct_threat(actor_event const &event, uint32_t const target) {
  auto const old{get<uint32_t>(0x11f)};
  if(!get(0x19c) || (e.get(get<uint32_t>(0xfb) + 4) & 15) < 4 || !target || e.get<uint8_t>(target + 0x12) == get<uint8_t>(0x12)) {
    return;
  }
  auto const relay{[&](uint32_t b){
    if(!e.dos_demo() && (get<uint8_t>(0x17b) & 1) && !get<uint32_t>(0x171)) {
      auto const next{formation_follower(e, a)};
      if(next) {
        send_from(b, next, 17, 0);
      }
    }
  }};
  if(!(e.get<uint32_t>(target + 0x87) & 0x1000)) {
    if((get(0x216) & 1) && (e.showcase == demo_edition::none || !e.get<int16_t>(target + 0xa2) || (get(0x23e) & 1))) {
      assign_ground_target(target);
    } else if(!e.dos_demo() && !assigned_member(e.get<int16_t>(target + 0x10))) {
      relay(target);
    }
    return;
  }
  auto const current{get<uint32_t>(0x24a)};
  if(!current || (actor_type(e, current) == 0x3006 && actor_type(e, target) == 0x3006 && (e.get(e.get<uint32_t>(current + 0xfb) + 4) & 15) < (e.get(e.get<uint32_t>(target + 0xfb) + 4) & 15) && get(0x22e) <= get(0x18c))) {
    auto const chosen{acquire_air_target(target, event.code)};
    if(!chosen) {
      if(old) {
        select_definition(old);
      }
      return;
    }
    if(!select_payload(0x410) && approximate_distance(ai_difference(e.vector<int32_t>(chosen + 0x25), e.vector<int32_t>(a + 0x25))) > 127999) {
      relay(chosen);
      return;
    }
    e.reference(a + 0x24a, chosen);
    if(!(get(0x216) & 2)) {
      save_attack_count();
    }
    reset_task();
    put(0x1e4, 2);
    put(0x242, 3);
    put<uint8_t>(0x17b, get<uint8_t>(0x17b) & ~2U);
    put(0x216, get(0x216) | 2);
  } else if(!e.dos_demo() && (get<uint8_t>(0x17b) & 1) && !get<uint32_t>(0x171) && !assigned_member(e.get<int16_t>(target + 0x10))) {
    auto const chosen{acquire_air_target(target, event.code)};
    if(chosen) {
      relay(chosen);
    }
  }
}

void ai_aircraft::group_departure() {
  auto const last{formation_tail(e, a)};
  if(!last) {
    return;
  }
  if(e.get<int16_t>(last + 0x10) == get<int16_t>(0x10)) {
    leave_formation(e, a, 0);
  } else {
    auto const next{formation_follower(e, a)};
    if(next) {
      send(next, 12, 0);
    }
  }
}

void ai_aircraft::reassign_wingman(int16_t const identifier) {
  auto const b{e.find(identifier)};
  if(!b || (e.get<uint8_t>(b + 0x17b) & 32)) {
    return;
  }
  auto previous{e.get<uint32_t>(b + 0x171)};
  auto const head{formation_root(e, a)};
  auto const last{formation_tail(e, a)};
  if(!head || head == b) {
    return;
  }
  bool const old{e.get<uint32_t>(0x4643f8) == 0x30314d46};
  auto const reorder{[&]{
    for(size_t n{0}; previous && previous != head && (e.get<uint16_t>(previous + 0x17b) & 32); ++n) {
      check_chain(n);
      e.reference(b + 0x171, e.get<uint32_t>(previous + 0x171));
      e.reference(previous + 0x171, b);
      if(last == b) {
        e.put<int16_t>(head + 0x177, e.get<int16_t>(previous + 0x10));
      }
      previous = e.get<uint32_t>(b + 0x171);
    }
  }};
  if(old && actor_type(e, head) != 0x3005 && e.get<int16_t>(head + 0x179)) {
    if(approximate_distance(ai_difference(e.vector<int32_t>(b + 0x25), e.vector<int32_t>(head + 0x25))) < 320000) {
      auto const target{e.find(e.get<int16_t>(head + 0x179))};
      if(target && (e.get<uint32_t>(target + 0x87) & 0x1000)) {
        int32_t const length{approximate_distance(ai_difference(e.vector<int32_t>(target + 0x25), e.vector<int32_t>(b + 0x25)))};
        if(select_payload(0x410, b) || length < 112001) {
          send(b, 14, e.get<int16_t>(head + 0x179));
          return;
        }
      }
    }
    send(b, 9, 0);
    return;
  }
  auto const weapon{e.get<uint32_t>(b + 0x11f)};
  if(old || (weapon && (e.get<uint32_t>(weapon + 1) & 0x410))) {
    int32_t nearest{320000};
    uint32_t target{0};
    bool unassigned{false};
    auto const origin{old ? a : b};
    auto cursor{e.get<uint32_t>(0x482450)};
    for(size_t n{0}; cursor; ++n) {
      check_chain(n);
      auto const candidate{e.next_actor(cursor, 0x1100a)};
      if(!candidate) {
        break;
      }
      if(e.get<uint8_t>(candidate + 0x12) == get<uint8_t>(0x12) || e.get(candidate + 0x29) <= 479) {
        continue;
      }
      int32_t const length{ai_unit(ai_difference(e.vector<int32_t>(candidate + 0x25), e.vector<int32_t>(origin + 0x25))).second};
      if(!old) {
        bool const assigned{assigned_member(e.get<int16_t>(candidate + 0x10)) != 0};
        if(!unassigned) {
          if(length < 320000 && !assigned) {
            unassigned = true;
            nearest = length;
            target = candidate;
          }
        } else if(assigned) {
          continue;
        }
      }
      if(length < nearest) {
        nearest = length;
        target = candidate;
      }
    }
    if(target) {
      auto const old_b{e.get<uint32_t>(b + 0x11f)};
      auto const old_a{get<uint32_t>(0x11f)};
      auto const selected{old ? a : b};
      if(select_payload(0x410, selected) || nearest < 128000) {
        // October 0x4239ba keeps the selected store when the wingman accepts the order.
        if(old && e.showcase != demo_edition::windows && old_a) {
          select_definition(old_a);
        }
        send(b, 14, e.get<int16_t>(target + 0x10));
        return;
      }
      if(old_b) {
        select_definition(old_b);
      }
    }
  }
  if(old || (e.get<uint32_t>(head + 0x87) & 0x20000) || !e.get<int16_t>(head + 0x179)) {
    reorder();
  }
  send(b, 9, 0);
}

void ai_aircraft::delegated_threat(actor_event const &event, uint32_t const target) {
  auto const start{e.dos_demo() || formation_root(e, a) == a ? e.find(event.recipient) : a};
  if(!start || e.get<uint8_t>(target + 0x12) == get<uint8_t>(0x12) || e.get(target + 0x83) < 1) {
    return;
  }
  bool const air{(e.get<uint32_t>(target + 0x87) & 0x1000) != 0};
  if(e.dos_demo() || (e.showcase == demo_edition::windows && !air)) {
    // The demo forwards the order from the addressed member along the formation.
    auto member{start};
    auto chosen{target};
    if(air) {
      ai_aircraft recipient{e, member, angles};
      chosen = recipient.acquire_air_target(target, event.code);
      if(!chosen || e.get(chosen + 0x83) <= 0) {
        return;
      }
      auto const separation{ai_difference(e.vector<int32_t>(chosen + 0x25), e.vector<int32_t>(member + 0x25))};
      if(!select_payload(0x410, member) && approximate_distance(separation) >= 128000) {
        member = formation_follower(e, member);
      }
    } else {
      for(size_t n{0}; member; ++n) {
        check_chain(n);
        ai_aircraft candidate{e, member, angles};
        if(e.dos_demo() || (e.get(member + 0x216) & 1)) {
          if(candidate.select_definition(e.get<uint32_t>(demo_ground_order_store))) break;
          if(e.showcase == demo_edition::windows) e.put<uint32_t>(member + 0x216, e.get<uint32_t>(member + 0x216) & ~1U);
        }
        member = formation_follower(e, member);
      }
    }
    if(member) {
      send(member, 14, e.get<int16_t>(chosen + 0x10));
    }
    return;
  }
  bool const assigned{assigned_member(e.get<int16_t>(target + 0x10)) != 0};
  if(!air && assigned) {
    return;
  }
  ai_aircraft start_ai{e, start, angles};
  auto const chosen{air ? start_ai.acquire_air_target(target, event.code) : target};
  if(!chosen) {
    return;
  }
  auto b{start};
  for(bool const backwards : {false, true}) {
    for(size_t n{0}; b; ++n) {
      check_chain(n);
      if(air) {
        if(assigned && b != start) {
          return;
        }
        if(e.get<uint8_t>(b + 0x17b) & 2) {
          int32_t const length{approximate_distance(ai_difference(e.vector<int32_t>(chosen + 0x25), e.vector<int32_t>(b + 0x25)))};
          if(select_payload(0x410, b)) {
            send(b, 14, e.get<int16_t>(chosen + 0x10));
            break;
          }
          if(length < 128000) {
            send(b, 14, e.get<int16_t>(chosen + 0x10));
          }
        }
      } else if((e.get(b + 0x216) & 3) == 1) {
        if(select_payload(0x480, b)) {
          if(e.get<int16_t>(b + 0x177)) {
            ai_aircraft member{e, b, angles};
            member.find_ground_target = find_ground_target;
            member.schedule_claim = schedule_claim;
            member.assign_ground_target(target);
          } else {
            send(b, 14, e.get<int16_t>(target + 0x10));
          }
          return;
        }
        e.put<uint32_t>(b + 0x216, e.get<uint32_t>(b + 0x216) & ~1U);
      }
      if(backwards) {
        b = e.get<uint32_t>(b + 0x171);
        if(b && actor_type(e, b) != 0x3006) {
          b = 0;
        }
      } else {
        b = formation_follower(e, b);
      }
    }
    if(event.code != 17) {
      b = start;
    }
  }
}

void ai_aircraft::handle_event(actor_event const &event) {
  auto source{e.find(event.sender)};
  auto const head{formation_root(e, a)};
  auto const definition{get<uint32_t>(0xfb)};
  int32_t const gear_height{e.get(definition + 0x3b)};
  int32_t const code{event.code};
  if(get<uint8_t>(0x17b) & 2) {
    // DOS 0x38571 forwards the warning to the formation leader and returns.
    // The later handler also lets a wingman respond to a missile warning.
    if(e.dos_demo() && (code == 1 || code == 6 || code == 7 || code == 8)) {
      e.dispatch_event(head, event);
      return;
    }
    if(code == 1 || code == 6 || code == 8 || code == 18) {
      if(get(0x29) > gear_height) {
        e.dispatch_event(head, event);
      }
      return;
    }
    if(code == 7 && e.showcase == demo_edition::none && head && actor_type(e, head) == 0x3005) {
      e.dispatch_event(head, event);
    }
  }
  switch(code) {
  case 4:
    if(get(0x242) == 8 && source && (get(0x216) & 1) && (e.get<uint32_t>(source + 0x87) & 0x800) && e.get<uint8_t>(source + 0x12) != get<uint8_t>(0x12)) {
      assign_ground_target(source);
    }
    break;
  case 5:
    put<uint32_t>(0x87, get<uint32_t>(0x87) & ~15U);
    message(2);
    if(e.get(definition + 4) & 16) {
      put<uint16_t>(0x17b, get<uint16_t>(0x17b) | 0x8000);
      put<uint8_t>(0x181, get<uint8_t>(0x181) | 128);
      eject(0);
    }
    put(0x21a, 0);
    release_attack_target(0);
    enter_waypoint(15);
    group_departure();
    break;
  case 1:
  case 6:
  case 8:
  case 17:
  case 18:
    if(code == 6) {
      source = acquire_air_target(0, code);
    }
    if(!e.dos_demo() && code != 17 && e.get<uint32_t>(0x4643f8) == 0x30314d46 && narrow16(random(narrow16(int64_t{get(0x188)} + 1)))) {
      return;
    }
    if((code == 18 && (get(0x23e) & 0x2000)) || !source) {
      return;
    }
    if(event.recipient != get<int16_t>(0x10) || (e.showcase == demo_edition::windows ? event.value : code) == 17) {
      delegated_threat(event, source);
    } else if(!(get(0x216) & 4)) {
      direct_threat(event, source);
    }
    break;
  case 7:
    if(get(0x87) & 8) {
      if(e.get<uint32_t>(0x4643f8) <= 0x31314d46) {
        bool const early{e.showcase != demo_edition::none};
        put(0x21a, (random(narrow16(int64_t{get(0x18c)} + (early ? 64 : 48))) & 65535) + (early ? 64 : 32));
      } else {
        incoming_missile(e.find(event.value));
      }
    }
    break;
  case 9:
    {
    auto const flags{get<uint16_t>(0x17b)};
    if(e.dos_demo()) {
      // DOS 0x38988 accepts a rejoin as soon as the wingman is detached.
      if(!(flags & 2)) {
        reset_task();
        put(0x242, 4);
        put<uint16_t>(0x17b, flags | 2U);
      }
      return;
    }
    if(flags & 2) {
      message((flags & 24) ? 8 : 7);
      return;
    }
    if((flags & 4) || (!(flags & 32) && get<uint32_t>(0x24a))) {
      message(8);
      return;
    }
    if(get(0x29) > gear_height) {
      message(4);
      reset_task();
      put<uint16_t>(0x17b, (get<uint16_t>(0x17b) | 2U) & ~32U);
      put(0x216, get(0x216) | 20);
      put(0x242, 4);
    }
    put<uint32_t>(0x216, get<uint32_t>(0x216) & ~2U);
    break;
  }
  case 10:
  case 16:
    if(code == 16) {
      put<uint8_t>(0x17b, get<uint8_t>(0x17b) | 32);
    }
    if(!(get<uint16_t>(0x17b) & 2) || (get<uint16_t>(0x17b) & 24)) {
      message(8);
      return;
    }
    message(code == 16 ? 5 : 7);
    reset_task();
    put<uint8_t>(0x17b, get<uint8_t>(0x17b) | 8);
    put(0x1e4, 4);
    put(0x1ec, 0);
    break;
  case 11:
    message(7);
    put<uint8_t>(0x17b, get<uint8_t>(0x17b) ^ 4);
    break;
  case 12:
    {
    auto const previous{get<uint32_t>(0x171)};
    if(!previous) {
      return;
    }
    leave_formation(e, previous, 0);
    if(!get<uint32_t>(0x171) && get(0x242) == 4) {
      int32_t first{1};
      if(get(0x29) <= gear_height) {
        if(get<int16_t>(0xef) < e.get(definition + 0x43)) {
          first = 0;
        } else {
          send(a, 5, 0);
        }
      }
      put<int16_t>(0xff, e.get<int16_t>(previous + 0xff) < first ? first : std::min(int{e.get<int16_t>(previous + 0xff)}, get<int16_t>(0x101) - 1));
      enter_waypoint(e.get<int16_t>(get<uint32_t>(0x103) + static_cast<uint32_t>(get<int16_t>(0xff)) * 18 + 14));
    }
    break;
  }
  case 13:
    leave_formation(e, get<uint32_t>(0x171), 0);
    if(get(0x242) == 4 && get(0x29) > gear_height) {
      put<int16_t>(0xff, get<int16_t>(0x101) - 1);
      leave_formation(e, a, 0);
      enter_waypoint(e.get<int16_t>(get<uint32_t>(0x103) + static_cast<uint32_t>(get<int16_t>(0xff)) * 18 + 14));
    }
    break;
  case 14:
    {
    auto const target{e.find(event.value)};
    if(!target || (get<uint8_t>(0x17b) & 16)) {
      message(8);
      return;
    }
    message(get(0x242) == 4 ? 7 : 16);
    put<uint8_t>(0x17b, get<uint8_t>(0x17b) | 16);
    reset_task();
    put(0x242, 4);
    put(0x1ec, 0);
    put(0x1e4, 4);
    if(!(e.get<uint32_t>(target + 0x87) & 0x1000)) {
      e.reference(a + 0x24a, target);
      put(0x216, get(0x216) | (e.showcase != demo_edition::none ? 2 : 6));
      if(e.showcase == demo_edition::none) {
        put<int16_t>(0x179, e.get<int16_t>(target + 0x10));
      }
    } else {
      e.reference(a + 0x24a, acquire_air_target(target, code));
    }
    break;
  }
  case 15:
    reassign_wingman(event.value);
    break;
  case 19:
    {
    auto const target{e.find(event.value)};
    if(!(get(0x216) & 2) && get<int16_t>(0xff)) {
      save_attack_count();
    }
    reset_task();
    put(0x242, 12);
    put(0x216, get(0x216) | 6);
    e.reference(a + 0x24e, target);
    e.reference(a + 0x24a, 0);
    put<int16_t>(0x179, 0);
    break;
  }
  default:
    break;
  }
}

} // namespace flanker::simulation::detail
