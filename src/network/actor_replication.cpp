#include "actor_replication.h"
#include "remote_aircraft.h"
#include "render/actor_animation.h"
#include "simulation/detail/aircraft.h"

namespace flanker::network {
actor_layout network_layout(address_space const &e, uint32_t const a) {
  switch(e.get<uint32_t>(a)) {
  case 0x45e238:
  case 0x45e068:
  case 0x45e000:
  case 0x45ec58:
    return actor_layout::base;
  case 0x45e760:
    return actor_layout::moving;
  case 0x45e0e8:
  case 0x45e710:
    return actor_layout::aircraft;
  case 0x45e858:
    return actor_layout::remote_aircraft;
  case 0x45e4b0:
    return actor_layout::missile;
  case 0x45e1e8:
    return actor_layout::bomb;
  case 0x45ebb0:
    return actor_layout::ballistic;
  case 0x45e670:
  case 0x45e6c0:
    return actor_layout::effect;
  case 0x45e808:
    return actor_layout::ejection;
  case 0x45eaa0:
  case 0x45e2a8:
  case 0x45e8c0:
  case 0x45e2f8:
  case 0x45e910:
  case 0x45e960:
  case 0x45e9b0:
  case 0x45ea50:
  case 0x45ea00:
    return actor_layout::surface;
  default:
    throw format_error{"actor has no network update format"};
  }
}
uint32_t create_remote_actor(simulation::detail::world_state &e, uint8_t const type) {
  size_t size{0};
  uint32_t vt{0};
  uint32_t timer{0};
  bool surface{false};
  switch(type) {
  case 5:
  case 6:
    size = 452;
    vt = 0x45e858;
    break;
  case 7:
    size = 208;
    vt = 0x45e4b0;
    timer = 0xc0;
    break;
  case 8:
    size = 222;
    vt = 0x45e1e8;
    timer = 0xd6;
    break;
  case 9:
  case 10:
  case 17:
  case 18:
  case 19:
  case 20:
  case 21:
    size = 203;
    vt = 0x45e2a8;
    surface = true;
    break;
  case 15:
    size = 194;
    vt = 0x45ebb0;
    timer = 0xba;
    break;
  case 16:
    size = 194;
    vt = 0x45e670;
    break;
  case 22:
    size = 194;
    vt = 0x45e6c0;
    break;
  case 23:
    size = 189;
    vt = 0x45e808;
    break;
  default:
    return 0;
  }
  auto const a{e.allocate(size)};
  e.put(a + 4, 0x1c42);
  if(!surface) {
    auto extension{e.mutable_bytes(a + 0xa2, size - 0xa2)};
    std::fill(extension.begin(), extension.end(), 0);
  }
  if(vt == 0x45e858) {
    remote_aircraft{e, a}.initialise();
    return a;
  }
  simulation::detail::construct_actor(e, a, 0, !surface);
  e.put<uint32_t>(a, vt);
  if(surface) {
    e.put<uint16_t>(a + 0xa2, 0);
    e.put<int16_t>(a + 0xa8, -1);
    e.put<uint16_t>(a + 0xaa, 0);
    e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x800);
  }
  if(vt == 0x45e4b0) {
    e.put<uint32_t>(a + 0xb0, 0);
    e.put<uint32_t>(a + 0xb4, 0);
  }
  if(timer) {
    e.put<uint16_t>(a + timer, 0);
    e.put<uint8_t>(a + timer + 2, 0);
    for(uint32_t j{3}; j < 6; ++j) {
      e.put<uint8_t>(a + timer + j, 1);
    }
  }
  auto const a{e.allocate(size)}; e.put(a + 4,0x1c42);
  if(!surface) { auto extension{e.mutable_bytes(a + 0xa2,size - 0xa2)}; std::fill(extension.begin(),extension.end(),0); }
  if(vt == 0x45e858) { remote_aircraft{e,a}.initialise(); return a; }
  simulation::detail::construct_actor(e,a,0,!surface); e.put<uint32_t>(a,vt);
  if(surface) { e.put<uint16_t>(a + 0xa2,0); e.put<int16_t>(a + 0xa8,-1); e.put<uint16_t>(a + 0xaa,0); e.put<uint32_t>(a + 0x87,e.get<uint32_t>(a + 0x87) | 0x800); }
  if(vt == 0x45e4b0) { e.put<uint32_t>(a + 0xb0,0); e.put<uint32_t>(a + 0xb4,0); }
  if(timer) { e.put<uint16_t>(a + timer,0); e.put<uint8_t>(a + timer + 2,0); for(uint32_t j{3}; j < 6; ++j) { e.put<uint8_t>(a + timer + j,1); } }
  return a;
}
void actor_replication::connect_registry() {
  e.send_created_actor = [this](uint32_t a){ auto const kind{actor_class(e,a)}; send_update(a,kind != 0x300f && kind != 0x3010); };
  e.send_removed_actor = [this](uint16_t id){ outbox.append(true,e.get<uint32_t>(0x462b88),id,std::array<uint8_t,1>{0}); };
  e.send_event = [this](simulation::detail::actor_event const &v,bool reliable){
    bytes payload;
    for(auto field:{v.sender,v.code,v.value}) { payload.push_back(static_cast<uint8_t>(field)); payload.push_back(static_cast<uint8_t>(static_cast<uint16_t>(field) >> 8)); }
    outbox.append(reliable,e.get<uint32_t>(0x462b88),static_cast<uint16_t>(v.recipient),payload);
  };
}
void actor_replication::receive(uint8_t const owner,uint16_t const identifier,binary_reader &input) {
  auto const flags{e.get<uint8_t>(0x482860)}; if(!(flags & 16)) { return; }
  if(owner != e.get<uint32_t>(0x48287d)) {
    auto const sender{input.read<int16_t>()},code{input.read<int16_t>()},value{input.read<int16_t>()};
    if((identifier & 0xf000) == e.get<uint16_t>(0x4645e8)) { e.enqueue({sender,narrow16(identifier),code,value}); } return;
  }
  if(auto const a{e.find(narrow16(identifier))}) {
    if(!codec.decode(a,network_layout(e,a),input)) { e.deactivate(a); } return;
  }
  auto preview{input};
  if(preview.read<uint8_t>() != 255) {
    if((flags & 5) == 5) { std::array<uint8_t,3> const body{15,static_cast<uint8_t>(identifier),static_cast<uint8_t>(identifier >> 8)}; outbox.append(true,e.get<uint32_t>(0x462b88),0xf000,body); }
    return;
  }
  auto const a{create_remote_actor(e,preview.read<uint8_t>())}; if(!a) { return; }
  auto const result{codec.decode(a,network_layout(e,a),input)};
  if(!result || result == 0xffffff00) { e.destroy_actor(a); return; }
  e.register_remote_actor(a,identifier);
  if(e.get<uint32_t>(a) == 0x45e4b0) { if(!missile_trail) { throw format_error{"remote missile trail is not connected"}; } missile_trail(a); }
  auto delay{flags & 0x44 ? e.get(0x482885) : 0}; if(delay < -6 || delay > 6) { delay = 0; }
  if(delay < 0) {
    if(!defer_activation) { throw format_error{"remote actor activation is not connected"}; } defer_activation(identifier,static_cast<uint32_t>(-delay));
    e.put<uint32_t>(a + 0x87,e.get<uint32_t>(a + 0x87) & ~0x6000U);
  } else {
    while(delay--> 0) {
      if(e.get<uint32_t>(a + 0x87) & 0x2000) { e.actor_tick(a); }
      if(e.get<uint32_t>(a + 0x87) & 0x4000) {
        if(!move_fine) { throw format_error{"remote actor fine movement is not connected"}; } for(int j{0}; j < 8; ++j) { move_fine(a); }
      }
    }
  }
}
void actor_replication::send_update(uint32_t const a,bool const reliable) {
  outbox.prepare(reliable); auto const payload{codec.encode(a,network_layout(e,a))}; outbox.append(reliable,e.get<uint32_t>(0x462b88),e.get<uint16_t>(a + 16),payload);
}
void actor_replication::activate(uint16_t const identifier) {
  if(auto const a{e.find(narrow16(identifier))}) { e.put<uint32_t>(a + 0x87,e.get<uint32_t>(a + 0x87) | 0x6000); }
}

} // namespace flanker::network
