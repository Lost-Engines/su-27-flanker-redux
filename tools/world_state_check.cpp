#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "math/fixed.h"
#include "simulation/detail/world_state.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::narrow16;
struct writer {
  bytes data;
  template<typename type> void put(type value) {
    for(size_t i{0}; i < sizeof(type); ++i) { data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8))); }
  }
};
bytes read(std::ifstream &stream, size_t count) {
  if(count > 16U * 1024U * 1024U) { throw format_error{"world fixture record too large"}; }
  bytes b(count); stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(count));
  if(!stream) { throw format_error{"truncated world fixture"}; } return b;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_world_state_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    auto const magic{read(stream, 4)};
    if(std::string{magic.begin(), magic.end()} != "WST1") {
      throw format_error{"not a WST1 file"};
    }
    std::array<size_t, 7> counts{};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 12)}; binary_view h{header}; auto const kind{h.read<uint32_t>(0)};
      auto const before{read(stream, h.read<uint32_t>(4))}, expected{read(stream, h.read<uint32_t>(8))}; binary_reader input{binary_view{before}};
      auto const pointer{input.read<uint32_t>()}, argument{input.read<uint32_t>()}, node_count{input.read<uint32_t>()}; auto allocated{input.read<uint32_t>()};
      if(node_count > 4096) { throw format_error{"too many fixture allocation nodes"}; }
      std::vector<uint32_t> nodes(node_count); for(auto &p : nodes) { p = input.read<uint32_t>(); }
      flanker::simulation::detail::world_state e{image}; e.blocks.clear(); auto const block_count{input.read<uint32_t>()};
      if(block_count > 4096) { throw format_error{"too many fixture blocks"}; }
      for(size_t i{0}; i < block_count; ++i) { auto const p{input.read<uint32_t>()}, n{input.read<uint32_t>()}; auto const b{input.take(n)}; e.blocks.emplace(p, bytes{b.begin(), b.end()}); } input.done();
      std::vector<std::pair<uint32_t, std::vector<int64_t>>> events;
      e.allocate = [&](size_t){ return nodes.at(allocated++); };
      e.destroy_actor = [&](uint32_t p){ events.emplace_back(6, std::vector<int64_t>{p}); };
      e.release_event = [&](uint32_t p){ events.emplace_back(5, std::vector<int64_t>{p}); };
      e.update_placement = [&](uint32_t p){ events.emplace_back(1, std::vector<int64_t>{p}); };
      e.log = [&](uint32_t code, uint32_t p, uint32_t value){ events.emplace_back(0, std::vector<int64_t>{code, p, value}); };
      e.actor_tick = [&](uint32_t p){
        events.emplace_back(2, std::vector<int64_t>{p}); e.put(p + 0x200, int64_t{e.get(p + 0x200)} + 1); auto const child{e.get<uint32_t>(p + 0x208)};
        if(child && e.get(p + 0x200) == 1 && !e.get<uint16_t>(child + 16)) { e.register_actor(child); }
        return e.get(p + 0x204);
      };
      e.actor_move = [&](uint32_t p){ events.emplace_back(3, std::vector<int64_t>{p}); e.put(p + 0x20c, int64_t{e.get(p + 0x20c)} + 1); };
      e.dispatch_event = [&](uint32_t p, flanker::simulation::detail::actor_event const &event){
        events.emplace_back(4, std::vector<int64_t>{p, event.sender, event.recipient, event.code, event.value}); e.put(p + 0x210, int64_t{e.get(p + 0x210)} + 1);
        if(event.code < 2) { auto const id{e.get<int16_t>(p + 16)}; e.enqueue({id, id, narrow16(event.code + 1), narrow16(event.value + 1)}); }
      };
      e.dispatch_event = [&](uint32_t p, flanker::simulation::detail::actor_event const &event){
        events.emplace_back(4, std::vector<int64_t>{p, event.sender, event.recipient, event.code, event.value});
        e.put(p + 0x210, int64_t{e.get(p + 0x210)} + 1);
        if(event.code < 2) {
          auto const id{e.get<int16_t>(p + 16)};
          e.enqueue({id, id, narrow16(event.code + 1), narrow16(event.value + 1)});
        }
      };
      int64_t result{0};
      std::vector<uint32_t> selected;
      switch(kind) {
      case 0:
        e.register_actor(pointer);
        break;
      case 1:
        e.remove_actor(pointer);
        break;
      case 2:
        e.deactivate(pointer);
        break;
      case 3:
        result = e.find(narrow16(argument));
        break;
      case 4:
        {
        auto cursor{e.get<uint32_t>(0x482450)};
        while(auto p{e.next_actor(cursor, argument)}) {
          selected.push_back(p);
          if(selected.size() > 65536) {
            throw format_error{"cyclic fixture actors"};
          }
        }
        break;
      }
      case 5:
        e.main_tick(pointer);
        break;
      case 6:
        result = e.ownership_check(pointer);
        break;
      default:
        throw format_error{"unknown world-state operation"};
      }
      writer w;
      w.put<uint32_t>(static_cast<uint32_t>(e.blocks.size()));
      for(auto const &[p, b] : e.blocks) {
        w.put(p);
        w.put<uint32_t>(static_cast<uint32_t>(b.size()));
        w.data.insert(w.data.end(), b.begin(), b.end());
      }
      w.put(result);
      w.put(allocated);
      w.put<uint32_t>(static_cast<uint32_t>(events.size()));
      for(auto const &[type, args] : events) {
        w.put(type);
        w.put<uint32_t>(static_cast<uint32_t>(args.size()));
        for(auto v : args) {
          w.put(v);
        }
      }
      w.put<uint32_t>(static_cast<uint32_t>(selected.size()));
      for(auto p : selected) {
        w.put(p);
      }
      if(w.data != expected) {
        size_t i{0};
        while(i < w.data.size() && i < expected.size() && w.data[i] == expected[i]) {
          ++i;
        }
        std::cerr << "world kind " << kind << " case " << counts.at(kind) << " differs at byte " << i << " (" << w.data.size() << '/' << expected.size() << ")\n";
        size_t cursor{4}; for(auto const &[p, b] : e.blocks) { cursor += 8; if(i >= cursor && i < cursor + b.size()) { std::cerr << "address 0x" << std::hex << p + i - cursor << std::dec << '\n'; } cursor += b.size(); }
        for(size_t j{i}; j < std::min(i + 12, std::min(w.data.size(), expected.size())); ++j) { std::cerr << j << ": " << int{w.data[j]} << '/' << int{expected[j]} << '\n'; } return EXIT_FAILURE;
      }
      ++counts.at(kind);
    }
    for(size_t i{0}; i < counts.size(); ++i) { std::cout << "kind " << i << ": " << counts[i] << " matched\n"; }
  } catch(std::exception const &e) { std::cerr << e.what() << '\n'; return EXIT_FAILURE; }
}
