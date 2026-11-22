#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "simulation/detail/collision_schedule.h"
#include "simulation/detail/scenery.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::narrow16;
using flanker::narrow32;
using flanker::vector3i;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized scenery fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated scenery fixture"};
  }
  return b;
}
void append(bytes &b, uint32_t v) {
  for(size_t j{0}; j < 4; ++j) {
    b.push_back(static_cast<uint8_t>(v >> (j * 8)));
  }
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_scenery_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    flanker::flight::terrain_queries const terrain{data.terrain};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'S', 'C', 'Y', '1'}) {
      throw format_error{"not a SCY1 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const header{read(stream, 8)};
      auto const before{read(stream, binary_view{header}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{header}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const a{r.read<uint32_t>()};
      auto const b{r.read<uint32_t>()};
      auto const c{r.read<uint32_t>()};
      auto const d{r.read<uint32_t>()};
      vector3i const position{r.read<int32_t>(), r.read<int32_t>(), r.read<int32_t>()};
      auto const descriptor{r.take(21)};
      flanker::simulation::detail::world_state e{data.image};
      e.blocks.clear();
      std::map<flanker::simulation::detail::scenery_cell, uint32_t> cells;
      auto const cell_count{r.read<uint32_t>()};
      if(cell_count > 1024) {
        throw format_error{"too many scenery cells"};
      }
      for(uint32_t j{0}; j < cell_count; ++j) {
        flanker::simulation::detail::scenery_cell const key{r.read<uint16_t>(), r.read<uint16_t>()};
        auto const p{r.read<uint32_t>()};
        cells.emplace(key, p);
      }
      std::vector<uint32_t> allocations;
      auto const allocation_count{r.read<uint32_t>()};
      if(allocation_count > 1024) {
        throw format_error{"too many scenery allocations"};
      }
      for(uint32_t j{0}; j < allocation_count; ++j) {
        allocations.push_back(r.read<uint32_t>());
      }
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 2048) {
        throw format_error{"too many scenery blocks"};
      }
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const n{r.read<uint32_t>()};
        auto const raw{r.take(n)};
        e.blocks.emplace(p, bytes{raw.begin(), raw.end()});
      }
      r.done();
      size_t allocated{0};
      e.allocate = [&](size_t size){
        if(size == 40 || size == 44) {
          e.blocks.emplace(0x2ff00000, bytes(size));
          return uint32_t{0x2ff00000};
        }
        if(allocated >= allocations.size()) {
          throw format_error{"unexpected scenery allocation"};
        }
        auto const p{allocations[allocated++]};
        if(op == 10) {
          e.blocks.at(p).resize(size);
        }
        if(e.blocks.at(p).size() != size) {
          throw format_error{"wrong scenery allocation size"};
        }
        return p;
      };
      uint32_t scratch{0x2fe00000};
      e.allocate_temporary = [&](size_t size){
        auto const p{scratch};
        scratch += (static_cast<uint32_t>(size) + 15) & ~15U;
        e.blocks.emplace(p, bytes(size));
        return p;
      };
      flanker::simulation::detail::scenery_store scenery{e, data, terrain};
      scenery.cells = cells;
      scenery.lookup = [&](flanker::simulation::detail::scenery_cell key, int){
        auto const it{scenery.cells.find(key)};
        return it == scenery.cells.end() ? 0 : it->second;
      };
      scenery.grow = [&](uint32_t table, size_t size){
        e.blocks.at(table).resize(size, 0xa5);
        return table;
      };
      scenery.height = [&](vector3i const &){return narrow32(d);};
      std::vector<uint32_t> returns;
      std::vector<std::array<int32_t, 4>> calls;
      switch(op) {
      case 0:
        returns.push_back(scenery.add(a, narrow16(b), {narrow16(position[0]), narrow16(position[1]), narrow16(position[2])}, narrow16(c)));
        break;
      case 1:
        scenery.remove_slot(a, narrow16(b));
        break;
      case 2:
        scenery.update(a);
        break;
      case 3:
        scenery.detach(a);
        break;
      case 4:
        scenery.remove(a);
        break;
      case 5:
        scenery.crater(narrow16(b), position, narrow16(c));
        break;
      case 6:
        scenery.construct(a, static_cast<uint16_t>(b), descriptor);
        returns.push_back(a);
        break;
      case 7:
        {
        scenery.begin(a, position, narrow32(b), narrow16(c));
        flanker::simulation::detail::scenery_store::predicate accept;
        if(d) {
          accept = [&](uint32_t slot, vector3i const &p){
            calls.push_back({narrow32(slot), p[0], p[1], p[2]});
            return d == 1 || (d == 2 ? (e.get<uint16_t>(slot + 6) & 1) != 0 : p[1] > 0);
          };
        }
        for(size_t j{0}; j < 1024; ++j) {
          auto const p{scenery.next(a, accept)};
          returns.push_back(p);
          if(!p) {
            break;
          }
          if(j == 1023) {
            throw format_error{"scenery iteration did not end"};
          }
        }
        break;
      }
      case 8:
        {
        auto interval{e.get(0x462a78)};
        returns.push_back(scenery.contact_candidate(a, b, position, e.get(c + 36), e.get(0x462a68), d != 0, e.vector(0x47e98c), interval));
        e.put(0x462a78, interval);
        break;
      }
      case 9:
        {
        flanker::simulation::detail::collision_schedule schedule{e, terrain};
        schedule.scenery = [&](uint32_t p, int32_t radius, bool skip){
          return scenery.contact(p, radius, skip);
        };
        returns.push_back(static_cast<uint32_t>(schedule.step(a, b)));
        break;
      }
      case 10:
        returns.push_back(scenery.load_cell({static_cast<uint16_t>(b), static_cast<uint16_t>(b >> 16)}, 0));
        break;
      case 11:
        scenery.select_target(a, position, narrow32(b), static_cast<uint16_t>(c), static_cast<uint16_t>(d));
        break;
      default:
        throw format_error{"unknown scenery operation"};
      }
      bytes actual;
      append(actual, static_cast<uint32_t>(e.blocks.size()));
      for(auto const &[p, raw] : e.blocks) {
        append(actual, p);
        append(actual, static_cast<uint32_t>(raw.size()));
        actual.insert(actual.end(), raw.begin(), raw.end());
      }
      append(actual, static_cast<uint32_t>(returns.size()));
      for(auto v : returns) {
        append(actual, v);
      }
      append(actual, static_cast<uint32_t>(calls.size()));
      for(auto const &call : calls) {
        for(auto v : call) {
          append(actual, static_cast<uint32_t>(v));
        }
      }
      if(actual != expected) {
        size_t offset{0};
        while(offset < std::min(actual.size(), expected.size()) && actual[offset] == expected[offset]) {
          ++offset;
        }
        std::cerr << "scenery case " << count << " op " << op << " differs at " << offset;
        size_t base{4};
        for(auto const &[p, raw] : e.blocks) {
          base += 8;
          if(offset >= base && offset < base + raw.size()) {
            std::cerr << " address 0x" << std::hex << (p + offset - base) << std::dec;
          }
          base += raw.size();
        }
        std::cerr << '\n';
        for(size_t j{offset}; j < std::min(offset + 16, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " scenery operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
