#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "render/plumes.h"
#include "simulation/detail/effects.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::model_transform;
using flanker::plume_disc;
using flanker::plume_outline;
using flanker::point2s;
using flanker::project_plume;
using flanker::smoke_plume;
using flanker::vector3i;
using flanker::view_context;
bytes read(std::ifstream &s, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized plume fixture"};
  }
  bytes b(n);
  s.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!s) {
    throw format_error{"truncated plume fixture"};
  }
  return b;
}
struct writer {
  bytes data;
  template<typename type> void put(type v) {
    for(size_t j{0}; j < sizeof(type); ++j) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(v) >> (j * 8)));
    }
  }
};
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_plume_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    if(read(stream, 4) != bytes{'P', 'L', 'M', '1'}) {
      throw format_error{"not a PLM1 fixture"};
    }
    size_t count{0};
    size_t discs_total{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const op{r.read<uint32_t>()};
      auto const a{r.read<uint32_t>()};
      auto const parent{r.read<uint32_t>()};
      auto const v{r.read<uint32_t>()};
      auto const m{r.read<uint32_t>()};
      auto const radius{r.read<int16_t>()};
      auto const age{r.read<int32_t>()};
      vector3i position;
      for(auto &x : position) {
        x = r.read<int32_t>();
      }
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many plume blocks"};
      }
      flanker::simulation::detail::world_state e{image};
      e.blocks.clear();
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const n{r.read<uint32_t>()};
        auto const b{r.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      r.done();
      flanker::simulation::detail::blast_actor actor{e, a};
      uint32_t result{a};
      std::vector<plume_disc> discs;
      std::vector<point2s> points;
      if(op == 0) {
        actor.initialise(parent, radius);
      } else if(op == 1) {
        actor.initialise(position, radius, age);
      } else if(op == 2) {
        result = static_cast<uint32_t>(actor.tick());
      } else if(op == 3) {
        auto const attached{e.get<uint32_t>(a + 0xa2)};
        smoke_plume plume;
        plume.position = e.vector<int32_t>((attached ? attached : a) + 0x25);
        plume.radius = e.get<int16_t>(a + 0xa6);
        plume.age = e.get(a + 0xa8);
        plume.attached = attached != 0;
        if(attached) {
          plume.velocity = e.vector<int16_t>(attached + 0x95);
          plume.basis = e.basis(attached + 0x13);
        }
        view_context view;
        view.scales = e.vector<int16_t>(v + 0x1a);
        view.centre = {e.get<int16_t>(v + 0x20), e.get<int16_t>(v + 0x22)};
        model_transform camera{e.basis(m), e.vector<int32_t>(m + 0x12), 0};
        discs = project_plume(plume, view, camera);
        result = 0;
      } else if(op == 4) {
        e.put<int16_t>(a + 8, std::min(540, int{e.get<int16_t>(a + 8)}));
        points = plume_outline({{e.get<int16_t>(a + 4), e.get<int16_t>(a + 6)}, e.get<int16_t>(a + 8), e.get<int16_t>(a + 10), e.get<int16_t>(a + 12), 0});
        result = 0;
      } else {
        throw format_error{"unknown plume operation"};
      }
      writer w;
      for(auto const &[p, b] : e.blocks) {
        w.data.insert(w.data.end(), b.begin(), b.end());
      }
      w.put(result);
      w.put<uint32_t>(static_cast<uint32_t>(discs.size()));
      for(auto const &d : discs) {
        w.put(d.centre[0]);
        w.put(d.centre[1]);
        w.put(d.radius);
        w.put(d.pattern);
        w.put(d.colours);
        w.put(d.depth);
      }
      w.put<uint32_t>(static_cast<uint32_t>(points.size()));
      for(auto const &p : points) {
        w.put(p[0]);
        w.put(p[1]);
      }
      if(w.data != expected) {
        size_t at{0};
        while(at < std::min(w.data.size(), expected.size()) && w.data[at] == expected[at]) {
          ++at;
        }
        std::cerr << "plume case " << count << " op " << op << " differs at " << at << " size " << w.data.size() << '/' << expected.size() << '\n';
        for(size_t j{at}; j < std::min(at + 48, std::min(w.data.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{w.data[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
      discs_total += discs.size();
    }
    std::cout << count << " plume operations matched, including " << discs_total << " projected discs\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
