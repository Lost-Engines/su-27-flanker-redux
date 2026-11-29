#include "ejection.h"
#include "simulation/detail/ai_vectors.h"
#include "simulation/detail/effects.h"

namespace flanker::simulation::detail {
namespace {
bool follows_player(world_state const &e, uint32_t parent) {
  return parent == 0x481d50 || (parent == e.get<uint32_t>(0x51ae7c) && e.get(parent + 0x7f) == 10);
}
}

void ejection_actor::initialise(uint32_t const parent, vector3i const &offset, int32_t const model) {
  if(model != 10 && model != 17) {
    throw format_error{"unknown ejection model"};
  }
  construct_actor(e, a, static_cast<uint32_t>(model), true);
  e.put<uint32_t>(a, 0x45e808);
  auto const parent_basis{e.basis(parent + 0x13)};
  auto basis{parent_basis};
  auto position{e.vector<int32_t>(parent + 0x25)};
  e.put(a + 0xa9, 0);
  e.put<uint8_t>(a + 0xa8, 1);
  e.put<uint8_t>(a + 0x12, e.get<uint8_t>(parent + 0x12));
  if(model == 10) {
    e.put<uint32_t>(a + 0xb9, 0x465718);
    e.put<uint16_t>(a + 0xa6, 1);
    rotate(basis, 2, 773, sine);
    e.put<uint8_t>(a + 0xa1, 255);
  } else {
    e.put<uint32_t>(a + 0xb9, 0x465728);
    e.put<uint16_t>(a + 0xa6, 0);
    rotate(basis, 2, -2048, sine);
    e.put<uint32_t>(parent + 0x87, e.get<uint32_t>(parent + 0x87) & ~0x30U);
  }
  translate(parent_basis, position, offset);
  e.set_basis(a + 0x13, basis);
  e.set_vector(a + 0x25, position);
  e.put(a + 0x91, e.get(parent + 0x91));
  auto const velocity{e.vector(parent + 0x95)};
  e.set_vector(a + 0x95, velocity);
  for(uint32_t j{0}; j < 3; ++j) {
    e.put(a + 0xad + j * 4, velocity[j] * 16384);
  }
  if(e.early_aircraft_motion()) {
    // Both demos clear the camera flags on other crews' seats and parachutes
    // (DOS 0x32222, October 0x4335e0).
    if(parent != e.get<uint32_t>(0x51ae7c)) {
      e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) & ~0x30U);
    }
  } else if(follows_player(e, parent)) {
    e.put<uint32_t>(a + 0x87, e.get<uint32_t>(a + 0x87) | 0x30);
  }
  e.set_basis(a + 0x31, basis);
  e.set_vector(a + 0x43, position);
  basis3i fine;
  for(size_t i{0}; i < 3; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      fine[i][j] = basis[i][j] * 8;
    }
    position[i] = shift_left(position[i], 3);
  }
  e.set_basis(a + 0x4f, fine);
  e.set_vector(a + 0x73, position);
}

int32_t ejection_actor::tick() {
  auto const age{narrow32(int64_t{e.get(a + 0xa9)} + 1)};
  e.put(a + 0xa9, age);
  if(e.get(a + 0x29) < 192 || (!(e.get<uint32_t>(a + 0x87) & 16) && age > 960)) {
    return 1;
  }
  auto const phase{e.get<uint8_t>(a + 0xa8)};
  if(phase == 4) {
    return 0;
  }
  auto acceleration{e.vector<int32_t>(a + 0xad)};
  auto const definition{e.get<uint32_t>(a + 0xb9)};
  if(phase == 1) {
    auto const up{e.vector(a + 0x19)};
    for(size_t j{0}; j < 3; ++j) {
      acceleration[j] = narrow32(int64_t{acceleration[j]} + narrow32(int64_t{e.get(definition)} * up[j] >> 14) - (j == 1 ? 20090 : 0));
    }
    if(age >= e.get(definition + 4)) {
      e.put<uint8_t>(a + 0xa8, phase + 1);
    }
  } else if(phase == 2) {
    e.put(a + 0xa9, int64_t{age} - 1);
    acceleration[1] = narrow32(int64_t{acceleration[1]} - 20090);
    if(e.get<int16_t>(a + 0x97) < 0) {
      e.put<uint8_t>(a + 0xa8, phase + 1);
    }
  } else if(phase == 3) {
    for(size_t j{0}; j < 3; ++j) {
      acceleration[j] = narrow32(int64_t{acceleration[j]} - narrow32(int64_t{acceleration[j]} * e.get<int16_t>(definition + 8) >> 14) - (j == 1 ? 20090 : 0));
    }
    auto desired{ai_direction(acceleration)};
    for(auto &v : desired) {
      v = narrow16(-v);
    }
    auto basis{e.basis(a + 0x13)};
    auto const alignment{narrow16(dot14(basis[1], desired))};
    if(narrow16(16384 - alignment) > 204) {
      vector3s delta;
      for(size_t j{0}; j < 3; ++j) {
        delta[j] = narrow16(desired[j] - basis[1][j]);
      }
      delta = normalise14(delta).first;
      for(size_t j{0}; j < 3; ++j) {
        basis[1][j] = narrow16(basis[1][j] + (delta[j] * 307 >> 14));
      }
    } else {
      basis[1] = desired;
    }
    basis[0] = cross14(basis[1], basis[2]);
    e.set_basis(a + 0x13, orthonormalise14(basis));
    // The child inherits the old velocity but the newly updated attitude.
    e.set_vector(a + 0xad, acceleration);
    if(alignment > 16361) {
      auto const flags{e.get<uint16_t>(a + 0xa6)};
      if(flags & 1) {
        if(e.get(a + 0x29) < 96000) {
          e.put<uint16_t>(a + 0xa6, flags ^ 1);
          eject(a, 17);
        }
      } else if(desired[1] > 16361) {
        e.put<uint8_t>(a + 0xa8, phase + 1);
      }
    }
  }
  e.set_vector(a + 0xad, acceleration);
  vector3s velocity;
  uint32_t squared{0};
  for(size_t j{0}; j < 3; ++j) {
    velocity[j] = narrow16(acceleration[j] >> 14);
    squared += static_cast<uint32_t>(velocity[j] * velocity[j]);
  }
  e.set_vector(a + 0x95, velocity);
  e.put(a + 0x91, narrow16(integer_sqrt(squared)));
  return 0;
}

