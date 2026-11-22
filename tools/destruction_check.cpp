#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/destruction.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::vector3i;
using flanker::vector3s;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized destruction fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated destruction fixture"};
  }
  return b;
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_destruction_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'D', 'S', 'T', '1'}) {
      throw format_error{"not a DST1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const task{r.read<uint32_t>()};
      auto const case_number{r.read<uint32_t>()};
      auto const spawn_count{r.read<uint32_t>()};
      if(spawn_count > 1024) {
        throw format_error{"too many destruction spawns"};
      }
      std::vector<uint32_t> spawned;
      for(uint32_t j{0}; j < spawn_count; ++j) {
        spawned.push_back(r.read<uint32_t>());
      }
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many destruction blocks"};
      }
      flanker::simulation::detail::world_state e{image};
      e.blocks.clear();
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const n{r.read<uint32_t>()};
        auto const raw{r.take(n)};
        e.blocks.emplace(p, bytes{raw.begin(), raw.end()});
      }
      r.done();
      flanker::simulation::detail::destruction_system destruction{e};
      std::vector<std::array<uint32_t, 12>> events;
      size_t spawn{0};
      auto const record{[&](std::initializer_list<int64_t> values){
        if(values.size() > 12) {
          throw format_error{"oversized destruction event"};
        }
        std::array<uint32_t, 12> event{};
        size_t j{0};
        for(auto v : values) {
          event[j++] = static_cast<uint32_t>(v);
        }
        events.push_back(event);
      }};
      destruction.effect = [&](flanker::simulation::detail::effect_request const &v){
        if(v.motion == flanker::simulation::detail::effect_motion::stationary) {
          record({0, v.model, v.position[0], v.position[1], v.position[2], v.duration, v.scale});
        } else {
          record({1, v.model, v.position[0], v.position[1], v.position[2], v.velocity[0], v.velocity[1], v.velocity[2], v.duration, v.drag, v.scale});
        }
        return spawned.at(spawn++);
      };
      destruction.blast = [&](vector3i const &p, int16_t radius, int32_t mode){record({2, p[0], p[1], p[2], radius, mode});};
      destruction.attached_blast = [&](uint32_t actor, int16_t radius){record({3, actor, radius});};
      destruction.trail = [&](uint32_t actor, uint8_t colour, uint8_t width, int32_t extent, uint8_t flags){record({4, actor, colour, width, extent, flags});};
      destruction.offset_trail = [&](uint32_t actor, vector3s const &offset, uint8_t colour, uint8_t width, int32_t extent, uint8_t flags){record({5, actor, offset[0], offset[1], offset[2], colour, width, extent, flags});};
      destruction.explosion = [&](uint32_t actor, uint32_t definition){record({6, actor, definition});};
      destruction.detach = [&](uint32_t actor){record({7, actor});};
      destruction.update = [&](uint32_t actor){record({8, actor});};
      destruction.remove = [&](uint32_t actor){record({9, actor});};
      e.log = [&](uint32_t code, uint32_t actor, uint32_t source){record({10, code, actor, source});};
      destruction.random = [&](uint16_t bound){
        record({11, bound});
        return static_cast<int32_t>((case_number * 37) % std::max(uint32_t{1}, uint32_t{bound}));
      };
      auto const result{op == 0 ? destruction.scenery_step(task) : destruction.aircraft_step(task)};
      if(spawn != spawned.size()) {
        throw format_error{"destruction spawn count differs"};
      }
      bytes actual;
      for(auto const &[p, raw] : e.blocks) {
        actual.insert(actual.end(), raw.begin(), raw.end());
      }
      auto const append{[&](uint32_t value){
        for(size_t j{0}; j < 4; ++j) {
          actual.push_back(static_cast<uint8_t>(value >> (j * 8)));
        }
      }};
      append(static_cast<uint32_t>(result));
      append(static_cast<uint32_t>(events.size()));
      for(auto const &event : events) {
        for(auto v : event) {
          append(v);
        }
      }
      append(static_cast<uint32_t>(destruction.persisted.size()));
      for(auto const &raw : destruction.persisted) {
        actual.insert(actual.end(), raw.begin(), raw.end());
      }
      if(actual != expected) {
        size_t at{0};
        while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
          ++at;
        }
        std::cerr << "destruction case " << count << " op " << op << " differs at " << at;
        size_t base{0};
        for(auto const &[p, raw] : e.blocks) {
          if(at >= base && at < base + raw.size()) {
            std::cerr << " address 0x" << std::hex << (p + at - base) << std::dec;
          }
          base += raw.size();
        }
        std::cerr << '\n';
        for(size_t j{at}; j < std::min(at + 16, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " destruction phases matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
