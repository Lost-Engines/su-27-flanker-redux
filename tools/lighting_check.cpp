#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "render/instruments/state.h"
#include "render/lighting.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::colour_keyframe;
using flanker::format_error;
using flanker::game_data;
using flanker::game_palette;
using flanker::lighting_state;
using flanker::palette_effects;
using flanker::read_file;
using flanker::time_lighting;
using flanker::tint_palette;
using flanker::instruments::state;
void append(bytes &data, uint32_t value) {
  for(size_t i{0}; i < 4; ++i) {
    data.push_back(static_cast<uint8_t>(value >> (i * 8)));
  }
}
void read_blocks(binary_reader &r, state &e) {
  e.blocks.clear();
  uint32_t const count{r.read<uint32_t>()};
  if(count > 64) {
    throw format_error{"too many lighting fixture blocks"};
  }
  for(uint32_t i{0}; i < count; ++i) {
    auto const address{r.read<uint32_t>()};
    auto const length{r.read<uint32_t>()};
    auto const b{r.take(length)};
    e.blocks.emplace(address, bytes{b.begin(), b.end()});
  }
}
bytes serialise(state const &e) {
  bytes out;
  for(auto const &[address, data] : e.blocks) {
    out.insert(out.end(), data.begin(), data.end());
  }
  return out;
}
game_palette palette(state const &e) {
  game_palette out{};
  for(uint32_t i{0}; i < flanker::retail_palette_bytes; ++i) {
    out[i] = e.get<uint8_t>(0x47e380 + i);
  }
  return out;
}
void store_palette(state &e, game_palette const &p) {
  for(uint32_t i{0}; i < flanker::retail_palette_bytes; ++i) {
    e.put<uint8_t>(0x47e380 + i, p[i]);
  }
}
colour_keyframe keyframe(state const &e, uint32_t address) {
  colour_keyframe frame;
  frame.tick = e.get(address);
  for(uint32_t i{0}; i < frame.record.size(); ++i) {
    frame.record[i] = e.get<uint8_t>(address + 4 + i);
  }
  return frame;
}
void store_keyframe(state &e, uint32_t address, colour_keyframe const &frame) {
  e.put(address, frame.tick);
  for(uint32_t i{0}; i < frame.record.size(); ++i) {
    e.put<uint8_t>(address + 4 + i, frame.record[i]);
  }
}
} // anonymous namespace