void ejection_actor::render_state(uint32_t const state) const {
  auto const basis{e.basis(a + 0x13)};
  auto const velocity{e.vector(a + 0x95)};
  vector3s local;
  for(size_t j{0}; j < 3; ++j) {
    local[j] = narrow16(dot14(basis[j], velocity));
  }
  e.put<uint16_t>(state + 0x2a, e.get<uint16_t>(a + 0xa6));
  e.put<int16_t>(state + 0x2c, angle_atan2(-local[1], -local[0], angles) & 16383);
  auto const horizontal{integer_sqrt(static_cast<uint32_t>(local[0] * local[0]) + static_cast<uint32_t>(local[1] * local[1]))};
  e.put<int16_t>(state + 0x2e, angle_atan2(local[2], horizontal, angles));
  e.put<uint16_t>(state + 0x28, 4);
  e.put<int16_t>(state + 0x30, e.get(a + 0xa9));
}

ejection_system::ejection_system(world_state &world, sine_table const &sine, angle_table const &angles)
  : e{world},
    sine{sine},
    angles{angles} {
  allocate_actor = [this](size_t size){return e.allocate(size);};
  register_actor = [this](uint32_t actor){e.register_actor(actor);};
  reset_camera = [](uint32_t, bool){throw format_error{"ejection camera reset is not connected"};};
}
uint32_t ejection_system::eject(uint32_t const parent, int32_t const mode) {
  vector3i offset{};
  int32_t model{10};
  if(mode == 0) {
    offset = {e.get<int16_t>(0x4638b0), e.get<int16_t>(0x4638b2), 0};
  } else if(mode == 17) {
    model = 17;
  } else {
    auto const original_model{e.get<uint32_t>(parent + 0x7f)};
    offset = {e.get<int16_t>(0x480330 + original_model * 2) >> 1, e.get<int16_t>(0x4808e0 + original_model * 2), 0};
  }
  auto const actor{allocate_actor(189)};
  ejection_actor{e, actor, sine, angles}.initialise(parent, offset, model);
  register_actor(actor);
  if(follows_player(e, parent)) {
    e.reference(0x51ae7c, actor);
    for(uint32_t index{0};; ++index) {
      auto const camera{e.get<uint32_t>(0x465978 + index * 4)};
      if(!camera) break;
      if(index >= 64) throw format_error{"unterminated camera list during ejection"};
      reset_camera(camera, true);
    }
  }
  return actor;
}
uint32_t ejection_system::detach_brake_chute(uint32_t const parent) {
  effect_request request;
  request.model = 174;
  request.motion = effect_motion::directed;
  request.position = e.vector<int32_t>(parent + 0x25);
  request.position[1] = 0;
  request.velocity = e.vector(parent + 0x13);
  request.speed = 0;
  request.duration = 640;
  request.drag = -1;
  auto const actor{allocate_actor(194)};
  shape_effect{e, actor}.initialise(request);
  register_actor(actor);
  return actor;
}

} // namespace flanker::simulation::detail
