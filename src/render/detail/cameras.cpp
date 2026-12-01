#include "cameras.h"
#include <algorithm>
#include <bit>
#include <cstdlib>
#include "math/attitude.h"

namespace flanker::detail {
namespace {
vector3i difference(vector3i const &a, vector3i const &b) {
  vector3i result;
  for(size_t i{0}; i < 3; ++i) {
    result[i] = narrow32(int64_t{a[i]} - b[i]);
  }
  return result;
}
std::pair<vector3s, int> shorten(vector3i const &v, bool scale_up = true) {
  uint32_t maximum{0};
  for(auto x : v) {
    maximum = std::max(maximum, static_cast<uint32_t>(std::abs(int64_t{x})));
  }
  int shift{maximum ? static_cast<int>(std::bit_width(maximum)) - 14 : 0};
  if(!scale_up) {
    shift = std::max(0, shift);
  }
  vector3s result;
  for(size_t i{0}; i < 3; ++i) {
    result[i] = narrow16(shift >= 0 ? v[i] >> shift : shift_left(v[i], static_cast<unsigned>(-shift)));
  }
  return {result, shift};
}
std::pair<vector3s, int32_t> direction(vector3i const &v) {
  auto const [short_vector, shift]{shorten(v, false)};
  auto const [unit, length]{normalise14(short_vector)};
  return {unit, shift_left(narrow16(length), static_cast<unsigned>(shift))};
}
} // anonymous namespace

camera_state::camera_state(game_data const &data)
  : address_space{data.image},
    data{data} {}

void camera_state::reference(uint32_t const address, uint32_t const value) {
  auto const old{u(address)};
  if(value) {
    put(value + 4, int64_t{get(value + 4)} + 1);
  }
  if(old) {
    put(old + 4, int64_t{get(old + 4)} - 1);
  }
  put<uint32_t>(address, value);
}

vector3s camera_state::transform(uint32_t const address, vector3s const &v, bool const transposed) const {
  auto const b{basis(address)};
  vector3s result;
  for(size_t i{0}; i < 3; ++i) {
    int64_t sum{0};
    for(size_t j{0}; j < 3; ++j) {
      sum += int32_t{v[j]} * (transposed ? b[i][j] : b[j][i]);
    }
    result[i] = narrow16(narrow32(sum) >> 14);
  }
  return result;
}

bool camera_state::accepts_subject(uint32_t const c, uint32_t const flags) const {
  uint32_t const required{0x8000U | (get<uint16_t>(c + 4) & 0xfeffU)};
  return (flags & required) == required && !(flags & static_cast<uint32_t>(h(c + 6)));
}

void camera_state::next(uint32_t const c, std::function<void(int)> const &command) {
  put(0x4643e0, 0);
  auto const head{u(0x482450)};
  if(!head) {
    return;
  }
  auto const live{[&](uint32_t p){return p && (u(p + 0x87) & 0x8000);}};
  auto const eligible{[&](uint32_t p){return p && accepts_subject(c, u(p + 0x87));}};
  if(get<uint16_t>(c + 4) & 0x100) {
    reference(0x51afd8, 0);
    auto const old{u(c + 8)};
    auto const saved{u(0x51afdc)};
    if(old && !live(old) && old != saved && live(saved)) {
      reference(c + 8, saved);
      hput(c + 12, h(0x482350));
      command(0);
      return;
    }
    reference(0x51afdc, 0);
  }
  auto current{u(c + 8)};
  if(!live(current)) {
    reference(c + 8, u(0x51ae7c));
    if(!live(u(c + 8))) {
      reference(c + 8, head);
    }
    size_t limit{0};
    while(u(c + 8) && !live(u(c + 8))) {
      if(++limit > 65536) {
        throw format_error{"cyclic camera actor list"};
      }
      reference(c + 8, u(u(c + 8) + 8));
    }
    current = u(c + 8);
    if(!current) {
      return;
    }
    if(eligible(current)) {
      command(0);
      return;
    }
  }
  uint32_t p{u(current + 8)};
  uint32_t candidate{0};
  uint32_t modifiers{u(0x462da0)};
  for(size_t scanned{0}; p != current; ++scanned) {
    if(scanned > 65536) {
      throw format_error{"camera subject missing from actor list"};
    }
    if(!p) {
      p = head;
      continue;
    }
    if(eligible(p) && (!(modifiers & 3) || ((modifiers & 2) && get<uint8_t>(p + 18) == get<uint8_t>(0x4643fc)) || ((modifiers & 1) && get<uint8_t>(p + 18) != get<uint8_t>(0x4643fc)))) {
      candidate = p;
      if(!(modifiers & 0x3c)) {
        break;
      }
    }
    p = u(p + 8);
  }
  if(candidate) {
    reference(c + 8, candidate);
  }
  if(get<uint16_t>(c + 4) & 0x100) {
    reference(0x51afdc, u(c + 8));
  }
  command(0);
}

int camera_state::initialise(uint32_t const c, std::function<void(int)> const &command, uint32_t const subject) {
  put(0x4643e0, 0);
  reference(0x482344, 0);
  if(subject) {
    reference(c + 8, subject);
  } else if(data.selected_demo() == demo_edition::none) {
    // Retail reselects the requested observer. October 0x405044, like DOS,
    // tests the controller's saved subject and cycles only when it is gone.
    auto const target{lookup(get<uint8_t>(0x4cfe4b) & 4 ? h(0x4cfe5c) : 0)};
    if(target && accepts_subject(c, u(target + 0x87))) {
      reference(c + 8, target);
    }
  }
  auto const p{u(c + 8)};
  if(!p || !(u(p + 0x87) & 0x8000)) {
    next(c, command);
  } else {
    command(0);
  }
  if(get<uint16_t>(c + 4) & 0x100) {
    reference(0x51afdc, u(c + 8));
  }
  return 1;
}

void camera_state::outside_key(uint32_t const c, int const key) {
  auto p{u(c + 8)};
  bool const inspecting{inspect_crash && p == 0x481d50 && !(u(p + 0x87) & 0x8000)};
  if(inspecting && (key == 0x37 || key == 0x74)) {
    crash_manual = true;
  }
  bool const ship{p && (u(p + 0x87) & 0x200)};
  switch(key) {
  case 0:
  case 2:
    reference(0x482344, 0);
    break;
  case 1:
    reference(c + 8, 0);
    return;
  case 3:
    reference(c + 8, u(0x51ae7c));
    put(0x4643e0, 0);
    break;
  case 0x37:
  case 0x74:
    hput(c + 12, h(c + 12) * (key == 0x37 ? 0x3333 : 0x5000) >> 14);
    break;
  case 0x43:
    {
    auto const target{u(0x482344)};
    auto start{target ? u(target + 8) : u(0x482450)};
    auto const modifiers{u(0x462da0)};
    for(int scan{0}; scan < 2; ++scan) {
      auto q{start};
      size_t visited{0};
      while(q) {
        if(++visited > 65536) {
          throw format_error{"cyclic target-camera actor list"};
        }
        if(p && (u(q + 0x87) & 0x10008) == 0x10008 && q != p && approximate_distance(difference(position(q + 0x43), position(p + 0x43))) < 320000 && (!(modifiers & 3) || ((modifiers & 2) && get<uint8_t>(p + 18) == get<uint8_t>(q + 18)) || ((modifiers & 1) && get<uint8_t>(p + 18) != get<uint8_t>(q + 18)))) {
          reference(0x482344, q);
          break;
        }
        q = u(q + 8);
      }
      if(q) {
        break;
      }
      start = u(0x482450);
    }
    break;
  }
  case 0x45:
    reference(c + 8, 0);
    break;
  case 0x47:
  case 0x49:
  case 0x4f:
  case 0x51:
    {
    uint32_t const address{0x47e924U + (key == 0x49 || key == 0x51 ? 2U : 0U)};
    int const sign{key == 0x47 || key == 0x49 ? 1 : -1};
    if(ship && h(address) * sign < 8192) {
      hput(address, h(address) + sign * 1023);
    }
    break;
  }
  case 0x48:
  case 0x50:
    hput(c + 16, std::clamp(int{narrow16(h(c + 16) + (key == 0x48 ? 1 : -1) * (u(0x462da0) & 0x3c ? 273 : 68))}, -4096, 4096));
    break;
  case 0x4b:
  case 0x4d:
    hput(c + 14, h(c + 14) + (key == 0x4b ? 1 : -1) * (u(0x462da0) & 0x3c ? 512 : 128));
    break;
  case 0x4c:
    if(ship) {
      set_vector(0x47e924, vector3s{});
    }
    break;
  default:
    return;
  }
  p = u(c + 8);
  if((!p || !(u(p + 0x87) & 0x8000)) && !inspecting) {
    if(!get(0x4643e0) || narrow16(int64_t{get(0x4643e0)} - get(0x462b70)) < 1) {
      next(c, [&](int k){outside_key(c, k);});
      return;
    }
    hput(c + 12, 512);
  }
  if(!p) {
    return;
  }
  auto const flags{u(p + 0x87)};
  int const minimum{flags & 512 ? 18 : flags & 2048 ? 128 : 32};
  hput(c + 12, std::max(minimum, int{h(c + 12)}));
  int const yaw{h(c + 14) + 4};
  int const pitch{h(c + 16) + 10};
  int const cp{-sine(pitch + 4096, data.trigonometry)};
  vector3s const direction{narrow16(sine(yaw + 4096, data.trigonometry) * cp >> 14), narrow16(-sine(pitch, data.trigonometry)), narrow16(sine(yaw, data.trigonometry) * cp >> 14)};
  set_vector(0x482348, direction);
  auto model{u(p + 0x7f)};
  // The DOS external camera takes the projectile's radius before its model
  // changes to the expiry flash. Replay can deliver that cut after the swap.
  if(data.uses_dos_demo_assets() && model == 73 && actor_class(p) == 0x3007) {
    model = u(u(p + 0xc6) + 35);
  }
  int const size{h(0x47e9ac + model * 18)};
  for(;;) {
    int span{h(c + 12) * size};
    if(span > 96000) {
      hput(c + 12, divide(96000, size));
      span = 96000;
    }
    put(0x482358, span);
    vector3i offset;
    for(size_t i{0}; i < 3; ++i) {
      offset[i] = narrow32(int64_t{span} * direction[i] >> 14);
    }
    set_vector(0x482338, offset);
    if(!(flags & 512)) {
      break;
    }
    vector3s const shift{narrow16(h(0x480330 + model * 2) * h(0x47e924) >> 14), narrow16((h(0x4808e0 + model * 2) * h(0x47e926) >> 14) + divide(h(c + 12), 6) * size), narrow16(h(0x480608 + model * 2) * h(0x47e928) >> 14)};
    set_vector(0x4628b4, shift);
    if(h(c + 12) > 64) {
      return;
    }
    vector3s negative;
    for(size_t i{0}; i < 3; ++i) {
      negative[i] = narrow16(-int64_t{offset[i]});
    }
    auto local{transform(p + 0x31, negative, true)};
    for(size_t i{0}; i < 3; ++i) {
      local[i] = narrow16(local[i] + shift[i]);
    }
    int const length{h(0x480330 + model * 2)};
    if(std::abs(int{local[0]}) >= length + (length >> 4) || std::abs(int{local[1]}) >= h(0x4808e0 + model * 2) * 3 || std::abs(int{local[2]}) >= narrow16(divide(length, 2))) {
      return;
    }
    hput(c + 12, h(c + 12) + 1);
  }
  if(flags & 2048) {
    set_vector(0x4628b4, vector3s{0, narrow16(std::max(0, divide(h(c + 12), 6) - 8) * size), 0});
  }
}

std::array<int32_t, 12> camera_state::chase_target(uint32_t const c) const {
  // Virtual get-pose (vtable + 0x48) returns simulation state, not the
  // extrapolated drawing pose. The player's aircraft has a separate pose.
  auto const p{u(c + 8)};
  auto const pose{p + (u(p) == 0x45e0e8 ? 0x21cU : 0x13U)};
  auto const direction{transform(pose, vector(0x482348))};
  auto pos{position(pose + 18)};
  int const span{h(0x482358)};
  for(size_t i{0}; i < 3; ++i) {
    pos[i] = narrow32(int64_t{pos[i]} - narrow16(direction[i] * span >> 14));
  }
  pos[1] = std::max(58, pos[1]);
  auto const forward{vector(pose)};
  auto const up{vector(pose + 6)};
  auto const velocity{vector(p + 0x95)};
  int const scale{data.uses_dos_demo_assets() ? 1 : 8};
  std::array<int32_t, 12> result;
  for(size_t i{0}; i < 3; ++i) {
    result[i] = narrow32(int64_t{pos[i]} * scale);
    result[3 + i] = forward[i] * scale;
    result[6 + i] = -up[i] * scale;
    result[9 + i] = velocity[i];
  }
  return result;
}

void camera_state::chase_key(uint32_t const c, int const key) {
  switch(key) {
  case 0:
  case 2:
    break;
  case 1:
    reference(c + 8, 0);
    return;
  case 0x45:
    reference(c + 8, 0);
    break;
  case 0x37:
  case 0x74:
    hput(c + 12, h(c + 12) * (key == 0x37 ? 0x3333 : 0x5000) >> 14);
    break;
  case 0x48:
  case 0x50:
    hput(c + 16, std::clamp(h(c + 16) + (key == 0x48 ? -128 : 128), -1365, 1365));
    break;
  case 0x4b:
  case 0x4d:
    hput(c + 14, std::clamp(h(c + 14) + (key == 0x4b ? 128 : -128), -1365, 1365));
    break;
  case 0x4c:
    hput(c + 16, -91);
    hput(c + 14, -136);
    break;
  default:
    return;
  }
  auto const p{u(c + 8)};
  if(!p || !(u(p + 0x87) & 0x8000)) {
    next(c, [&](int k){chase_key(c, k);});
    return;
  }
  hput(c + 12, std::clamp(int{h(c + 12)}, 40, 256));
  int const yaw{h(c + 14) + 4};
  int const pitch{h(c + 16) + 5};
  int const cp{sine(pitch + 4096, data.trigonometry)};
  set_vector(0x482348, vector3s{narrow16(sine(yaw + 4096, data.trigonometry) * cp >> 14), narrow16(sine(pitch, data.trigonometry)), narrow16(sine(yaw, data.trigonometry) * cp >> 14)});
  bool const demo{data.uses_dos_demo_assets()};
  for(;;) {
    int span{h(0x47e9ac + (u(p + 0x7f) & 511) * 18) * h(c + 12)};
    auto const flags{u(p + 0x87)};
    if(!demo && !(flags & 4096)) {
      span *= 2;
    } else if(flags & 256) {
      span >>= 1;
    }
    put(0x482358, span);
    if(span < 16384) {
      break;
    }
    hput(c + 12, h(c + 12) * 0x3333 >> 14);
  }
  int32_t const now{demo ? get(0x462b70) : narrow32(int64_t{get(0x462b94)} + int64_t{get(0x462b90)} * 8)};
  put(0x482410, int64_t{now} + (key == 0 ? 0 : demo ? 48 : 384));
  if(key == 0) {
    put(0x482448, now);
    auto const target{chase_target(c)};
    for(uint32_t i{0}; i < target.size(); ++i) {
      put(0x482418 + i * 4, target[i]);
    }
  }
}

void camera_state::commit(vector3i const &pos, vector3s forward, vector3s up) {
  forward = normalise14(forward).first;
  up = normalise14(up).first;
  int16_t const projection{narrow16(dot14(forward, up))};
  for(size_t i{0}; i < 3; ++i) {
    up[i] = narrow16(up[i] - (forward[i] * projection >> 14));
  }
  up = normalise14(up).first;
  basis3s const b{cross14(up, forward), up, forward};
  auto const inverse{transpose(b)};
  vector3i translation;
  for(size_t i{0}; i < 3; ++i) {
    int64_t sum{0};
    for(size_t j{0}; j < 3; ++j) {
      sum += narrow32(int64_t{pos[j]} * b[i][j] >> 14);
    }
    translation[i] = narrow32(-sum);
  }
  set_basis(0x51af71, b);
  set_vector(0x51af83, pos);
  set_basis(0x51aef8, inverse);
  set_vector(0x51af0a, translation);
  draw_world();
}

void camera_state::handoff(uint32_t const c, std::function<void(int)> const &command) {
  auto const next{u(0x51afd8)};
  if((get<uint16_t>(c + 4) & 256) && next) {
    if(u(next + 0x87) & 0x8000) {
      reference(c + 8, next);
      hput(0x482350, h(c + 12));
      hput(c + 12, divide(get(0x482358), h(0x47e9ac + (u(next + 0x7f) & 511) * 18)));
      command(2);
    }
    reference(0x51afd8, 0);
  }
}

void camera_state::outside_frame(uint32_t const c) {
  auto p{u(c + 8)};
  auto const command{[&](int k){outside_key(c, k);}};
  if(inspect_crash && p == 0x481d50 && !(u(p + 0x87) & 0x8000)) {
    if(!crash_tick) {
      crash_tick = get(0x462b70);
      crash_distance = h(c + 12);
    }
    // Hold the close view for three seconds, then pull back over three more.
    // Zoom keys take over permanently; inspecting the wreck never cycles away.
    if(!crash_manual) {
      int const elapsed{std::clamp(get(0x462b70) - *crash_tick - 48, 0, 48)};
      hput(c + 12, crash_distance + (512 - crash_distance) * elapsed / 48);
    }
    command(0);
  } else if(!p || !(u(p + 0x87) & 0x8000)) {
    if(p && !get(0x4643e0)) {
      // The September DOS camera (0x2a554) holds every retired subject for 288 ticks.
      bool const brief_hold{!data.uses_dos_demo_assets() && actor_class(p) == 0x3007
        && (get<uint8_t>(u(p + 0xc6) + 0x44) & 16)};
      int const duration{brief_hold ? 48 : 288};
      put(0x4643e0, int64_t{get(0x462b70)} + duration);
      command(0);
    } else if(!p || narrow16(int64_t{get(0x4643e0)} - get(0x462b70)) <= 0) {
      next(c, command);
      if(!u(c + 8)) {
        return;
      }
    }
  } else {
    handoff(c, command);
  }
  vector3i pos;
  for(;;) {
    p = u(c + 8);
    auto const target{u(0x482344)};
    if(!target || !(u(target + 0x87) & 0x8000) || direction(difference(position(target + 0x43), position(p + 0x43))).second > 384000) {
      reference(0x482344, 0);
    } else {
      auto forward{normalise14(shorten(difference(position(target + 0x43), position(p + 0x43)), false).first).first};
      auto const side{normalise14(cross14(vector(p + 0x31), forward)).first};
      for(size_t i{0}; i < 3; ++i) {
        forward[i] = narrow16(forward[i] + (side[i] >> 2));
      }
      forward = normalise14(forward).first;
      set_vector(0x482348, forward);
      vector3i offset;
      for(size_t i{0}; i < 3; ++i) {
        offset[i] = narrow32(int64_t{get(0x482358)} * forward[i] >> 14);
      }
      set_vector(0x482338, offset);
    }
    pos = difference(position(p + 0x43), position(0x482338));
    if(u(p + 0x87) & 0xa00) {
      auto const shift{transform(p + 0x31, vector(0x4628b4))};
      for(size_t i{0}; i < 3; ++i) {
        pos[i] = narrow32(int64_t{pos[i]} + shift[i]);
      }
    }
    if(pos[1] > 31) {
      break;
    }
    if(u(0x482344)) {
      pos[1] = 32;
      break;
    }
    if(h(c + 16) > 3639) {
      break;
    }
    command(0x48);
  }
  put(0x463d20, pos[1]);
  commit(pos, vector(0x482348), {0, -16384, 0});
}

void camera_state::dos_chase_frame(std::array<int32_t, 12> const &target) {
  // 0x2adae advances the camera at the 16 Hz mission clock. Positions are
  // 32-bit, while each orientation and velocity difference wraps to 16 bits.
  int32_t const now{get(0x462b70)};
  auto const elapsed{static_cast<uint16_t>(int64_t{now} - get(0x482448))};
  auto pos{position(0x482418)};
  vector3s forward{}, up{};
  for(uint32_t i{0}; i < 3; ++i) {
    forward[i] = narrow16(get(0x482424 + i * 4));
    up[i] = narrow16(get(0x482430 + i * 4));
  }
  if(elapsed) {
    put(0x482448, now);
    bool const settling{narrow16(int64_t{now} - get(0x482410)) < 0};
    auto velocity{position(0x48243c)};
    for(uint32_t i{0}; i < 3; ++i) {
      up[i] = narrow16(up[i] + (narrow16(target[6 + i] - up[i]) >> 2));
    }
    for(int step{elapsed}; step > 0; --step) {
      for(uint32_t i{0}; i < 3; ++i) {
        int32_t const remaining{narrow32(int64_t{target[i]} - pos[i])};
        int16_t const lag{narrow16(int64_t{divide(remaining, narrow16(step))} - velocity[i])};
        int16_t const drift{narrow16(target[9 + i] - velocity[i])};
        velocity[i] = narrow16(velocity[i] + (lag >> 5) + (drift >> (settling ? 2 : 4)));
        pos[i] = narrow32(int64_t{pos[i]} + velocity[i]);
        forward[i] = narrow16(forward[i] + (narrow16(target[3 + i] - forward[i]) >> 3));
      }
      pos[1] = std::max(58, pos[1]);
    }
    set_vector(0x482418, pos);
    set_vector(0x48243c, velocity);
    for(uint32_t i{0}; i < 3; ++i) {
      put(0x482424 + i * 4, forward[i]);
      put(0x482430 + i * 4, up[i]);
    }
  }
  put(0x463d20, pos[1]);
  commit(pos, forward, up);
}

void camera_state::chase_frame(uint32_t const c) {
  auto p{u(c + 8)};
  auto const command{[&](int k){chase_key(c, k);}};
  if(!p || !(u(p + 0x87) & 0x8000)) {
    if(p && !get(0x4643e0)) {
      put(0x4643e0, int64_t{get(0x462b70)} + 48);
      auto const old{position(p + 0x25)};
      auto const delta{position(0x482424)};
      unsigned const shift{data.uses_dos_demo_assets() ? 0U : 3U};
      vector3i pos;
      vector3s forward;
      for(size_t i{0}; i < 3; ++i) {
        pos[i] = narrow32(int64_t{shift_left(old[i], shift)} - delta[i]);
        forward[i] = narrow16(delta[i] >> shift);
      }
      set_vector(0x482418, pos);
      for(auto &v : pos) {
        v >>= shift;
      }
      commit(pos, forward, {0, -16384, 0});
      return;
    }
    if(p && narrow16(int64_t{get(0x4643e0)} - get(0x462b70)) > 0) {
      draw_world();
      return;
    }
    next(c, command);
    if(!u(c + 8)) {
      return;
    }
  }
  handoff(c, command);
  p = u(c + 8);
  auto const target{chase_target(c)};
  if(data.uses_dos_demo_assets()) {
    dos_chase_frame(target);
    return;
  }
  int32_t const now{narrow32(int64_t{get(0x462b94)} + int64_t{get(0x462b90)} * 8)};
  auto const steps{static_cast<uint16_t>(int64_t{now} - get(0x482448))};
  if(steps) {
    put(0x482448, now);
    for(uint32_t j{0}; j < 3; ++j) {
      for(auto const &[address, offset] : std::array<std::pair<uint32_t, size_t>, 2>{{{0x482430, 6}, {0x482424, 3}}}) {
        int32_t const old{get(address + j * 4)};
        put(address + j * 4, int64_t{old} + (narrow32(int64_t{target[offset + j]} - old) >> 2));
      }
    }
    for(int step{steps}; step > 0; --step) {
      auto velocity{position(0x48243c)};
      auto pos{position(0x482418)};
      bool const fast{narrow16(int64_t{get(0x462b70)} - get(0x482410)) < 0};
      for(size_t i{0}; i < 3; ++i) {
        int32_t const demand{narrow32(int64_t{divide(narrow32(int64_t{target[i]} - pos[i]), narrow16(step) * 2)} - velocity[i])};
        int32_t const damping{narrow32(int64_t{target[9 + i]} - velocity[i])};
        velocity[i] = narrow32(int64_t{velocity[i]} + (demand >> (fast ? 5 : 7)) + (damping >> (fast ? 4 : 5)));
        pos[i] = narrow32(int64_t{pos[i]} + velocity[i]);
      }
      pos[1] = std::max(464, pos[1]);
      set_vector(0x48243c, velocity);
      set_vector(0x482418, pos);
    }
  }
  auto pos{position(0x482418)};
  auto const forward_long{position(0x482424)};
  auto const up_long{position(0x482430)};
  vector3s forward;
  vector3s up;
  for(size_t i{0}; i < 3; ++i) {
    pos[i] >>= 3;
    forward[i] = narrow16(forward_long[i] >> 3);
    up[i] = narrow16(up_long[i] >> 3);
  }
  put(0x463d20, pos[1]);
  if(h(0x462ba8)) {
    auto const type{u(p)};
    auto const velocity{vector(p + (type == 0x45e0e8 || type == 0x45e710 ? 0x9bU : 0x95U))};
    for(size_t i{0}; i < 3; ++i) {
      pos[i] = narrow32(int64_t{pos[i]} + divide(narrow32(int64_t{velocity[i]} * get(0x462b98) * 16), 1000));
    }
  }
  commit(pos, forward, up);
}

void camera_state::tower_key(uint32_t const c, int const key) {
  int const zoom{h(c + 20)};
  if(key == 0x37 && zoom < 10) {
    hput(c + 20, zoom + 1);
  } else if(key == 0x74 && zoom > 0) {
    hput(c + 20, zoom - 1);
  }
}

void camera_state::tower_location(uint32_t const c) {
  auto const p{u(0x51ae7c)};
  vector3i pos;
  std::optional<vector3i> tower;
  if(tower_position) {
    tower = tower_position(position(p + 0x25));
  } else if(auto const q = nearby(position(p + 0x25), 208000, 32)) {
    tower = position(q + 0x25);
    (*tower)[1] = narrow32(int64_t{(*tower)[1]} + h(0x47e9ac + (u(q + 0x7f) & 511) * 18) * 32);
  }
  if(tower) {
    pos = *tower;
  } else {
    pos = position(p + 0x25);
    auto const forward{vector(p + 0x13)};
    auto const up{vector(p + 0x19)};
    for(size_t i{0}; i < 3; ++i) {
      pos[i] = narrow32(int64_t{pos[i]} + forward[i] - (up[i] >> 5));
    }
    pos[1] = std::max(64, pos[1]);
  }
  set_vector(c + 8, pos);
}

void camera_state::tower_frame(uint32_t const c) {
  auto const pos{position(u(0x51ae7c) + 0x43)};
  auto const origin{position(c + 8)};
  vector3i delta;
  vector3s forward;
  for(;;) {
    delta = difference(pos, origin);
    forward = shorten(delta).first;
    int const zoom{h(c + 20)};
    if(zoom < 1) {
      break;
    }
    for(auto &v : delta) {
      v >>= zoom & 31;
    }
    if(approximate_distance(delta) > 1280) {
      break;
    }
    hput(c + 20, zoom - 1);
  }
  auto const camera{difference(pos, delta)};
  put(0x463d20, camera[1]);
  commit(camera, forward, {0, -16384, 0});
}

std::array<std::array<int, 3>, 8> camera_state::launch_clock(uint32_t const ticks) {
  put<uint8_t>(0x47e2ae, get<uint8_t>(0x47e35c) + 15);
  auto const seconds{ticks >> 4};
  auto const tens{seconds / 10};
  auto const minutes{tens / 6};
  auto const ten_minutes{minutes / 10};
  auto const hours{ten_minutes / 6};
  auto const day{hours / 24 + 1};
  auto const hour{hours % 24};
  return {{{static_cast<int>(day / 10), 341, 220}, {static_cast<int>(day % 10), 354, 220}, {static_cast<int>(hour / 10), 281, 248}, {static_cast<int>(hour % 10), 294, 248}, {static_cast<int>(ten_minutes % 6), 311, 248}, {static_cast<int>(minutes % 10), 324, 248}, {static_cast<int>(tens % 6), 341, 248}, {static_cast<int>(seconds % 10), 354, 248}}};
}

} // namespace flanker::detail
