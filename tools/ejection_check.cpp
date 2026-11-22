#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/ejection.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::vector3i;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized ejection fixture"};
  }
  bytes out(n);
  stream.read(reinterpret_cast<char *>(out.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated ejection fixture"};
  }
  return out;
}
void append(bytes &out, uint32_t value) {
  for(size_t j{0}; j < 4; ++j) {
    out.push_back(static_cast<uint8_t>(value >> (j * 8)));
  }
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_ejection_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::simulation::detail::world_state e{data.image};
    angle_table angles;
    for(uint32_t j{0}; j < angles.size(); ++j) {
      angles[j] = e.get<uint16_t>(0x462658 + j * 2);
    }
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'E', 'J', 'C', '1'}) {
      throw format_error{"not an EJC1 fixture"};
    }
    size_t count{0};
    size_t retained{0};
    std::map<uint32_t, bytes> previous;
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 8)};
      auto const before{read(stream, binary_view{header}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{header}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const actor{r.read<uint32_t>()};
      auto const parent{r.read<uint32_t>()};
      auto const state{r.read<uint32_t>()};
      auto const model{r.read<int32_t>()};
      vector3i offset;
      for(auto &v : offset) {
        v = r.read<int32_t>();
      }
      auto const keep{r.read<uint32_t>()};
      auto const n{r.read<uint32_t>()};
      if(n > 1024) {
        throw format_error{"too many ejection fixture blocks"};
      }
      std::map<uint32_t, bytes> incoming;
      for(uint32_t j{0}; j < n; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const length{r.read<uint32_t>()};
        auto const raw{r.take(length)};
        incoming.emplace(p, bytes{raw.begin(), raw.end()});
      }
      r.done();
      if(keep) {
        if(previous.empty()) {
          throw format_error{"ejection continuation has no predecessor"};
        }
        for(auto const &[p, b] : incoming) {
          if(!previous.contains(p) || previous.at(p).size() != b.size() || !e.blocks.contains(p) || e.blocks.at(p).size() != b.size()) {
            throw format_error{"ejection continuation layout changed"};
          }
          for(size_t j{0}; j < b.size(); ++j) {
            if(b[j] != previous.at(p)[j]) {
              e.blocks.at(p)[j] = b[j];
            }
          }
        }
        ++retained;
      } else {
        e.blocks = incoming;
      }
      std::vector<std::array<uint32_t, 4>> events;
      auto const record{[&](std::initializer_list<int64_t> values){
        std::array<uint32_t, 4> v{};
        size_t j{0};
        for(auto x : values) {
          v[j++] = static_cast<uint32_t>(x);
        }
        events.push_back(v);
      }};
      e.allocate = [&](size_t size){
        record({0, static_cast<int64_t>(size)});
        if(size != e.blocks.at(actor).size()) {
          throw format_error{"unexpected ejection allocation"};
        }
        return actor;
      };
      flanker::simulation::detail::ejection_system system{e, data.trigonometry, angles};
      system.register_actor = [&](uint32_t p){record({1, p});};
      system.reset_camera = [&](uint32_t p, bool force){record({2, p, force});};
      flanker::simulation::detail::ejection_actor effect{e, actor, data.trigonometry, angles};
      effect.eject = [&](uint32_t p, int32_t mode){record({3, p, mode});};
      uint32_t result{0};
      switch(op) {
      case 0:
        effect.initialise(parent, offset, model);
        result = actor;
        break;
      case 1:
        result = static_cast<uint32_t>(effect.tick());
        break;
      case 2:
        effect.render_state(state);
        break;
      case 3:
        system.eject(parent, model);
        break;
      case 4:
        system.detach_brake_chute(parent);
        break;
      case 5:
      case 6:
        result = static_cast<uint32_t>(effect.tick());
        if(!result) {
          for(int j{0}; j < (op == 5 ? 8 : 1); ++j) {
            flanker::simulation::detail::move_actor(e, actor, op == 5);
          }
        }
        break;
      default:
        throw format_error{"unknown ejection operation"};
      }
      bytes actual;
      for(auto const &[p, b] : e.blocks) {
        actual.insert(actual.end(), b.begin(), b.end());
      }
      append(actual, result);
      append(actual, static_cast<uint32_t>(events.size()));
      for(auto const &ev : events) {
        for(auto x : ev) {
          append(actual, x);
        }
      }
      if(actual != expected) {
        size_t at{0};
        while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
          ++at;
        }
        std::cerr << "ejection case " << count << " op " << op << " differs at " << at;
        size_t base{0};
        for(auto const &[p, b] : e.blocks) {
          if(at >= base && at < base + b.size()) {
            std::cerr << " address 0x" << std::hex << (p + at - base) << std::dec;
          }
          base += b.size();
        }
        std::cerr << '\n';
        for(size_t j{at}; j < std::min(at + 16, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      previous.clear();
      binary_reader native{binary_view{expected}};
      for(auto const &[p, b] : incoming) {
        auto const v{native.take(b.size())};
        previous.emplace(p, bytes{v.begin(), v.end()});
      }
      ++count;
    }
    std::cout << count << " ejection operations matched; " << retained << " retained from the C++ state\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
