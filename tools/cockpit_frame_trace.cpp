#include <cstdlib>
#include <fstream>
#include <iostream>
#include "render/cockpit.h"
#include "simulation/detail/mission_runtime_state.h"

namespace flanker::simulation {
struct mission_probe {
  static auto &state(mission_runtime &run) {
    return *run.state;
  }
};
}

namespace {
void word(std::ostream &out, uint32_t v) {
  for(int j{0}; j < 4; ++j) {
    out.put(static_cast<char>(v >> (j * 8)));
  }
}
void blob(std::ostream &out, std::span<uint8_t const> data) {
  out.write(reinterpret_cast<char const *>(data.data()), static_cast<std::streamsize>(data.size()));
}
}
int main(int argc, char **argv) {
  using flanker::basis3s;
  using flanker::binary_view;
  using flanker::camera_transform;
  using flanker::cockpit_renderer;
  using flanker::decode_mission;
  using flanker::format_error;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::narrow16;
  using flanker::narrow32;
  using flanker::normalise14;
  using flanker::read_file;
  using flanker::rotate;
  using flanker::set_projection;
  using flanker::vector3i;
  using flanker::vector3s;
  using flanker::view_context;
  using flanker::world_renderer;
  try {
    if(argc < 9 || argc > 11) {
      throw std::invalid_argument{"usage: flanker_cockpit_frame_trace ASSETS MISSION OUTPUT TICKS MODE HEAD_X HEAD_Y BRIGHTNESS [FLAGS: world=1 mirrors=2 seeker=4 target-TV=8] [FRAMES]"};
    }
    game_data const data{argv[1]};
    flanker::simulation::mission_runtime run{data, decode_mission(read_file(argv[2]))};
    int const ticks{std::stoi(argv[4])};
    int const mode{std::stoi(argv[5])};
    int const x{std::stoi(argv[6])};
    int const y{std::stoi(argv[7])};
    int const brightness{std::stoi(argv[8])};
    unsigned const flags{argc > 9 ? static_cast<unsigned>(std::stoul(argv[9])) : 0};
    int const frames{argc > 10 ? std::stoi(argv[10]) : 1};
    if(frames < 1 || frames > 1000 || flags > 15 || ticks < 0 || ticks > 10000 || mode < 0 || mode > 5 || std::abs(x) > 4 || y < -2 || y > 5 || brightness < 8192 || brightness > 16384) {
      throw std::invalid_argument{"invalid capture inputs"};
    }
    for(int i{0}; i < ticks * 8; ++i) {
      run.step();
    }
    run.take_events();
    auto &e{run.presentation_state()};
    e.put(0x481d2c, mode);
    e.put<uint8_t>(0x4645d0, flags & 2 ? 3 : 0);
    for(int i{0}; i < std::abs(x); ++i) {
      run.key(x > 0 ? 0x4d : 0x4b);
    }
    for(int i{0}; i < std::abs(y); ++i) {
      run.key(y > 0 ? 0x48 : 0x50);
    }
    run.prepare_frame();
    run.prepare_cockpit();
    auto const p{run.telemetry()};
    if(flags & 12) {
      e.put(0x481d2c, 3);
      e.put<uint16_t>(0x481b80, flags & 8 ? 16 : 0);
      e.put<int8_t>(0x481c55, 3);
      e.put<int8_t>(0x481c54, 0);
      vector3i const target{p.position[0] + p.basis[0][0] * 8, 0, p.position[2] + p.basis[0][2] * 8};
      e.set_vector(0x481c42, target);
      e.set_vector(0x481c20, target);
      e.put<int16_t>(0x481c1e, 1);
      e.put<int16_t>(0x481c1c, ticks % 3);
      e.put(0x481c38, 1);
      e.set_vector(0x481be2, normalise14(vector3s{p.basis[0][0], -8000, p.basis[0][2]}).first);
    }
    int const hx{e.get<int16_t>(0x4631a0)};
    int const hy{e.get<int16_t>(0x4631a4)};
    cockpit_renderer cockpit{data};
    cockpit.brightness(brightness);
    world_renderer world{data};
    for(int frame_index{0}; frame_index < frames; ++frame_index) {
      std::string const path{frames == 1 ? argv[3] : std::string{argv[3]} + "." + std::to_string(frame_index)};
      std::ofstream out{path, std::ios::binary};
      out.write("CPF3", 4);
      word(out, static_cast<uint32_t>(brightness));
      word(out, flags);
      word(out, static_cast<uint32_t>(e.blocks.size()));
      for(auto const &[a, b] : e.blocks) {
        word(out, a);
        word(out, static_cast<uint32_t>(b.size()));
        blob(out, b);
      }
      auto const &cells{flanker::simulation::mission_probe::state(run).scenery.cells};
      word(out, static_cast<uint32_t>(cells.size()));
      for(auto const &[cell, address] : cells) {
        word(out, cell[0]);
        word(out, cell[1]);
        word(out, address);
      }
      framebuffer frame;
      frame.clear(8);
      view_context view;
      set_projection(view, {640, 480}, {10000, 7500, 17320});
      vector3s const light{0, 12000, -10000};
      auto scene{run.scene()};
      if(flags & 1) {
        auto const aircraft{e.basis(0x481d81)};
        basis3s basis{aircraft[2], {}, aircraft[0]};
        for(size_t j{0}; j < 3; ++j) {
          basis[1][j] = narrow16(-aircraft[1][j]);
        }
        auto position{e.vector<int32_t>(0x481d93)};
        auto const eye{data.image.read(0x4638b0, 6)};
        for(size_t k{0}; k < 3; ++k) {
          int64_t sum{0};
          for(size_t j{0}; j < 3; ++j) {
            sum += aircraft[j][k] * binary_view{eye}.read<int16_t>(j * 2);
          }
          position[k] += narrow16(narrow32(sum) >> 14);
        }
        rotate(basis, 1, e.get<int16_t>(0x4631a8), data.trigonometry);
        rotate(basis, 0, e.get<int16_t>(0x4631ac), data.trigonometry);
        auto const camera{camera_transform(view, position, basis, light)};
        for(uint32_t i{0}; i < world.parameters.size(); ++i) {
          world.parameters[i] = e.get<int16_t>(0x462c88 + i * 2);
        }
        world.draw(view, camera, frame, true, {}, {}, &scene, 0x481d50);
      }
      cockpit.draw(frame, p, e.get(0x462b70), hx, hy, &e, flags ? &scene : nullptr, view, light);
      blob(out, frame.pixels);
      word(out, e.get<uint32_t>(0x462d04));
      if(!out) {
        throw format_error{"cannot write cockpit frame trace"};
      }
    }
    std::cout << frames << " frame(s), cockpit mode " << mode << ", head " << hx << ',' << hy << ", " << 640 * 480 << " indexed pixels\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
