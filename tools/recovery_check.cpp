#include <cstdlib>
#include <iostream>
#include "simulation/detail/mission_spawn.h"
#include "simulation/detail/task_queue.h"

int main(int argc,char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;

  using flanker::simulation::detail::mission_spawner;
  using flanker::simulation::detail::task_queue;
  using flanker::simulation::detail::world_state;
  try {
    if(argc != 3) { throw std::invalid_argument{"usage: flanker_recovery_check ASSETS FIXTURE"}; }
    game_data data{argv[1]}; flanker::simulation::weapon_catalogue weapons{data.image}; auto const input{read_file(argv[2])}; binary_reader r{binary_view{input}};
    auto const magic{r.take(4)}; if(std::string{magic.begin(),magic.end()} != "RCV1") { throw format_error{"not an RCV1 fixture"}; }
    size_t count{0};
    while(r.remaining()) {
      auto const actor{r.read<uint32_t>()}; std::array<uint32_t,3> allocations; for(auto &p : allocations) { p = r.read<uint32_t>(); }
      world_state e{data.image}; e.blocks.clear();
      for(auto n{r.read<uint32_t>()}; n; --n) { auto const p{r.read<uint32_t>()}; auto const raw{r.take(r.read<uint32_t>())}; e.blocks.emplace(p,bytes{raw.begin(),raw.end()}); }
      size_t allocated{0}; e.allocate = [&](size_t size){ auto const p{allocations.at(allocated++)}; if(size > e.blocks.at(p).size()) { throw format_error{"recovery allocation size differs"}; } return p; };
      task_queue queue{e}; mission_spawner spawner{e,data,weapons}; std::vector<uint8_t> sides;
      spawner.register_side = [&](uint8_t side){ sides.push_back(side); }; spawner.schedule = [&](uint32_t t,uint32_t delay){ queue.schedule(t,delay); };
      spawner.recover(actor);
      if(allocated != allocations.size()) { throw format_error{"recovery allocation count differs"}; }
      for(auto n{r.read<uint32_t>()}; n; --n) {
        auto const p{r.read<uint32_t>()}; auto const expected{r.take(r.read<uint32_t>())}; auto const actual{e.read_bytes(p,expected.size())};
        if(!std::ranges::equal(actual,expected)) { size_t j{0}; while(j < actual.size() && actual[j] == expected[j]) { ++j; } std::cerr << "recovery case " << count << " at " << std::hex << p + j << std::dec << '\n'; return EXIT_FAILURE; }
      }
      world_state e{data.image};
      e.blocks.clear();
      for(auto n{r.read<uint32_t>()}; n; --n) {
        auto const p{r.read<uint32_t>()};
        auto const raw{r.take(r.read<uint32_t>())};
        e.blocks.emplace(p, bytes{raw.begin(), raw.end()});
      }
      size_t allocated{0};
      e.allocate = [&](size_t size){
        auto const p{allocations.at(allocated++)};
        if(size > e.blocks.at(p).size()) {
          throw format_error{"recovery allocation size differs"};
        }
        return p;
      };
      task_queue queue{e};
      mission_spawner spawner{e, data, weapons};
      std::vector<uint8_t> sides;
      spawner.register_side = [&](uint8_t side){sides.push_back(side);};
      spawner.schedule = [&](uint32_t t, uint32_t delay){queue.schedule(t, delay);};
      spawner.recover(actor);
      if(allocated != allocations.size()) {
        throw format_error{"recovery allocation count differs"};
      }
      for(auto n{r.read<uint32_t>()}; n; --n) {
        auto const p{r.read<uint32_t>()};
        auto const expected{r.take(r.read<uint32_t>())};
        auto const actual{e.read_bytes(p, expected.size())};
        if(!std::ranges::equal(actual, expected)) {
          size_t j{0};
          while(j < actual.size() && actual[j] == expected[j]) {
            ++j;
          }
          std::cerr << "recovery case " << count << " at " << std::hex << p + j << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      auto const expected{r.take(r.read<uint32_t>())};
      if(!std::ranges::equal(sides, expected)) {
        throw format_error{"recovery side registration differs"};
      }
      ++count;
    }
    std::cout << count << " original aircraft recovery operations matched\n";
  } catch(std::exception const &error) { std::cerr << error.what() << '\n'; return EXIT_FAILURE; }
}
