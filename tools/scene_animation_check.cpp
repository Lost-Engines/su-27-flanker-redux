#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "render/actor_animation.h"

int main(int argc, char **argv) {
  using flanker::actor_animation;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  using flanker::shape_pose;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_scene_animation_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    auto const file{read_file(argv[2], 512U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "SAP1") {
      throw format_error{"not a SAP1 fixture"};
    }
    size_t cases{0};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()};
      auto const expected_size{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}};
      auto const expected{r.take(expected_size)};
      auto const a{input.read<uint32_t>()};
      auto const p{input.read<uint32_t>()};
      auto const n{input.read<uint32_t>()};
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      for(uint32_t i{0}; i < n; ++i) {
        auto const address{input.read<uint32_t>()};
        auto const length{input.read<uint32_t>()};
        auto const b{input.take(length)};
        e.blocks.emplace(address, bytes{b.begin(), b.end()});
      }
      input.done();
      shape_pose pose;
      pose.transform.basis = e.basis(p + 10);
      pose.transform.position = e.vector<int32_t>(p + 28);
      pose.count = e.get<int16_t>(p + 40);
      for(uint32_t j{0}; j < 128; ++j) {
        pose.parameters[j] = e.get<int16_t>(p + 42 + j * 2);
      }
      actor_animation{data, e}.write(a, pose);
      e.set_basis(p + 10, pose.transform.basis);
      e.set_vector(p + 28, pose.transform.position);
      e.put<int16_t>(p + 40, pose.count);
      for(uint32_t j{0}; j < 128; ++j) {
        e.put<int16_t>(p + 42 + j * 2, pose.parameters[j]);
      }
      size_t offset{0};
      for(auto const &[address, b] : e.blocks) {
        for(size_t j{0}; j < b.size(); ++j, ++offset) {
          if(offset >= expected.size() || b[j] != expected[offset]) {
            std::cerr << "case " << cases << " differs at 0x" << std::hex << address + j << std::dec << " actual " << int{b[j]} << " expected " << (offset < expected.size() ? int{expected[offset]} : -1) << '\n';
            return EXIT_FAILURE;
          }
        }
      }
      if(offset != expected.size()) {
        throw format_error{"unexpected animation record length"};
      }
      ++cases;
    }
    std::cout << cases << " complete actor animation states matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
