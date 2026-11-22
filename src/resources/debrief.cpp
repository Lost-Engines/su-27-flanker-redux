#include "debrief.h"
#include <algorithm>
#include <limits>
#include "math/fixed.h"

namespace flanker {
namespace {
template<typename T> void append(bytes &out, T value) {
  auto const bits{static_cast<std::make_unsigned_t<T>>(value)};
  for(size_t j{0}; j < sizeof(T); ++j) {
    out.push_back(static_cast<uint8_t>(bits >> (j * 8)));
  }
}
}

debrief_event make_debrief_event(address_space const &e, uint16_t const flags, uint32_t const actor, int16_t const type, int16_t related) {
  debrief_event result;
  result.tick = e.get<uint32_t>(0x462b70);
  result.flags = flags;
  if(!actor) {
    return result;
  }
  result.side = e.get<uint8_t>(actor + 0x12);
  result.actor_class = type;
  result.model = narrow16(e.get(actor + 0x7f));
  if(flags & 4) {
    result.identifier = e.get<int16_t>(actor + 0x10);
  }
  if(flags & 64) {
    auto const properties{e.get<uint32_t>(actor + 0x87)};
    if(properties & 0x10000) {
      auto root{actor};
      for(size_t n{0}; e.get<uint32_t>(root + 0x171); ++n) {
        if(n > 65536) {
          throw format_error{"cyclic formation in debrief event"};
        }
        root = e.get<uint32_t>(root + 0x171);
      }
      related = e.get<int16_t>(root + 0x10);
    } else if(type == 0x3007 || type == 0x3008 || type == 0x300f) {
      related = e.get<int16_t>(actor + (type == 0x3007 ? 0xceU : type == 0x3008 ? 0xdcU : 0xc0U));
    } else {
      related = 0;
    }
    if(properties & 0x1000) {
      result.tick = e.get<uint32_t>(actor + 0xa2);
    }
  } else if(!(flags & 0x128)) {
    related = 0;
  }
  result.related = related;
  return result;
}

bytes encode_debrief(debrief_log const &log) {
  if(log.title.size() > 65535 || log.events.size() > (std::numeric_limits<uint32_t>::max() - 4U) / 16U) {
    throw format_error{"debrief exceeds format limits"};
  }
  bytes out{'F', 'M', '1', '0'};
  append<uint16_t>(out, 39);
  out.insert(out.end(), log.header.begin(), log.header.end());
  append<uint16_t>(out, static_cast<uint16_t>(log.title.size()));
  out.insert(out.end(), log.title.begin(), log.title.end());
  append<uint16_t>(out, 14);
  append<uint32_t>(out, 4U + 16U * static_cast<uint32_t>(log.events.size()));
  for(auto const &event : log.events) {
    append(out, event.tick);
    append(out, event.flags);
    append(out, event.side);
    append(out, event.actor_class);
    append(out, event.model);
    append(out, event.identifier);
    append(out, event.related);
  }
  return out;
}

debrief_log decode_debrief(std::span<uint8_t const> const data) {
  binary_view const file{data, "debrief"};
  binary_reader input{file};
  debrief_log log;
  auto const magic{input.take(4)};
  file.require(std::string{magic.begin(), magic.end()} == "FM10" && input.read<uint16_t>() == 39, "invalid header");
  std::ranges::copy(input.take(39), log.header.begin());
  log.title = input.counted_string();
  file.require(input.read<uint16_t>() == 14, "missing event section");
  auto const length{input.read<uint32_t>()};
  file.require(length >= 4 && length % 16 == 4 && length - 4 == input.remaining(), "invalid event section length");
  while(input.remaining()) {
    log.events.push_back({input.read<uint32_t>(), input.read<uint16_t>(), input.read<uint16_t>(), input.read<int16_t>(), input.read<int16_t>(), input.read<int16_t>(), input.read<int16_t>()});
  }
  return log;
}

debrief_results associate_debrief(std::span<debrief_event const> const events, std::span<uint8_t const> const categories, uint8_t const side, debrief_filter const filter) {
  debrief_results result;
  auto const row{[&](size_t owner,size_t weapon,std::optional<size_t> target){
    auto const &p{events[owner]}; auto const *t{target ? &events[*target] : nullptr};
    if(t && (t->flags & 32)) {
      auto const category{t->model >= 0 && static_cast<size_t>(t->model) < categories.size() ? categories[static_cast<size_t>(t->model)] : 0};
      int const slot{category & 1 ? 4 : category & 2 ? 6 : category & 4 ? 2 : category & 8 ? 0 : -1};
      if(slot >= 0) {
        // The original counts friendly fire in Destroyed when the owner is friendly.
        if(p.side == side && t->model > 0 && t->model < 363) { result.totals[static_cast<size_t>(slot)] = narrow32(int64_t{result.totals[static_cast<size_t>(slot)]} + 1); } else if(t->side == side && p.model > 0 && p.model < 363) { result.totals[static_cast<size_t>(slot + 1)] = narrow32(int64_t{result.totals[static_cast<size_t>(slot + 1)]} + 1); }
      }
    }
    if(filter.side != 5 && p.side != filter.side) { return; }
    if(filter.initiator != 2) {
      auto const count{filter.initiator == 0 ? std::min<size_t>(1,result.team.size()) : result.team.size()};
      if(std::find(result.team.begin(),result.team.begin() + static_cast<ptrdiff_t>(count),p.identifier) == result.team.begin() + static_cast<ptrdiff_t>(count)) { return; }
    }
    if(filter.status == 1 && (!t || !(t->flags & 8))) { return; }
    if(filter.status == 2 && (!t || !(t->flags & 32))) { return; }
    if(filter.status == 3 && t) { return; }
    result.rows.push_back({owner,weapon,target});
  }};
  for(size_t i{0}; i < events.size(); ++i) {
    auto const &event{events[i]}; if(event.model < 0 || event.model >= 363 || !(event.flags & 64)) { continue; }
    switch(event.actor_class) {
    case 0x3002: case 0x3003: case 0x3005: case 0x3006: case 0x3009: case 0x300a: case 0x3012:
      if(!result.participants.contains(event.identifier)) {
        if(event.actor_class == 0x3005) { result.team = {event.identifier}; }
        if(event.actor_class == 0x3006 && !result.team.empty() && event.related == result.team.front() && result.team.size() < 4) { result.team.push_back(event.identifier); }
        result.participants.emplace(event.identifier,debrief_participant{i,{}});
      } break;
    case 0x3007: case 0x3008: case 0x300f: {
      auto const found{result.participants.find(event.related)}; if(found == result.participants.end()) { break; }
      auto &p{found->second}; size_t const slot{event.actor_class == 0x3007 ? 4U : event.actor_class == 0x3008 ? 6U : 0U};
      p.counts[slot] = narrow16(p.counts[slot] + 1); uint16_t last{0};
      for(size_t j{i}; j < events.size(); ++j) {
        auto const &t{events[j]};
        if(t.flags & 256) { if(t.identifier == event.identifier) { last = 256; } } else if((t.flags & 0x38) && t.related == event.identifier) {
          last = t.flags; if(t.flags & 0x28) { p.counts[slot + 1] = narrow16(p.counts[slot + 1] + 1); } row(p.event,i,j);
        }
      }
    }
    if(filter.side != 5 && p.side != filter.side) {
      return;
    }
    if(filter.initiator != 2) {
      auto const count{filter.initiator == 0 ? std::min<size_t>(1, result.team.size()) : result.team.size()};
      if(std::find(result.team.begin(), result.team.begin() + static_cast<ptrdiff_t>(count), p.identifier) == result.team.begin() + static_cast<ptrdiff_t>(count)) {
        return;
      }
    }
    if(filter.status == 1 && (!t || !(t->flags & 8))) {
      return;
    }
    if(filter.status == 2 && (!t || !(t->flags & 32))) {
      return;
    }
    if(filter.status == 3 && t) {
      return;
    }
    result.rows.push_back({owner, weapon, target});
  }};
  for(size_t i{0}; i < events.size(); ++i) {
    auto const &event{events[i]};
    if(event.model < 0 || event.model >= 363 || !(event.flags & 64)) {
      continue;
    }
    switch(event.actor_class) {
    case 0x3002:
    case 0x3003:
    case 0x3005:
    case 0x3006:
    case 0x3009:
    case 0x300a:
    case 0x3012:
      if(!result.participants.contains(event.identifier)) {
        if(event.actor_class == 0x3005) {
          result.team = {event.identifier};
        }
        if(event.actor_class == 0x3006 && !result.team.empty() && event.related == result.team.front() && result.team.size() < 4) {
          result.team.push_back(event.identifier);
        }
        result.participants.emplace(event.identifier, debrief_participant{i, {}});
      }
      break;
    case 0x3007:
    case 0x3008:
    case 0x300f:
      {
      auto const found{result.participants.find(event.related)};
      if(found == result.participants.end()) {
        break;
      }
      auto &p{found->second};
      size_t const slot{event.actor_class == 0x3007 ? 4U : event.actor_class == 0x3008 ? 6U : 0U};
      p.counts[slot] = narrow16(p.counts[slot] + 1);
      uint16_t last{0};
      for(size_t j{i}; j < events.size(); ++j) {
        auto const &t{events[j]};
        if(t.flags & 256) {
          if(t.identifier == event.identifier) {
            last = 256;
          }
        } else if((t.flags & 0x38) && t.related == event.identifier) {
          last = t.flags;
          if(t.flags & 0x28) {
            p.counts[slot + 1] = narrow16(p.counts[slot + 1] + 1);
          }
          row(p.event, i, j);
        }
      }
      if((last & 256) && event.actor_class == 0x3007) {
        row(p.event, i, {});
      }
      break;
    }
    default:
      break;
    }
  }
  return result;
}
} // namespace flanker
