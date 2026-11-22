#include <cstdlib>
#include <iostream>
#include "render/detail/special_views.h"
#include "render/detail/tactical_map.h"
#include "resources/game_data.h"

int main(int argc, char **argv) {
  using flanker::address_space;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_special_view_check ASSETS FIXTURE"};
    }
    game_data data{argv[1]};
    auto const bytes{read_file(argv[2])};
    binary_reader input{binary_view{bytes}};
    auto const magic{input.take(4)};
    if(std::string{magic.begin(), magic.end()} != "SCV1") {
      throw format_error{"invalid view fixture"};
    }
    size_t count{0};
    while(input.remaining()) {
      auto const n{input.read<uint32_t>()};
      auto const m{input.read<uint32_t>()};
      binary_reader before{binary_view{input.take(n)}};
      binary_reader after{binary_view{input.take(m)}};
      auto const kind{before.read<uint32_t>()};
      auto const blocks{before.read<uint32_t>()};
      address_space state{data.image};
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{before.read<uint32_t>()};
        auto const size{before.read<uint32_t>()};
        auto const b{before.take(size)};
        state.blocks.emplace(p, flanker::bytes{b.begin(), b.end()});
      }
      before.done();
      auto const controller{kind < 2 ? flanker::detail::launch_clock_controller : flanker::detail::tactical_map_state::controller};
      switch(kind) {
      case 0:
      case 2:
        flanker::detail::enter_special_view(state, controller);
        break;
      case 1:
      case 3:
        flanker::detail::leave_special_view(state, controller);
        break;
      case 4:
        flanker::detail::repeat_special_view(state, controller);
        break;
      default:
        throw format_error{"unknown view operation"};
      }
      // Fixture fields are written in this order, independently of map sorting.
      for(auto const p : {0x462ba0U, 0x462da0U, 0x47baacU, 0x4654f8U, 0x48236eU, 0x482860U, 0x4cfe4bU, 0x51aee4U}) {
        auto const &b{state.blocks.at(p)};
        if(!std::ranges::equal(b, after.take(b.size()))) {
          throw format_error{"native view state differs at case " + std::to_string(count)};
        }
      }
      after.done();
      ++count;
    }
    std::cout << count << " native map/launch-clock transitions matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
