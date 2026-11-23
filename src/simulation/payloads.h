#pragma once
#include <array>
#include <span>
#include <vector>
#include "resources/data_tables.h"
#include "io/address_space.h"

namespace flanker::simulation {

struct weapon_definition {
  uint32_t address{0};
  uint32_t flags{0};
  int32_t mass{0};
  uint8_t drag{0};
  int32_t model{0};
  int32_t extension{0};
  int16_t selection_order{0};
};

class weapon_catalogue {
public:
  explicit weapon_catalogue(data_tables const &image);
  void refresh(address_space const &world);
  weapon_definition const &at(uint16_t id) const;
  uint16_t identifier(uint32_t address) const;
private:
  std::array<weapon_definition, 69> definitions{};
};

struct payload_slot {
  int16_t quantity{0};
  uint16_t weapon{0};
};

struct payloads {
  std::array<payload_slot, 12> slots{};
  uint16_t changed{0};
  uint16_t selected{0};
  int16_t selected_slot{0};

  static payloads load(std::span<std::array<uint16_t, 2> const> pairs, weapon_catalogue const &weapons);
  uint16_t select_class(uint32_t mask, weapon_catalogue const &weapons, size_t count);
  uint16_t select_definition(uint16_t id, weapon_catalogue const &weapons, size_t count);
  std::vector<int16_t> visible_models(weapon_catalogue const &weapons, size_t count) const;
};

} // namespace flanker::simulation
