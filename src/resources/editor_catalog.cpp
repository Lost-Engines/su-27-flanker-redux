#include "editor_catalog.h"

namespace flanker {
namespace {
std::string label(data_tables const &image, uint32_t address, size_t length) {
  if(!address) {
    return {};
  }
  auto const bytes{image.read(address, length)};
  binary_view const view{bytes};
  auto text{view.string(0, length)};
  if(auto const end = text.find('\0'); end != std::string::npos) {
    text.resize(end);
  }
  return text;
}
}
editor_aircraft read_editor_aircraft(data_tables const &image, uint8_t type) {
  editor_aircraft a;
  auto const pointer{binary_view{image.read(0x45c670 + uint32_t{type} * 4, 4)}.read<uint32_t>(0)};
  auto const bytes{image.read(pointer, 44)};
  binary_view const record{bytes};
  a.name = label(image, type < 14 ? pointer : binary_view{image.read(0x45c6e0 + uint32_t{type} * 4, 4)}.read<uint32_t>(0), type < 14 ? 10 : 32);
  a.limits = {record.read<uint16_t>(12), record.read<uint16_t>(14), record.read<uint16_t>(16), record.read<uint16_t>(18), record.read<uint16_t>(20), record.read<uint16_t>(22), record.read<uint16_t>(24)};
  a.empty_mass = record.read<uint32_t>(26);
  a.fuel_capacity = record.read<uint32_t>(30);
  a.range = record.read<uint32_t>(34);
  a.sorties = record.read<uint16_t>(38);
  auto preset{record.read<uint32_t>(40)};
  for(size_t j{0}; j < 128; ++j, preset += 72) {
    auto const raw{image.read(preset, 72)};
    if(!raw.front()) return a;
    binary_view const row{raw};
    payload_preset p{label(image, preset, 20), row.read<uint16_t>(20), row.read<uint16_t>(22), {}};
    for(size_t k{0}; k < 12; ++k) {
      p.payloads.push_back({row.read<uint16_t>(24 + k * 4), row.read<uint16_t>(26 + k * 4)});
    }
    while(!p.payloads.empty() && !p.payloads.back()[0]) {
      p.payloads.pop_back();
    }
    a.presets.push_back(std::move(p));
  }
  throw format_error{"unterminated editor payload list"};
}
editor_catalog::editor_catalog(data_tables const &image) {
  auto const bitmap_ids{image.read(0x451a60, map_bitmaps.size() * 4)};
  binary_view const ids{bitmap_ids};
  for(size_t i{0}; i < map_bitmaps.size(); ++i) {
    map_bitmaps[i] = ids.read<uint32_t>(i * 4);
  }
  for(size_t i{0}; i < objects.size(); ++i) {
    auto const raw{image.read(0x453a38 + static_cast<uint32_t>(i) * 27, 27)};
    binary_view const b{raw};
    objects[i] = {b.read<uint16_t>(0), b.read<uint16_t>(4), raw[2], raw[26], b.read<uint32_t>(6), b.read<uint32_t>(10), label(image, b.read<uint32_t>(18), 120)};
  }
  for(size_t i{0}; i < aircraft.size(); ++i) {
    aircraft[i] = read_editor_aircraft(image, static_cast<uint8_t>(i));
  }
}
} // namespace flanker
