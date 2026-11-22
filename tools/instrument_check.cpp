#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "render/instruments/gauges.h"
#include "render/instruments/overlays.h"
#include "resources/game_data.h"

namespace {
using flanker::angle_table;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::game_data;
using flanker::read_file;
struct writer {
  bytes data;
  template<typename type> void put(type value) {
    for(size_t i{0}; i < sizeof(type); ++i) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8)));
    }
  }
  void string(std::string const &s) {
    put<uint32_t>(static_cast<uint32_t>(s.size()));
    data.insert(data.end(), s.begin(), s.end());
  }
};
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_instrument_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    angle_table atans;
    auto const table{data.image.read(0x462658, 514)};
    for(size_t i{0}; i < atans.size(); ++i) {
      atans[i] = binary_view{table}.read<uint16_t>(i * 2);
    }
    auto const file{read_file(argv[2], 256U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "GDC1") {
      throw format_error{"not a GDC1 file"};
    }
    size_t cases{0};
    size_t total{0};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()};
      auto const expected_size{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}};
      auto const expected{r.take(expected_size)};
      auto const kind{input.read<uint32_t>()};
      auto const args_size{input.read<uint32_t>()};
      binary_view const args{input.take(args_size)};
      flanker::instruments::state e{data.image};
      e.blocks.clear();
      auto const block_count{input.read<uint32_t>()};
      if(block_count > 64) {
        throw format_error{"too many instrument blocks"};
      }
      for(size_t i{0}; i < block_count; ++i) {
        auto const address{input.read<uint32_t>()};
        auto const length{input.read<uint32_t>()};
        auto const block{input.take(length)};
        e.blocks.emplace(address, bytes{block.begin(), block.end()});
      }
      input.done();
      std::vector<flanker::instruments::command> commands;
      if(kind == 1) {
        flanker::instruments::dial_definition d{{{args.read<int16_t>(4), args.read<int16_t>(6)}, args.read<int16_t>(8), args.read<int16_t>(10), args.read<int16_t>(12), args.read<uint8_t>(14)}, args.read<uint32_t>(15), args.read<uint32_t>(21), args.read<int16_t>(19), args.read<int16_t>(25), args.read<int16_t>(27)};
        commands = flanker::instruments::dial(d, e, data.trigonometry);
        for(auto &c : commands) {
          for(auto &p : c.points) {
            p[0] += args.read<int32_t>(29);
            p[1] += args.read<int32_t>(33);
          }
        }
      } else if(kind == 2) {
        commands = flanker::instruments::compass(data.cockpit_resources.at("hkurs.dat"), e, data.trigonometry, atans);
      } else if(kind == 3) {
        commands = flanker::instruments::attitude(e, data.trigonometry, args.read<uint8_t>(0), args.read<uint8_t>(1));
      } else if(kind == 4) {
        commands = flanker::instruments::indicators(args.read<uint32_t>(4), args.read<uint16_t>(8), args.read<uint32_t>(14), e);
      } else if(kind == 5) {
        commands = flanker::instruments::turn_slip(e, data.trigonometry);
      } else if(kind == 6) {
        commands = flanker::instruments::mini_hud(e, data.trigonometry);
      } else if(kind == 7) {
        commands = flanker::instruments::helmet_cue(e);
      } else if(kind == 8) {
        commands = flanker::instruments::view_direction(e, args.read<int16_t>(14), args.read<int16_t>(16));
      } else if(kind == 9) {
        commands = flanker::instruments::text_field(e, {{args.read<int16_t>(4), args.read<int16_t>(6)}, args.read<uint32_t>(8), args.read<uint8_t>(12), args.read<int16_t>(13)}).first;
      } else if(kind == 10) {
        commands = flanker::instruments::bar(e, {{args.read<int16_t>(4), args.read<int16_t>(6)}, {args.read<int16_t>(12), args.read<int16_t>(14)}, args.read<uint32_t>(16), args.read<int16_t>(20), args.read<int16_t>(22), args.read<int16_t>(24), args.read<uint8_t>(31), args.read<uint8_t>(30), args.read<uint8_t>(32)});
      } else if(kind == 11) {
        commands = flanker::instruments::control_position(e);
      } else {
        throw format_error{"unknown instrument operation"};
      }
      writer w;
      w.put<uint32_t>(static_cast<uint32_t>(commands.size()));
      for(auto const &c : commands) {
        w.put<uint32_t>(static_cast<uint32_t>(c.kind));
        w.put(c.colour);
        w.put(c.background);
        w.put(c.mode);
        w.put(c.style);
        w.put(c.offset);
        w.put<uint32_t>(static_cast<uint32_t>(c.points.size()));
        for(auto const &p : c.points) {
          for(auto v : p) {
            w.put(v);
          }
        }
        w.string(c.asset);
        w.string(c.text);
      }
      if(kind == 3) {
        w.put(e.get(0x463808));
      }
      if(kind == 5) {
        w.put(e.get(0x463f60));
        w.put(e.get<int16_t>(0x463f48));
      }
      if(!std::ranges::equal(w.data, expected)) {
        size_t i{0};
        while(i < w.data.size() && i < expected.size() && w.data[i] == expected[i]) {
          ++i;
        }
        std::cerr << "instrument case " << cases << ", operation " << kind << ", difference byte " << i << " (" << w.data.size() << '/' << expected.size() << ")\n";
        return EXIT_FAILURE;
      }
      ++cases;
      total += commands.size();
    }
    std::cout << cases << " instrument cases and " << total << " commands matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
