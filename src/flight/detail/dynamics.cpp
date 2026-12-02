#include <algorithm>
#include <cstdlib>
#include "environment.h"

namespace flanker::flight::detail {
namespace {

int32_t force(int32_t const magnitude, int32_t const coefficient) {
  return scaled(magnitude, coefficient, 14);
}

int32_t tail_slide(player_state &p, environment &e, int32_t const old_aoa_absolute) {
  /// During a tail slide the body and flight-path frames move independently.
  if(p.get(0x1f4) < 0) {
    p.put(0x1f4, 1);
    p.put(0x91, 0);
    auto b{p.basis(0x21c)};
    b[0] = {0, -16383, 0};
    b[1] = cross14(b[2], b[0]);
    b = orthonormalise14(b);
    p.set_basis(0x21c, b);
    p.set_basis(0x23a, transpose(b));
    auto high{p.basis<int32_t>(0x276)};
    high[0] = {0, -131072, 0};
    high[1] = cross17(high[2], high[0]);
    high = orthonormalise17(high);
    p.set_basis(0x276, high);
    p.set_basis(0x2a6, transpose(high));
  }
  int32_t aoa{p.get<int16_t>(0xeb)};
  int32_t acceleration{0};
  if(old_aoa_absolute < 1820) {
    acceleration = scaled(aoa + p.get(0x1dc), 7433, 12);
  } else {
    acceleration = 8967 - scaled(old_aoa_absolute, 20176, 12);
    if(aoa < 0) {
      acceleration = -acceleration;
    }
  }
  p.put(0x1ec, int64_t{p.get(0x1ec)} + divide(mul(p.get(0x30c), acceleration), 4800));
  int16_t const rate{narrow16(p.get(0x1ec) >> 4)};
  auto b{p.basis(0x13)};
  vector3s delta;
  for(size_t i{0}; i < 3; ++i) {
    delta[i] = narrow16(b[1][i] * rate >> 14);
    b[0][i] = narrow16(b[0][i] + delta[i]);
  }
  b = orthonormalise14(b);
  p.set_basis(0x13, b);
  auto high{p.basis<int32_t>(0x4f)};
  for(size_t i{0}; i < 3; ++i) {
    high[0][i] = narrow32(int64_t{high[0][i]} + delta[i] * 8);
  }
  high = orthonormalise17(high);
  p.set_basis(0x4f, high);
  vector3s relative;
  for(size_t i{0}; i < 3; ++i) {
    relative[i] = narrow16(dot14(b[i], p.basis(0x21c)[0]));
  }
  aoa = angle_atan2(-relative[1], relative[0], e.motion.atan);
  p.put<int16_t>(0xeb, aoa);
  int16_t const horizontal{narrow16((relative[0] * sine(aoa + 4096, e.motion.sine) >> 14) - (relative[1] * sine(aoa, e.motion.sine) >> 14))};
  int32_t const slip{angle_atan2(relative[2], horizontal, e.motion.atan)};
  p.put<int16_t>(0xed, slip);
  int32_t const roll_help{divide(p.get(0x1ec), -60)};
  if(p.get(0x30c) > 70) {
    p.put(0x1ec, scaled(p.get(0x1ec), 2607, 14));
    b = p.basis(0x13);
    rotate(b, 2, -aoa, e.motion.sine);
    rotate(b, 1, -slip, e.motion.sine);
    p.set_basis(0x21c, b);
    p.set_vector(0x22e, p.vector<int32_t>(0x25));
    p.set_basis(0x23a, transpose(b));
    high = p.basis<int32_t>(0x4f);
    rotate17(high, 2, -aoa, e.motion.sine);
    rotate17(high, 1, -slip, e.motion.sine);
    p.set_basis(0x276, high);
    p.set_vector(0x29a, p.vector<int32_t>(0x73));
    p.set_basis(0x2a6, transpose(high));
    p.put(0x1d8, 2);
  }
  return roll_help;
}

int32_t touchdown(player_state &p, environment &e) {
  int32_t const ground{e.get(0x463b84)};
  int32_t const forward_y{p.get<int16_t>(0x15)};
  bool const belly{e.motion.on_belly(p)};
  if(p.get(0x232) + p.get<int16_t>(0x1fa) >= ground - (forward_y >> 7) - (belly ? e.motion.belly_drop : 0)) {
    return 0;
  }
  int32_t const vertical_limit{e.get(0x464400) == 0 ? narrow16(4 - scaled(p.get(0x32c), 20, 14)) : -24};
  int32_t const pitch_limit{e.get(0x464400) == 0 ? 0 : -1427};
  if(p.get<int16_t>(0x97) < vertical_limit || forward_y < pitch_limit || p.get<int16_t>(0x1b) < 15395 || (!e.motion.mig29_mod && !p.gear_down())) {
    return e.impact();
  }
  e.put(0x465964, 3);
  auto b{p.basis(0x23a)};
  b[1] = {0, 16384, 0};
  b[2][1] = 0;
  b[0][1] = 0;
  b[0] = normalise14(b[0]).first;
  p.put<int16_t>(0xed, 0);
  int32_t const x{p.get<int16_t>(0x13)};
  int32_t const z{p.get<int16_t>(0x17)};
  p.put<int16_t>(0xeb, angle_atan2(forward_y, integer_sqrt(static_cast<uint32_t>(x * x + z * z)), e.motion.atan));
  b[2] = cross14(b[0], b[1]);
  p.set_basis(0x23a, b);
  p.set_basis(0x21c, transpose(b));
  basis3i high;
  for(size_t i{0}; i < 3; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      high[i][j] = b[i][j] * 8;
    }
  }
  p.set_basis(0x2a6, high);
  p.set_basis(0x276, transpose(high));
  p.put(0x208, shift_left(ground, 2));
  p.put(0x214, shift_left(ground, 5));
  p.set_basis(0x13, p.basis(0x21c));
  p.set_vector(0x25, p.vector<int32_t>(0x22e));
  p.set_basis(0x4f, p.basis<int32_t>(0x276));
  p.set_vector(0x73, p.vector<int32_t>(0x29a));
  p.put<int16_t>(0x1fa, 0);
  p.put<int16_t>(0x2f6, 128);
  uint32_t square{0};
  for(auto const value : p.vector(0x95)) {
    square += static_cast<uint32_t>(value * value);
  }
  p.put(0x91, narrow16(integer_sqrt(square)));
  p.set_vector(0xf3, vector3s{0, 0, 0});
  p.put(0x1d8, 0);
  e.events.push_back({event_kind::sound, 9, 0});
  int32_t surface{e.landing_surface(p)};
  if(belly && p.get<uint32_t>(0x91) < 199) {
    surface = 0x463588; // Airfield record used by the mod for an off-runway slide.
  }
  if(!surface) {
    if(!e.motion.mig29_mod) p.put(0x1e8, 0);
    return e.impact();
  }
  p.put(0x1e8, surface);
  e.events.push_back({event_kind::mission_event, 13, 0});
  return 0;
}

int32_t normal_flight(player_state &p, environment &e) {
  int32_t const old_absolute{narrow16(std::abs(int{p.get<int16_t>(0xeb)}))};
  int32_t const load{shift_left(p.get(0x31c), 2)};
  p.put(0x1d0, p.get(0x1d0) - 1);
  if(p.get(0x1d0) < 1 && !e.get(0x465964)) {
    p.put(0x1d0, 32);
    int32_t const pressure{p.get(0x30c)};
    if(pressure > 10000 || (pressure > 4500 && (p.get<uint16_t>(0x107) & 6)) || (old_absolute > 1069 && pressure > 70)) {
      e.put(0x465964, 2);
      p.put(0x1d0, 1);
    }
  }
  p.put(0x31c, std::max(15, p.get(0x31c)));
  int32_t const pressure{p.get(0x30c)};
  int32_t const authority{pressure < 226 ? divide(int64_t{pressure} * 16384, 225) : 16384};
  int32_t const thrust_y{force(p.get(0x314), p.get<int16_t>(0x2d8))};
  int32_t const pitch{e.get<int16_t>(0x481b70)};
  int32_t const roll{e.get<int16_t>(0x481b72)};
  int32_t const rudder{e.get<int16_t>(0x481b74)};
  int32_t const damage{e.get(0x4820e0)};
  int32_t target{0};
  if(damage & 0x800) {
    target = -scaled(mul(pitch, e.get(0x463ce8)), 4, 14);
  } else {
    int32_t demand{-mul(scaled(scaled(p.get(0x310), pitch, 13), divide(shift_left(e.get(0x463ccc), 12), 11500), 12), p.get(0x32c)) >> 14};
    demand = std::clamp(demand, -384, 1664);
    target = divide(shift_left(divide(shift_left(demand, 10), p.get(0x31c)), 12), e.get(0x463cd4));
    if(!((e.motion.flight_model != model::dos_demo && (e.get(0x481d34) & 0x180)) || (damage & 0x20))) {
      int32_t const mach{p.get<int16_t>(0xf1)};
      int32_t const multiplier{mach > 2048 ? 4096 + ((mach - 2048) >> 1) : 4096};
      int32_t const pressure2{scaled(multiplier, pressure, 12)};
      int32_t const damper{pressure2 >= 3072 ? 1024 : (3584 - pressure2) * 2};
      int32_t const g_damper{pressure2 >= 6656 ? 1024 : 7680 - pressure2};
      target -= scaled(p.get<int16_t>(0xf7) + (p.get(0x1ec) >> (e.motion.flight_model == model::dos_demo ? 1 : 2)), damper, 12) + scaled(p.get<int16_t>(0x2f6) - 128, g_damper, 14);
    }
  }
  target += divide(mul(e.get(0x463cd0) - e.get(0x481d20), 4096), e.get(0x463cd8));
  int32_t const roll_rate{std::clamp(int{p.get<int16_t>(0xf3)}, -1228, 1228)};
  target = std::clamp(target, -910, e.get(0x463ce8)) + scaled(scaled(p.get<int16_t>(0x2de), p.get<int16_t>(0x2d8), 14), scaled(roll_rate, roll_rate, 12), 14);
  p.put(0x1dc, target);
  int32_t roll_help{0};
  switch(p.get(0x1d8)) {
  case 1:
    {
    int32_t const error{std::clamp(p.get<int16_t>(0xeb) - target, -136, 136)};
    int32_t const q{std::min(1024, divide(p.get(0x308), 25))};
    int32_t const angular_acceleration{scaled(e.get(0x463cd8), error, 12) + scaled(e.get(0x463cb8), p.get(0x1ec), 15)};
    p.put(0x1ec, std::clamp(p.get(0x1ec) + scaled(q, angular_acceleration, 11), -682, 682));
    p.put<int16_t>(0xeb, p.get<int16_t>(0xeb) + (p.get(0x1ec) >> 4));
    if(pressure < 225) {
      p.put(0x1d8, 2);
    }
    if(old_absolute > 1456 - (narrow16(std::abs(roll)) >> 5) || old_absolute > 2002 - narrow16(std::abs(int{p.get<int16_t>(0xed)}))) {
      p.put(0x1d8, 4);
    }
    break;
  }
  case 2:
    {
    int32_t const rate{p.get(0x1ec) + scaled((((target - p.get<int16_t>(0xeb)) >> 1) - p.get(0x1ec)) >> 4, authority, 14)};
    p.put(0x1ec, std::clamp(rate, -910, 910));
    p.put<int16_t>(0xeb, p.get<int16_t>(0xeb) + (p.get(0x1ec) >> 4));
    if(pressure >= 293) {
      p.put(0x1d8, 1);
    } else if(pressure < 71) {
      p.put(0x1d8, 3);
    }
    if((p.get<int16_t>(0xeb) > 1183 && narrow16(std::abs(int{p.get<int16_t>(0xed)})) > 546) || p.get<int16_t>(0xeb) < -1137) {
      p.put(0x1d8, 4);
    }
    roll_help = -p.get(0x1ec) >> 2;
    break;
  }
  case 3:
    roll_help = tail_slide(p, e, old_absolute);
    break;
  default:
    throw format_error{"normal flight called for another regime"};
  }
  int32_t const aoa{p.get<int16_t>(0xeb)};
  int32_t effective{std::clamp(aoa + e.get(0x463cdc), -1365, 1365)};
  if(effective > 819) {
    effective -= (effective - 819) >> 1;
  }
  int32_t const lift{scaled(e.get(0x463cd4), effective, 12)};
  int32_t const qfade{divide(shift_left(pressure, 14), -12000) + 16384};
  p.put<int16_t>(0x2f6, thrust_y + scaled(scaled(scaled(qfade, e.get(0x481d1c), 14), authority, 14) + lift, load, 12));
  if((damage & 0x10) && p.get<int16_t>(0x2f6) > 832) {
    p.put<int16_t>(0x2f6, 832);
  }
  int32_t const square{scaled(lift, lift, 12)};
  int32_t const drag{scaled(square, square, 17) + scaled(square, e.get(0x463cc8), 15) + e.get(0x463c70) + e.get(0x463cc4) + e.get(0x463ce0) + e.get(0x481d18)};
  p.put<int16_t>(0x2f4, (-mul(drag, load) >> 12) + force(p.get(0x314), p.get<int16_t>(0x2d6)));
  int32_t coupling{0};
  int32_t side{scaled(p.get<int16_t>(0x2de), rudder, 12)};
  if(old_absolute > 910) {
    int32_t const sign_aoa{aoa > 0 ? p.get<int16_t>(0x2d8) : -p.get<int16_t>(0x2d8)};
    int32_t const amount{std::min(4751, sign_aoa * 2 - 11206)};
    int32_t const cross_roll{scaled(roll, amount, 12)};
    coupling = cross_roll - scaled(amount, side, 16);
    // October's 0x420fe1 halves the roll term during high-angle flight.
    side -= e.motion.flight_model == model::windows_demo ? cross_roll >> 1 : cross_roll * 2;
  }
  int32_t const slip_rate{authority * 17 >> 14};
  int32_t target_slip{scaled(scaled(scaled(side, 1137, 12), qfade, 14), e.get(0x463cb0), 12)};
  int32_t const asymmetry{int{(damage & 0x40) != 0} - int{(damage & 0x80) != 0}};
  if(asymmetry) {
    int32_t const yaw{std::min(1365, divide(shift_left(e.get(0x463c7c), 5), std::min(70, pressure)))};
    target_slip += asymmetry > 0 ? yaw : -yaw;
  }
  target_slip = std::clamp(target_slip, -1365, 1365);
  p.put(0x1f0, std::clamp(target_slip - p.get<int16_t>(0xed), -slip_rate, slip_rate));
  p.put<int16_t>(0xed, p.get<int16_t>(0xed) + p.get(0x1f0));
  int32_t const excess{narrow16(std::abs(int{p.get<int16_t>(0xed)})) - 455};
  if(excess > 0) {
    coupling += p.get<int16_t>(0xed) > 0 ? -excess : excess;
  }
  int32_t roll_authority{pressure > 3999 ? 16384 - ((pressure - 4000) >> 1) : 16384};
  roll_authority = scaled(scaled(roll_authority, e.get(0x463ce4), 14), authority, 14);
  if(old_absolute > 682) {
    int32_t const change{std::min(341, int{narrow16(aoa < 1 ? -(aoa + old_absolute) : aoa - old_absolute)})};
    roll_authority += divide(mul(change, roll_authority), -682);
  }
  p.put<int16_t>(0xf3, p.get<int16_t>(0xf3) + ((-p.get<int16_t>(0xf3) - scaled(roll - coupling, roll_authority, 12) + roll_help) >> 2));
  return touchdown(p, e);
}

int32_t ground(player_state &p, environment &e) {
  int32_t const load{mul(p.get(0x31c), 4)};
  p.put(0x31c, std::max(15, p.get(0x31c)));
  p.put<int16_t>(0xed, 0);
  int32_t const aoa{p.get<int16_t>(0xeb)};
  int32_t const lift{scaled(e.get(0x463cd4), aoa, 12)};
  int16_t const vertical{narrow16(scaled(e.get(0x481d1c) + lift, load, 12) + force(p.get(0x314), p.get<int16_t>(0x2d8)))};
  p.put<int16_t>(0x2f6, vertical);
  int32_t const rolling{p.get(0x91) < 10 ? 614 : 122};
  int32_t brake_input{e.get(0x481d24)};
  bool const belly{e.motion.on_belly(p)};
  if(belly) {
    // The mod replaces the high byte of the original brake input before mass scaling.
    brake_input = (brake_input & ~0xff00) | 0x1800;
  }
  int32_t const brake{scaled(p.get(0x32c), brake_input, 14)};
  int32_t friction{mul(mul(128 - vertical, rolling + brake), 128) >> 19};
  int32_t const thrust{force(p.get(0x314), p.get<int16_t>(0x2d6))};
  if(p.get(0x91) == 0) {
    friction = std::min(friction, thrust);
  }
  int32_t target{-divide(shift_left(friction, 14), p.get(0x32c))};
  p.put(0x1dc, target);
  int32_t const square{scaled(lift, lift, 12)};
  int32_t const drag{scaled(square, square, 17) + scaled(square, e.get(0x463cc8), 15) + e.get(0x463c70) + e.get(0x463cc4) + e.get(0x463ce0) + e.get(0x481d18)};
  p.put<int16_t>(0x2f4, (-mul(drag, load) >> 12) - friction + thrust);
  if(p.get(0x91) == 0 && p.get<int16_t>(0x2f4) == 0) {
    p.put(0x1f4, 0);
  }
  int32_t rate{-9};
  if(divide(0x90000, p.get(0x32c)) + 53 < p.get(0x91)) {
    if(e.get(0x4820e0) & 0x800) {
      target = -scaled(mul(e.get<int16_t>(0x481b70), e.get(0x463ce8)), 4, 14);
    } else {
      int32_t const demand{-mul(scaled(scaled(p.get(0x310), e.get<int16_t>(0x481b70), 13), divide(shift_left(e.get(0x463ccc), 12), 15000), 12), p.get(0x32c))};
      target += divide(shift_left(divide((demand & -16369) >> 4, p.get(0x31c)), 12), e.get(0x463cd4));
    }
    target += divide(mul(e.get(0x463cd0) - e.get(0x481d20), 4096), e.get(0x463cd8));
    p.put(0x1dc, target);
    int32_t const error{std::clamp(aoa - target, -91, 91)};
    rate = p.get(0x1ec) + scaled(scaled(e.get(0x463cd8), error, 12) + scaled(e.get(0x463cb8), p.get(0x1ec), 15), divide(p.get(0x308), 25), 11);
    rate = std::clamp(rate >> 4, -9, 8);
  }
  int32_t const maximum{e.get<int16_t>(0x463b92)};
  if(aoa > maximum) {
    p.put<int16_t>(0xeb, maximum);
    rate = 0;
  } else if(aoa < 1) {
    rate = std::clamp(p.get(0x1dc) - aoa, -6, 5);
  }
  p.put(0x1ec, rate);
  p.put<int16_t>(0xeb, std::clamp(p.get<int16_t>(0xeb) + rate, -136, maximum));
  if(vertical < 129) {
    if(!belly && e.ground_invalid(p)) {
      return e.impact();
    }
    p.put<int16_t>(0x2f6, 128);
  } else {
    auto position{p.vector<int32_t>(0x25)};
    auto precise{p.vector<int32_t>(0x73)};
    for(size_t i{0}; i < 3; ++i) {
      position[i] = shift_left(position[i], 2);
      precise[i] = shift_left(precise[i], 2);
    }
    p.set_vector(0x204, position);
    p.set_vector(0x210, precise);
    p.put(0x1d8, 1);
  }
  p.put<int16_t>(0xf3, 0);
  return 0;
}

int32_t departure(player_state &p, environment &e) {
  int32_t const pressure{p.get(0x30c)};
  int32_t const authority{pressure < 226 ? divide(int64_t{pressure} * 16384, 225) : 16384};
  int32_t aoa{p.get<int16_t>(0xeb)};
  int32_t const absolute{narrow16(std::abs(aoa))};
  int32_t effective{absolute < 1821 ? absolute * 4 : 8192};
  if(aoa < 0) {
    effective = -effective;
  }
  int32_t const old_roll{p.get<int16_t>(0xf3)};
  int32_t const up{p.get<int16_t>(0x2de)};
  int32_t target{scaled((mul(old_roll, old_roll) & -3073) >> 10, scaled(p.get<int16_t>(0x2d8), up, 14), 14) + (-e.get<int16_t>(0x481b70) >> 4)};
  target += aoa < 1 ? -1274 : 1274;
  p.put(0x1dc, target);
  int32_t const rate{scaled((target - aoa) >> 5, authority, 14)};
  p.put(0x1ec, rate);
  p.put<int16_t>(0xeb, aoa + rate);
  aoa = p.get<int16_t>(0xeb);
  p.put<int16_t>(0x2f6, scaled(scaled(up, effective, 14) + e.get(0x481d1c), p.get(0x320), 12) + force(p.get(0x314), p.get<int16_t>(0x2d8)));
  p.put<int16_t>(0x2f4, scaled(scaled(p.get<int16_t>(0x2dc), effective, 14) - e.get(0x463cc4), p.get(0x320), 12) + force(p.get(0x314), p.get<int16_t>(0x2d6)));
  int32_t const roll_absolute{narrow16(std::abs(old_roll))};
  int32_t desired{0};
  if(roll_absolute < 614) {
    desired = (-roll_absolute >> 2) + 153;
  } else if(absolute < 2276) {
    desired = absolute - (absolute < 1821 ? 455 : 910);
  } else {
    desired = absolute - 682;
  }
  desired = std::min(2048, desired);
  int32_t yaw{-mul(divide(e.get<int16_t>(0x481b74), 3), up) >> 14};
  if(aoa > 0 && e.get<int16_t>(0x481b70) < 0) {
    yaw -= scaled(e.get<int16_t>(0x481b70), yaw, 14);
  }
  yaw += scaled(e.get<int16_t>(0x481b72) >> 3, desired, 13) * 3;
  int32_t const asymmetry{int{(e.get(0x4820e0) & 64) != 0} - int{(e.get(0x4820e0) & 128) != 0}};
  if(asymmetry) {
    yaw += (asymmetry > 0 ? -e.get(0x463c7c) : e.get(0x463c7c)) >> 1;
  }
  if(old_roll < 0) {
    desired = -desired;
  }
  if(aoa < 0) {
    yaw = -yaw;
  }
  desired = std::min(2048, desired + yaw);
  p.put(0x1e0, desired >> 2);
  p.put<int16_t>(0xf3, old_roll + ((desired - old_roll) >> 6));
  if(e.get<uint32_t>(0x4643f8) != 0x30314d46) {
    p.put(0x1e0, -int64_t{p.get(0x1e0)});
  }
  if(aoa < 0) {
    p.put(0x1e0, -int64_t{p.get(0x1e0)});
  }
  int32_t const step{authority * 17 >> 14};
  p.put<int16_t>(0xed, p.get<int16_t>(0xed) + std::clamp(p.get(0x1e0) - p.get<int16_t>(0xed), -step, step));
  if(absolute < 1251) {
    p.put(0x1d8, 2);
  }
  e.put<uint16_t>(0x481d3c, e.get<uint16_t>(0x481d3c) | 4);
  e.put(0x481d3e, 16);
  return p.get(0x232) + p.get<int16_t>(0x1fa) < e.get(0x463b84) ? e.impact() : 0;
}

int32_t cobra(player_state &p, environment &e) {
  /// The authored Cobra has three phases and retains its own minimum-speed constraint.
  int32_t const aoa{p.get<int16_t>(0xeb)};
  int32_t const effective{aoa < 1821 ? aoa * 4 : 8192};
  int32_t const phase{e.get(0x462450)};
  if(phase == 0) {
    p.put(0x1d0, p.get(0x1d0) - 1);
    if(p.get(0x1d0) < 1 && !e.get(0x465964) && aoa > 1069) {
      e.put(0x465964, 3);
      p.put(0x1d0, 1);
    }
    if(aoa > 4095) {
      e.put(0x462450, phase + 1);
    }
  } else if(phase == 1) {
    p.put(0x1ec, p.get(0x1ec) - (e.get(0x46244c) >> 2));
    if(p.get(0x1ec) <= -e.get(0x46244c)) {
      e.put(0x462450, phase + 1);
    }
  } else if(phase == 2 && aoa < 455) {
    e.put(0x462450, 0);
    p.put(0x1d8, 1);
    p.put(0x1ec, 0);
  }
  p.put<int16_t>(0xeb, aoa + p.get(0x1ec));
  uint16_t const minimum{integer_sqrt(static_cast<uint32_t>(divide(0x4b00000, p.get(0x304))))};
  if(p.get(0x91) < minimum) {
    p.put(0x1f4, minimum * 16384);
  }
  p.put<int16_t>(0x2f6, scaled(scaled(p.get<int16_t>(0x2de), effective, 14) + e.get(0x481d1c), p.get(0x320), 12) + force(p.get(0x314), p.get<int16_t>(0x2d8)));
  int32_t const drag{scaled(p.get<int16_t>(0x2dc), effective, 14) - e.get(0x463c70) - e.get(0x463cc4) - e.get(0x463ce0) - e.get(0x481d18)};
  p.put<int16_t>(0x2f4, scaled(drag, p.get(0x320), 12) + force(p.get(0x314), p.get<int16_t>(0x2d6)));
  p.put<int16_t>(0xf3, p.get<int16_t>(0xf3) - (p.get<int16_t>(0xf3) >> 4));
  return p.get(0x232) + p.get<int16_t>(0x1fa) < e.get(0x463b84) ? e.impact() : 0;
}

int32_t uncontrolled(player_state &p, environment &e) {
  int32_t const vertical{p.get<int16_t>(0x21e)};
  if(vertical < 15396) {
    if(vertical > -12550) {
      p.put<int16_t>(0x23c, p.get<int16_t>(0x23c) - 307);
    }
  } else {
    p.put<int16_t>(0x23a, p.get<int16_t>(0x23a) + 307);
    p.put<int16_t>(0x23e, p.get<int16_t>(0x23e) + 307);
  }
  auto const b{p.basis(0x23a)};
  basis3i high;
  for(size_t i{0}; i < 3; ++i) {
    for(size_t j{0}; j < 3; ++j) {
      high[i][j] = b[i][j] * 8;
    }
  }
  p.set_basis(0x2a6, high);
  p.put<int16_t>(0xeb, p.get<int16_t>(0xeb) + ((p.get(0x1dc) - p.get<int16_t>(0xeb)) >> 4));
  p.put<int16_t>(0xed, p.get<int16_t>(0xed) + ((p.get(0x1e0) - p.get<int16_t>(0xed)) >> 4));
  return p.get(0x232) + p.get<int16_t>(0x1fa) < e.get(0x463b84) ? e.impact() : 0;
}

} // anonymous namespace

int32_t dynamics(player_state &p, environment &e) {
  switch(p.get(0x1d8)) {
  case 0:
    return ground(p, e);
  case 1:
  case 2:
  case 3:
    return normal_flight(p, e);
  case 4:
    return departure(p, e);
  case 5:
    return cobra(p, e);
  case 6:
    return uncontrolled(p, e);
  default:
    throw format_error{"unknown flight regime"};
  }
}

} // namespace flanker::flight::detail
