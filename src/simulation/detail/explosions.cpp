#include "explosions.h"
#include "render/actor_animation.h"
#include "simulation/detail/ai_vectors.h"

namespace flanker::simulation::detail {

void explosion_system::explode(uint32_t const source, vector3i &position, uint32_t const definition, uint32_t const contact, uint32_t const position_address) {
  auto const kind{e.get<int16_t>(definition)};
  auto const power{e.get<int16_t>(definition + 2)};
  auto const radius{e.get<int16_t>(definition + 4)};
  if(power < 1) {
    return;
  }
  auto const impact{position};
  int32_t sample{0};
  auto const stationary{[&](int32_t model, vector3i const &p, int32_t duration, int32_t scale = 0){effect({effect_motion::stationary, model, p, {}, duration, 0, scale, 0});}};
  auto const moving{[&](int32_t model, uint32_t actor, vector3s const &velocity, int32_t duration, int32_t drag, int32_t scale = 0){
    effect({effect_motion::moving, model, e.vector<int32_t>(actor + 0x25), velocity, duration, drag, scale, 0});
  }};
  auto const scatter{[&](uint32_t actor, uint16_t vertical = 200){
    int16_t const z{narrow16(narrow16(random(200)) - 100)};
    int16_t const y{narrow16(narrow16(random(vertical)) - (vertical >> 1))};
    int16_t const x{narrow16(narrow16(random(200)) - 100)};
    auto const velocity{e.vector(actor + 0x95)};
    return vector3s{narrow16(velocity[0] + x), narrow16(velocity[1] + y), narrow16(velocity[2] + z)};
  }};
  switch(kind) {
  case 1:
  case 2:
    if(contact) {
      moving(0x10b, contact, scatter(contact, 100), 80, 3276);
    }
    sample = 14;
    if(position[1] < 640) {
      stationary(0x10d, position, 32);
    } else {
      stationary(0x104, position, 4);
    }
    break;
  case 3:
  case 4:
    sample = 15;
    stationary(0x10a, position, 176);
    if(contact) {
      moving(0x136, contact, e.vector(contact + 0x95), 24, -1);
      for(int i{0}; i < 4; ++i) {
        moving(0x10b, contact, scatter(contact), 160, 3276);
      }
    }
    break;
  case 5:
    sample = 16;
    if(position[1] < 3201) {
      position[1] = 0;
      if(position_address) {
        e.set_vector(position_address, position);
      }
    }
    if(e.dos_demo()) {
      // DOS 0x14fa5 uses EXPL_06 for the flash and sizes it from the effect radius.
      stationary(0x10c, position, 224, radius < 75 ? divide(radius * 16384, 75) : 0);
    } else {
      stationary(e.get<uint32_t>(source) == 0x45e4b0 ? 0x106 : 0x10c, position, 216, power < 1500 ? divide(power * 16384, 1500) : 0);
    }
    break;
  case 6:
    sample = 14;
    stationary(0x10c, position, 256, radius < 75 ? divide(radius * 16384, 75) : 0);
    e.put(0x4645fc, int64_t{e.get(0x4645fc)} + 1);
    break;
  case 7:
    sample = 16;
    stationary(power < 101 ? 0x10d : 0x105, position, power < 101 ? 224 : 32);
    break;
  case 8:
    sample = 16;
    effect({effect_motion::directed, 0x111, {position[0], 0, position[2]}, {e.get<int16_t>(source + 0x13), 0, e.get<int16_t>(source + 0x17)}, 160, 0, 0, 0});
    break;
  case 9:
    sample = 16;
    stationary(0x105, position, 32, radius < 100 ? divide(radius * 16384, 100) : 0);
    break;
  case 10:
    {
    sample = 14;
    auto const extent{e.get<int16_t>(0x480330 + e.get<uint32_t>(source + 0x7f) * 2)};
    auto const scale{e.dos_demo() ? extent * 8 : (extent < 1921 ? extent * 4 : 0)};
    stationary(0x10a, e.vector<int32_t>(source + 0x25), 304);
    if(e.get(source + 0x83) < 1) {
      moving(0x112, source, e.vector(source + 0x95), 24, -1, scale);
    } else {
      stationary(0x112, e.vector<int32_t>(source + 0x25), 24, scale);
    }
    break;
  }
  default:
    break;
  }
  if((e.get<uint32_t>(0x462cc0) & 1) && sample) {
    auto const length{approximate_distance(ai_difference(position, e.vector<int32_t>(0x481d75)))};
    if((length >> 15) < power * 2) {
      int32_t volume{0};
      int32_t size{length >> 11};
      while(size > power * 2) {
        ++volume;
        size >>= 1;
      }
      sound(sample, volume);
    }
  }
  if((position[1] >> 5) < radius) {
    auto const replacement{e.get<int16_t>(0x47e9b8 + (e.get<uint32_t>(source + 0x7f) & 511) * 18)};
    if(replacement) {
      auto const point{e.vector<int32_t>(source + 0x25)};
      auto const heading{e.get<int16_t>(source + 0x8d)};
      crater(replacement, point, heading);
      record_crater(replacement, point, heading, e.get(0x462b70));
    }
  }
  if(e.get<uint32_t>(source + 0x87) & 0x80000) {
    return;
  }
  if(e.get<uint8_t>(0x482860) & 4) {
    network_retire(e.get<uint16_t>(source + 16));
  }
  e.log(0x104, source, 0);
  auto const identifier{e.get<int16_t>(source + 0x10)};
  auto const hit{[&](uint32_t a, int16_t amount){
    direct_damage(a, amount, identifier);
    if(e.get<uint8_t>(0x482860) & 4) {
      network_direct_damage(e.get<uint16_t>(a + 16), amount, static_cast<uint16_t>(identifier));
    }
  }};
  if(contact && !(e.get<uint32_t>(contact + 0x87) & 0x800)) {
    hit(contact, power);
    return;
  }
  if(e.get<uint8_t>(0x482860) & 4) {
    network_area_damage(position, power, radius, kind, static_cast<uint16_t>(identifier));
  }
  // September schedules damage from the impact coordinates before placing
  // the ground flash. Its immediate sweep uses each aircraft's model radius.
  auto const &centre{e.dos_demo() ? impact : position};
  area_damage(centre, power, radius, kind, identifier);
  record_blast(position, power, radius, e.get(0x462b70));
  auto cursor{e.get<uint32_t>(0x482450)};
  while(auto const target{e.next_actor(cursor, e.dos_demo() ? 0x1000 : 0x11000)}) {
    int extent{10};
    if(e.dos_demo()) {
      auto const type{actor_class(e, target)};
      if(type != 0x3005 && type != 0x3006) continue;
      extent = e.get<int16_t>(0x47e9ac + (e.get<uint32_t>(target + 0x7f) & 511) * 18);
    }
    if(e.get(target + 0x83) > 0 && approximate_distance(ai_difference(e.vector<int32_t>(target + 0x25), centre)) < (radius + extent) * 32) {
      hit(target, source == 0x481d50 && target == source ? int16_t{1000} : power);
    }
  }
}

} // namespace flanker::simulation::detail
