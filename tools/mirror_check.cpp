#include <cstdlib>
#include <iostream>
#include "render/mirrors.h"

int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::mirror_geometry;
  using flanker::model_transform;
  using flanker::read_file;
  using flanker::vector3s;
  using flanker::view_context;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_mirror_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    auto const file{read_file(argv[2], 1024U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "MIR1") {
      throw format_error{"not MIR1 fixtures"};
    }
    size_t cases{0};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()};
      auto const after_size{r.read<uint32_t>()};
      binary_reader in{binary_view{r.take(size)}};
      binary_reader expected{binary_view{r.take(after_size)}};
      auto const raw{in.take(in.read<uint32_t>())};
      std::array<int, 2> aspect;
      for(auto &v : aspect) {
        v = in.read<int16_t>();
      }
      mirror_geometry mirror{raw, data.trigonometry, aspect};
      model_transform aircraft;
      for(auto &col : aircraft.basis) {
        for(auto &v : col) {
          v = in.read<int16_t>();
        }
      }
      for(auto &v : aircraft.position) {
        v = in.read<int32_t>();
      }
      view_context view;
      view.flags = in.read<uint16_t>();
      view.detail_shift = in.read<int16_t>();
      view.ambient = in.read<int16_t>();
      view.diffuse = in.read<int16_t>();
      vector3s light;
      for(auto &v : light) {
        v = in.read<int16_t>();
      }
      std::array<int, 2> origin;
      std::array<int, 4> clip;
      for(auto &v : origin) {
        v = in.read<int32_t>();
      }
      for(auto &v : clip) {
        v = in.read<int32_t>();
      }
      framebuffer source{mirror.stride, mirror.height};
      auto const pixels{in.take(in.read<uint32_t>())};
      source.pixels.assign(pixels.begin(), pixels.end());
      framebuffer target;
      auto const background{in.take(target.pixels.size())};
      target.pixels.assign(background.begin(), background.end());
      in.done();
      auto const camera{mirror.camera(aircraft, view, light)};
      bytes state;
      auto const put{[&]<typename T>(T value){
        for(size_t j{0}; j < sizeof(T); ++j) {
          state.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (j * 8)));
        }
      }};
      for(auto v : view.scales) {
        put(v);
      }
      for(auto v : view.centre) {
        put(v);
      }
      for(auto const &col : view.camera_basis) {
        for(auto v : col) {
          put(v);
        }
      }
      for(auto v : view.camera_position) {
        put(v);
      }
      for(auto const &col : camera.basis) {
        for(auto v : col) {
          put(v);
        }
      }
      for(auto v : camera.position) {
        put(v);
      }
      auto const wanted{expected.take(state.size())};
      if(!std::ranges::equal(state, wanted)) {
        std::cerr << "mirror camera mismatch in case " << cases << '\n';
        return EXIT_FAILURE;
      }
      mirror.blit(target, source, origin, clip);
      auto const output{expected.take(target.pixels.size())};
      if(!std::ranges::equal(target.pixels, output)) {
        std::cerr << "mirror mask mismatch in case " << cases << '\n';
        return EXIT_FAILURE;
      }
      expected.done();
      ++cases;
    }
    std::cout << cases << " mirror projections, reflected poses and complete masked framebuffers matched\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