int main(int argc, char const *const *argv) try {
  if(argc != 3) {
    throw std::invalid_argument{"usage: flanker_lighting_check ASSETS FIXTURES"};
  }
  game_data const data{argv[1]};
  time_lighting cycle{data};
  auto const file{read_file(argv[2], 256U * 1024U * 1024U)};
  binary_reader r{binary_view{file}};
  auto const magic{r.take(4)};
  if(std::string{magic.begin(), magic.end()} != "LIT1") {
    throw format_error{"not a LIT1 file"};
  }
  size_t cases{0};
  while(r.remaining()) {
    auto const kind{r.read<uint32_t>()};
    auto const size{r.read<uint32_t>()};
    auto const expected_size{r.read<uint32_t>()};
    binary_reader input{binary_view{r.take(size)}};
    auto const expected{r.take(expected_size)};
    bytes out;
    if(kind == 2) {
      game_palette p{};
      auto const raw{input.take(flanker::retail_palette_bytes)};
      std::copy(raw.begin(), raw.end(), p.begin());
      int32_t const strength{input.read<int32_t>()};
      std::array<int32_t, 3> target;
      for(auto &v : target) {
        v = input.read<int32_t>();
      }
      auto const result{tint_palette(p, strength, target)};
      out.assign(result.begin(), result.begin() + flanker::retail_palette_bytes);
    } else {
      state e{data.image};
      read_blocks(input, e);
      bytes calls;
      if(kind == 0) {
        lighting_state s;
        s.refresh_countdown = e.get(0x463d18);
        s.palette_countdown = e.get(0x463d28);
        s.first = keyframe(e, 0x4820e8);
        s.last = keyframe(e, 0x4821e0);
        s.palette = palette(e);
        s.diffuse = e.get<int16_t>(0x51afbb);
        s.ambient = e.get<int16_t>(0x51afbd);
        s.direction = e.vector(0x51afc5);
        s.sun_strength = e.get(0x47bab8);
        s.view_flags = e.get<uint16_t>(0x51aee4);
        s.first_glow = e.get<int16_t>(0x462c92);
        s.second_glow = e.get<int16_t>(0x462c94);
        s.night_colour = e.get<int16_t>(0x462c88);
        int refreshed{0};
        int const result{cycle.update(s, e.get(0x462b90), [&]{++refreshed;})};
        if(refreshed != 1) {
          throw format_error{"cockpit lighting callback count changed"};
        }
        e.put(0x463d18, s.refresh_countdown);
        e.put(0x463d28, s.palette_countdown);
        store_keyframe(e, 0x4820e8, s.first);
        store_keyframe(e, 0x4821e0, s.last);
        store_palette(e, s.palette);
        e.put<int16_t>(0x51afbb, s.diffuse);
        e.put<int16_t>(0x51afbd, s.ambient);
        e.set_vector(0x51afc5, s.direction);
        e.put(0x47bab8, s.sun_strength);
        e.put<uint16_t>(0x51aee4, s.view_flags);
        e.put<int16_t>(0x462c92, s.first_glow);
        e.put<int16_t>(0x462c94, s.second_glow);
        e.put<int16_t>(0x462c88, s.night_colour);
        out = serialise(e);
        append(out, static_cast<uint32_t>(result));
      } else if(kind == 1) {
        uint32_t count{0};
        auto const observe{[&](uint32_t type, uint32_t address){
          ++count;
          append(calls, type);
          append(calls, address);
          append(calls, e.get<uint32_t>(0x463298));
          append(calls, e.get<uint32_t>(0x463294));
        }};
        if(!e.get(0x463310)) {
          int32_t const brightness{cycle.panel_brightness(e.get<uint32_t>(0x462b90))};
          if(e.get(0x463294) != brightness) {
            e.put(0x463298, 7);
            e.put(0x463294, brightness);
            for(uint32_t address{0x4818d8}; address <= 0x481918; address += 16) {
              observe(0, address);
            }
            e.put(0x463298, 1);
            if(e.get<uint32_t>(0x463804)) {
              observe(1, e.get<uint32_t>(0x463804));
            }
            e.put(0x463298, 0);
            e.put(0x463310, 0);
          }
        }
        out = serialise(e);
        append(out, count);
        out.insert(out.end(), calls.begin(), calls.end());
      } else if(kind == 3) {
        bool const refresh_result{input.read<uint32_t>() != 0};
        uint32_t count{0};
        lighting_state light;
        light.palette = palette(e);
        light.view_flags = e.get<uint16_t>(0x51aee4);
        light.refresh_countdown = e.get(0x463d18);
        palette_effects effect{e.get(0x463d08), e.get<int16_t>(0x463d10), e.get<int16_t>(0x463d14), e.get(0x463d24) != 0};
        effect.frame(light, e.get<int16_t>(0x463d1c), e.get(0x47bab4), [&]{
          light.refresh_countdown = 8;
          return refresh_result;
        },
          [&](game_palette const &p){
            ++count;
            append(calls, 0);
            calls.insert(calls.end(), p.begin(), p.begin() + flanker::retail_palette_bytes);
          }, [&]{
            ++count;
            append(calls, 1);
          });
        e.put(0x463d08, effect.filtered_g);
        e.put<int16_t>(0x463d10, effect.previous_glare);
        e.put<int16_t>(0x463d14, effect.previous_g);
        e.put(0x463d24, effect.special_active);
        e.put(0x463d18, light.refresh_countdown);
        out = serialise(e);
        append(out, count);
        out.insert(out.end(), calls.begin(), calls.end());
      } else {
        throw format_error{"unknown lighting operation"};
      }
    }
    input.done();
    if(!std::ranges::equal(out, expected)) {
      size_t i{0};
      while(i < out.size() && i < expected.size() && out[i] == expected[i]) {
        ++i;
      }
      std::cerr << "Lighting case " << cases << " operation " << kind << " difference byte " << i << std::endl;
      for(size_t j{i}; j < std::min(i + 12, std::min(out.size(), expected.size())); ++j) {
        std::cerr << j << ": " << int{out[j]} << '/' << int{expected[j]} << std::endl;
      }
      return EXIT_FAILURE;
    }
    ++cases;
  }
  std::cout << cases << " lighting, cockpit brightness and palette cases matched" << std::endl;
  return EXIT_SUCCESS;
} catch(std::exception const &e) {
  std::cerr << e.what() << std::endl;
  return EXIT_FAILURE;
}
