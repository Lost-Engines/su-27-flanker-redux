#include "session_actions.h"

namespace flanker::network {
namespace {
void append(bytes &out,auto value) {
  for(size_t i{0}; i < sizeof(value); ++i) { out.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (8 * i))); }
}
}
void session_actions::command(bytes const &body) {
  outbox.append(true,e.get<uint32_t>(0x462b88),0xf000,body);
}
void session_actions::contact(int16_t const id,uint8_t const mask) {
  bytes b{23};
  append(b,id);
  append(b,mask);
  command(b);
}
void session_actions::mark_scenery(vector3i const &p,uint8_t const side) {
  bytes b{22};
  for(auto v:p) { append(b,v); }
  append(b,side);
  command(b);
}
void session_actions::retire(uint16_t const id) {
  bytes b{18};
  append(b,id);
  command(b);
}
void session_actions::direct_damage(uint16_t const id,int16_t const power,uint16_t const source) {
  bytes b{16}; append(b,id); append(b,power); append(b,source); command(b);
}
void session_actions::contact(int16_t const id, uint8_t const mask) {
  bytes b{23};
  append(b, id);
  append(b, mask);
  command(b);
}
void session_actions::mark_scenery(vector3i const &p, uint8_t const side) {
  bytes b{22};
  for(auto v : p) {
    append(b, v);
  }
  append(b, side);
  command(b);
}
void session_actions::retire(uint16_t const id) {
  bytes b{18};
  append(b, id);
  command(b);
}
void session_actions::direct_damage(uint16_t const id, int16_t const power, uint16_t const source) {
  bytes b{16};
  append(b, id);
  append(b, power);
  append(b, source);
  command(b);
}
void session_actions::area_damage(vector3i const &p, int16_t const power, int16_t const radius, int16_t const kind, uint16_t const source) {
  bytes b{17};
  for(auto v : p) {
    append(b, v);
  }
  append(b, power);
  append(b, radius);
  append(b, kind);
  append(b, source);
  command(b);
}
} // namespace flanker::network
