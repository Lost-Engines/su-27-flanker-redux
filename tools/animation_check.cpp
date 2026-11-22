#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "io/state_record.h"
#include "render/animation.h"
#include "render/instruments/state.h"

namespace {
using flanker::aircraft_appearance;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::effect_pose;
using flanker::format_error;
using flanker::game_data;
using flanker::model_animation;
using flanker::model_transform;
using flanker::mount_pose;
using flanker::narrow16;
using flanker::player_appearance;
using flanker::read_file;
using flanker::shape_pose;
using flanker::slew_mount;
using flanker::state_record;
model_transform read_transform(state_record const &s, size_t offset) {
  model_transform t;
  for(auto &c : t.basis) {
    for(auto &v : c) {
      v = s.get<int16_t>(offset);
      offset += 2;
    }
  }
  for(auto &v : t.position) {
    v = s.get(offset);
    offset += 4;
  }
  return t;
}
void write_transform(state_record &s, size_t offset, model_transform const &t) {
  for(auto const &c : t.basis) {
    for(auto v : c) {
      s.put<int16_t>(offset, v);
      offset += 2;
    }
  }
  for(auto v : t.position) {
    s.put(offset, v);
    offset += 4;
  }
}
shape_pose read_pose(state_record const &s) {
  shape_pose p;
  p.transform = read_transform(s, 10);
  p.count = s.get<int16_t>(40);
  for(size_t i{0}; i < std::min(p.parameters.size(), (s.data.size() - 42) / 2); ++i) {
    p.parameters[i] = s.get<int16_t>(42 + i * 2);
  }
  return p;
}
void write_pose(state_record &s, shape_pose const &p) {
  write_transform(s, 10, p.transform);
  s.put<int16_t>(40, p.count);
  for(size_t i{0}; i < std::min(p.parameters.size(), (s.data.size() - 42) / 2); ++i) {
    s.put<int16_t>(42 + i * 2, p.parameters[i]);
  }
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_animation_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    model_animation const animation{data};
    auto const file{read_file(argv[2], 512U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "APM1") {
      throw format_error{"not an APM1 file"};
    }
    std::array<size_t, 5> counts{};
    while(r.remaining()) {
      auto const kind{r.read<uint32_t>()};
      auto const size{r.read<uint32_t>()};
      auto const expected_size{r.read<uint32_t>()};
      auto const raw{r.take(size)};
      binary_reader input{binary_view{raw}};
      auto const expected{r.take(expected_size)};
      bytes actual;
      if(kind <= 2) {
        auto const actor_address{input.read<uint32_t>()};
        auto const pose_address{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        flanker::instruments::state e{data.image};
        e.blocks.clear();
        if(n > 64) {
          throw format_error{"too many animation blocks"};
        }
        for(size_t i{0}; i < n; ++i) {
          auto const address{input.read<uint32_t>()};
          auto const length{input.read<uint32_t>()};
          auto const b{input.take(length)};
          e.blocks.emplace(address, bytes{b.begin(), b.end()});
        }
        state_record a{e.blocks.at(actor_address)};
        state_record s{e.blocks.at(pose_address)};
        aircraft_appearance appearance;
        auto pose{read_pose(s)};
        appearance.flags = a.get<uint16_t>(0xf9);
        appearance.side = a.get<uint8_t>(0x12);
        appearance.exhaust = a.get<uint8_t>(0xea);
        appearance.actuators = {a.get<uint16_t>(0x107), a.get<uint16_t>(0x109), a.get(0x10b), {}};
        for(size_t i{0}; i < 7; ++i) {
          appearance.actuators.values[i] = a.get<int16_t>(0x10f + i * 2);
        }
        appearance.speed = a.get(0x91);
        appearance.alpha = a.get<int16_t>(0xeb);
        appearance.beta = a.get<int16_t>(0xed);
        appearance.mach = a.get<int16_t>(0xf1);
        for(size_t i{0}; i < 3; ++i) {
          appearance.angular_rates[i] = a.get<int16_t>(0xf3 + i * 2);
        }
        appearance.damaged = (a.get<uint8_t>(0x17c) & 128) != 0;
        appearance.airborne = a.get(0x1d8) != 0;
        auto const count{e.get<int16_t>(a.get<uint32_t>(0x125))};
        for(int j{1}; j < count; ++j) {
          auto const weapon{a.get<uint32_t>(0x12b + static_cast<size_t>(j) * 6)};
          appearance.stores.push_back(weapon ? narrow16(e.get(weapon + 35)) : 0);
        }
        if(kind == 0) {
          animation.common(appearance, pose);
        } else if(kind == 1) {
          animation.ai(appearance, pose, e.get(0x462b70));
        } else {
          player_appearance controls;
          controls.damaged = (e.get(0x463820) & 32768) != 0;
          controls.controls = {e.get<int16_t>(0x481b72), e.get<int16_t>(0x481b70), e.get<int16_t>(0x481b74)};
          controls.nozzle = e.get(0x463824);
          controls.rpm = e.get(0x463c84);
          controls.indicated_alpha = e.get<int16_t>(0x481e3b);
          auto const pointer{e.get<uint32_t>(0x4645c8)};
          model_transform cache;
          if(pointer) {
            cache = read_transform(state_record{e.blocks.at(pointer)}, 0);
            controls.cache = &cache;
            controls.cache_valid = e.get(0x4645cc) != 0;
          }
          animation.player(appearance, pose, controls);
          if(pointer) {
            state_record c{e.blocks.at(pointer)};
            write_transform(c, 0, cache);
            e.put(0x4645cc, controls.cache_valid);
          }
        }
        a.put<uint16_t>(0xf9, appearance.flags);
        a.put<uint16_t>(0x107, appearance.actuators.desired);
        a.put<uint16_t>(0x109, appearance.actuators.changing);
        a.put(0x10b, appearance.actuators.tick);
        for(size_t i{0}; i < 7; ++i) {
          a.put<int16_t>(0x10f + i * 2, appearance.actuators.values[i]);
        }
        write_pose(s, pose);
        for(auto const &[address, b] : e.blocks) {
          actual.insert(actual.end(), b.begin(), b.end());
        }
      } else if(kind == 3) {
        actual.assign(raw.begin(), raw.end());
        input.take(raw.size());
        state_record a{std::span{actual}.first(194)};
        state_record s{std::span{actual}.subspan(194)};
        auto pose{read_pose(s)};
        effect_pose(pose, a.get<int16_t>(0xa6), a.get(0xae) ? std::optional{a.get<int16_t>(0xae)} : std::nullopt);
        write_pose(s, pose);
      } else if(kind == 4) {
        auto const b{input.take(306)};
        actual.assign(b.begin(), b.end());
        state_record m{std::span{actual}.first(8)};
        state_record s{std::span{actual}.subspan(8)};
        mount_pose mount{m.get<uint16_t>(0), m.get<int16_t>(2), m.get<int16_t>(4), m.get<int16_t>(6)};
        auto pose{read_pose(s)};
        auto const tick{input.read<int32_t>()};
        auto const yaw{input.read<int16_t>()};
        auto const pitch{input.read<int16_t>()};
        auto const target{input.read<uint32_t>()};
        slew_mount(mount, pose, tick, yaw, pitch, target != 0);
        m.put<uint16_t>(0, mount.flags);
        m.put<int16_t>(2, mount.yaw);
        m.put<int16_t>(4, mount.pitch);
        m.put<int16_t>(6, mount.tick);
        write_pose(s, pose);
      } else {
        throw format_error{"unknown animation operation"};
      }
      input.done();
      if(!std::ranges::equal(actual, expected)) {
        size_t i{0};
        while(i < actual.size() && i < expected.size() && actual[i] == expected[i]) {
          ++i;
        }
        std::cerr << "animation kind " << kind << " case " << counts.at(kind) << " differs at " << i << " (" << actual.size() << '/' << expected.size() << ")\n";
        for(size_t j{i}; j < std::min(i + 12, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++counts.at(kind);
    }
    for(size_t i{0}; i < counts.size(); ++i) {
      std::cout << "kind " << i << ": " << counts[i] << " matched\n";
    }
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
