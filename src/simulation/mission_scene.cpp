#include "simulation/detail/mission_runtime_state.h"

namespace flanker::simulation {

std::optional<vector3i> mission_runtime::tower_position(vector3i const &position) {
  auto const actor{state->ground_target(position, 208000, 32, 0)};
  if(!actor) {
    return {};
  }
  auto &e{state->e};
  auto eye{e.vector<int32_t>(actor + 0x25)};
  eye[1] = narrow32(int64_t{eye[1]} + e.get<int16_t>(0x47e9ac + (e.get<uint32_t>(actor + 0x7f) & 511) * 18) * 32);
  return eye;
}

world_scene mission_runtime::scene() {
  auto &e{state->e};
  world_scene result;
  result.detail_level = static_cast<uint8_t>(e.get<uint32_t>(0x4659c8) & 3);
  result.random_state = e.get<uint32_t>(0x462d04);
  result.commit_random = [this](uint32_t seed){state->e.put<uint32_t>(0x462d04, seed);};
  result.compose = [this](uint32_t a, model_transform &transform, std::vector<int16_t> &parameters){
    shape_pose pose;
    pose.transform = transform;
    state->appearance.write(a, pose);
    transform = pose.transform;
    if(pose.count < 0 || pose.count > 128) {
      throw format_error{"invalid scene parameter count"};
    }
    parameters.assign(pose.parameters.begin(), pose.parameters.begin() + pose.count);
  };
  auto const add{[&](uint32_t a){
    auto const flags{e.get<uint32_t>(a + 0x87)};
    auto const type{actor_class(e, a)};
    if(flags & 0x800) {
      return;
    }
    if(type == 0x300e) {
      trail_view trail;
      auto &v{trail.value};
      v.position = e.vector<int32_t>(a + 0x25);
      v.flags = e.get<uint8_t>(a + 0xa2);
      v.width_shift = e.get<uint8_t>(a + 0xa3);
      v.material = e.get<uint8_t>(a + 0xa4);
      v.active = e.get(a + 0xab);
      v.age = e.get(a + 0xaf);
      v.age_offset = e.get(a + 0xb3);
      v.first = e.get<int16_t>(a + 0xbb);
      v.last = e.get<int16_t>(a + 0xbd);
      v.history_size = trail_history_size(e.dos_demo());
      for(uint32_t j{0}; j < static_cast<uint32_t>(v.history_size); ++j) {
        v.history[j] = e.vector(a + 0xbf + j * 6);
      }
      trail.commit = [this, a](smoke_trail const &v){state->e.put<int16_t>(a + 0xbd, v.last);};
      result.late.emplace_back(std::move(trail));
    } else if(type == 0x300d) {
      smoke_plume plume;
      auto const parent{e.get<uint32_t>(a + 0xa2)};
      plume.radius = e.get<int16_t>(a + 0xa6);
      plume.age = e.get(a + 0xa8);
      plume.attached = parent != 0;
      plume.position = e.vector<int32_t>((parent ? parent : a) + 0x25);
      if(parent) {
        plume.velocity = e.vector(parent + 0x95);
        plume.basis = e.basis(parent + 0x13);
      }
      result.late.emplace_back(plume);
    } else {
      if(type == 0x3010 && state->fragments.hidden(a)) return;
      actor_view actor;
      actor.address = a;
      actor.model = e.get<uint16_t>(a + 0x7f);
      actor.flags = flags;
      actor.type = type;
      actor.pose.basis = e.basis(a + 0x31);
      actor.pose.position = e.vector<int32_t>(a + 0x43);
      actor.compose = [compose = result.compose, a](model_transform &t, std::vector<int16_t> &p){compose(a, t, p);};
      if(type == 0x3010) {
        result.late.emplace_back(std::move(actor));
      } else {
        result.actors.push_back(std::move(actor));
      }
    }
  }};
  for(auto const head : {0x482450U, 0x4645f4U}) {
    auto p{e.get<uint32_t>(head)};
    for(size_t n{0}; p; p = e.get<uint32_t>(p + 8), ++n) {
      if(n > 65536) {
        throw format_error{"cyclic scene actor list"};
      }
      add(p);
    }
  }
  auto const eighths{e.dos_demo() || !state->fine ? 8 : state->fine};
  state->fragments.append(result, state->data.trigonometry, eighths);
  for(auto const &[key, table] : state->scenery.cells) {
    auto &node{result.placements[key]};
    node.kind = 0x2004;
    auto remaining{e.get<int16_t>(table + 4)};
    auto const capacity{e.get<int16_t>(table + 6)};
    if(remaining < 0 || remaining > capacity || capacity < 0) {
      throw format_error{"invalid scene placement table"};
    }
    for(int index{0}; index < capacity && remaining; ++index) {
      auto const slot{table + 10 + static_cast<uint32_t>(index) * 16};
      auto const model{e.get<uint16_t>(slot + 6)};
      if(!model) {
        continue;
      }
      --remaining;
      node.placements.push_back({e.vector(slot), model, e.get<uint16_t>(slot + 8), e.get<uint32_t>(slot + 12)});
    }
    if(remaining) {
      throw format_error{"scene placement count exceeds live slots"};
    }
  }
  return result;
}

} // namespace flanker::simulation
