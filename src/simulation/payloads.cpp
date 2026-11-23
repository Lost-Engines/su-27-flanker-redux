#include "payloads.h"
#include "math/fixed.h"

namespace flanker::simulation {

weapon_catalogue::weapon_catalogue(data_tables const &image) {
  auto const table{image.read(0x467d30, definitions.size() * 4)};
  for(size_t i{1}; i < definitions.size(); ++i) {
    uint32_t const address{binary_view{table}.read<uint32_t>(i * 4)};
    auto const raw{image.read(address, 49)};
    binary_view const b{raw};
    definitions[i] = {address, b.read<uint32_t>(1), b.read<int32_t>(30), b.read<uint8_t>(34), b.read<int32_t>(35), b.read<int32_t>(45), b.read<int16_t>(45)};
  }
}

void weapon_catalogue::refresh(address_space const &world) {
  for(size_t i{1}; i < definitions.size(); ++i) {
    auto &definition{definitions[i]};
    definition.extension = world.get<int32_t>(definition.address + 45);
    definition.selection_order = world.get<int16_t>(definition.address + 45);
  }
}

uint16_t weapon_catalogue::identifier(uint32_t const address) const {
  for(uint16_t i{0}; i < definitions.size(); ++i) {
    if(definitions[i].address == address) {
      return i;
    }
  }
  throw format_error{"unknown weapon definition address"};
}

weapon_definition const &weapon_catalogue::at(uint16_t const id) const {
  if(id >= definitions.size()) {
    throw format_error{"unrecognised weapon ID"};
  }
  return definitions[id];
}

payloads payloads::load(std::span<std::array<uint16_t, 2> const> const pairs, weapon_catalogue const &weapons) {
  payloads result;
  if(pairs.size() > result.slots.size()) {
    throw format_error{"more than twelve payload slots"};
  }
  for(size_t i{0}; i < pairs.size(); ++i) {
    auto const [quantity, id]{pairs[i]};
    auto &slot{result.slots[i]};
    slot = {id ? narrow16(quantity) : int16_t{0}, id};
    if(!id) {
      continue;
    }
    auto const &w{weapons.at(id)};
    if(quantity) {
      continue;
    }
    switch(w.flags >> 8) {
    case 1:
    case 3:
      if(w.selection_order == w.model || w.model == 206) {
        slot.weapon = 0;
      }
      if(i == 0) {
        result.changed |= 1;
      }
      break;
    case 2:
      if(w.extension == w.model) {
        slot.weapon = 0;
      }
      break;
    case 4:
    case 8:
    case 16:
      slot.weapon = 0;
      break;
    default:
      break;
    }
    if(!slot.weapon) {
      result.changed |= static_cast<uint16_t>(1U << i);
    }
  }
  return result;
}

uint16_t payloads::select_class(uint32_t const mask, weapon_catalogue const &weapons, size_t const count) {
  if(count > slots.size()) {
    throw format_error{"invalid payload layout"};
  }
  uint16_t best{0};
  for(size_t i{0}; i < count; ++i) {
    auto const &s{slots[i]};
    if(s.weapon && s.quantity && (weapons.at(s.weapon).flags & 0x7f0) == mask && (!best || weapons.at(best).selection_order < weapons.at(s.weapon).selection_order)) {
      best = s.weapon;
      selected_slot = static_cast<int16_t>(i);
    }
  }
  if(!best) {
    return 0;
  }
  selected = best;
  return static_cast<uint16_t>(1U << selected_slot);
}

uint16_t payloads::select_definition(uint16_t const id, weapon_catalogue const &weapons, size_t const count) {
  if(count > slots.size()) {
    throw format_error{"invalid payload layout"};
  }
  selected = 0;
  if(!id) {
    return 0;
  }
  auto const &requested{weapons.at(id)};
  for(bool const match_class : {false, true}) {
    for(size_t i{0}; i < count; ++i) {
      auto const &s{slots[i]};
      if(s.weapon && s.quantity && (match_class ? (weapons.at(s.weapon).flags & 0x7f0) == (requested.flags & 0x7f0) : s.weapon == id)) {
        selected = s.weapon;
        selected_slot = static_cast<int16_t>(i);
        return static_cast<uint16_t>(1U << i);
      }
    }
  }
  return 0;
}

std::vector<int16_t> payloads::visible_models(weapon_catalogue const &weapons, size_t const count) const {
  if(count > slots.size()) {
    throw format_error{"invalid payload layout"};
  }
  std::vector<int16_t> result;
  for(size_t i{1}; i < count; ++i) {
    result.push_back(narrow16(weapons.at(slots[i].weapon).model));
  }
  return result;
}

} // namespace flanker::simulation
