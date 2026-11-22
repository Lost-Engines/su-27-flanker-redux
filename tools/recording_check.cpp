#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "resources/mission.h"
#include "resources/recording.h"

int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::decode_recording;
  using flanker::format_error;
  using flanker::input_playback;
  using flanker::input_recorder;
  using flanker::read_file;
  using flanker::recorded_controls;
  using flanker::recorded_packet;
  using flanker::recorded_view_key;
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_recording_check FIXTURE"};
    }
    auto const file{read_file(argv[1], 512U * 1024U * 1024U)};
    binary_reader input{binary_view{file}};
    auto const magic{input.take(4)};
    if(std::string{magic.begin(), magic.end()} != "REC1") {
      throw format_error{"not a REC1 fixture"};
    }
    input_recorder recorder;
    size_t ticks{0};
    size_t keys{0};
    size_t streams{0};
    size_t playback_ticks{0};
    size_t view_keys{0};
    while(input.remaining()) {
      switch(input.read<uint8_t>()) {
      case 0:
        recorder = input_recorder{};
        break;
      case 1:
        {
        auto const code{input.read<uint8_t>()};
        auto const mods{input.read<uint32_t>()};
        recorder.key(code, mods);
        ++keys;
        break;
      }
      case 2:
        {
        recorded_controls v;
        for(auto &x : v) {
          x = input.read<int16_t>();
        }
        recorder.controls(v);
        break;
      }
      case 3:
        {
        recorder.tick();
        auto const expected{input.take(input.read<uint32_t>())};
        ++ticks;
        if(!std::ranges::equal(recorder.output(), expected)) {
          throw format_error{"recorded bytes differ at tick " + std::to_string(ticks)};
        }
        break;
      }
      case 4:
        {
        auto const raw{input.take(input.read<uint32_t>())};
        auto const decoded{decode_recording(raw)};
        auto const end{input.read<uint32_t>()};
        auto const count{input.read<uint32_t>()};
        if(decoded.end_tick != end || decoded.frames.size() != count) {
          throw format_error{"recording extent differs"};
        }
        input_playback player{decoded};
        recorded_controls expected{};
        bytes expected_keys;
        bytes actual_keys;
        size_t frame{0};
        for(auto const &f : decoded.frames) {
          if(f.tick != input.read<uint32_t>() || f.flags != input.read<uint8_t>()) {
            throw format_error{"frame header differs"};
          }
          auto const keys{input.take(input.read<uint32_t>())};
          if(!std::ranges::equal(f.keys, keys)) {
            throw format_error{"frame keys differ"};
          }
          auto const mask{input.read<uint8_t>()};
          for(size_t j{0}; j < 8; ++j) {
            if(bool(mask & (1U << j)) != f.controls[j].has_value()) {
              throw format_error{"control mask differs"};
            }
            if(f.controls[j] && *f.controls[j] != input.read<int16_t>()) {
              throw format_error{"control value differs"};
            }
          }
        }
        for(uint32_t tick{0}; tick <= end; ++tick) {
          while(frame < decoded.frames.size() && decoded.frames[frame].tick == tick) {
            auto const &f{decoded.frames[frame++]};
            for(auto code : f.keys) {
              if(code) {
                expected_keys.push_back(code);
              }
            }
            for(size_t j{0}; j < 8; ++j) {
              if(f.controls[j]) {
                expected[j] = *f.controls[j];
              }
            }
          }
          player.apply(tick, [&](uint8_t code){
            actual_keys.push_back(code);
          });
          ++playback_ticks;
          if(player.controls != expected || actual_keys != expected_keys) {
            throw format_error{"recording playback differs"};
          }
        }
        ++streams;
        break;
      }
      case 5:
        {
        auto const code{input.read<uint8_t>()};
        auto const expected{input.read<uint8_t>()};
        if((recorded_view_key(code) ? 0 : code) != expected) {
          throw format_error{"recorded camera filter differs"};
        }
        ++view_keys;
        break;
      }
      case 6:
        {
        recorded_packet p;
        p.first = input.read<uint32_t>();
        p.second = input.read<uint32_t>();
        auto const b{input.take(input.read<uint32_t>())};
        p.payload.assign(b.begin(), b.end());
        recorder.packet(p);
        auto const expected{input.take(input.read<uint32_t>())};
        if(!std::ranges::equal(recorder.output(), expected)) {
          throw format_error{"network recording bytes differ at tick " + std::to_string(ticks)};
        }
        break;
      }
      case 7:
        {
        auto const b{input.take(input.read<uint32_t>())};
        input_playback player{decode_recording(b)};
        auto const total{input.read<uint32_t>()};
        bytes events;
        auto const add{[&](auto v){
          for(size_t j{0}; j < sizeof(v); ++j) {
            events.push_back(static_cast<uint8_t>(static_cast<uint64_t>(v) >> (8 * j)));
          }
        }};
        player.packet = [&](recorded_packet const &p){
          events.push_back(2);
          add(p.first);
          add(p.second);
          add(static_cast<uint32_t>(p.payload.size()));
          events.insert(events.end(), p.payload.begin(), p.payload.end());
        };
        for(uint32_t tick{0}; tick < total; ++tick) {
          recorded_controls expected;
          for(auto &v : expected) {
            v = input.read<int16_t>();
          }
          auto const n{input.read<uint32_t>()};
          auto const start{input.position()};
          for(uint32_t j{0}; j < n; ++j) {
            if(input.read<uint8_t>() == 1) {
              input.read<uint8_t>();
            } else {
              input.take(8);
              input.take(input.read<uint32_t>());
            }
          }
          auto const wanted{std::span{file}.subspan(start, input.position() - start)};
          events.clear();
          player.apply(tick, [&](uint8_t code){
            events.push_back(1);
            events.push_back(code);
          });
          if(player.controls != expected || !std::ranges::equal(events, wanted)) {
            throw format_error{"network playback differs at tick " + std::to_string(tick)};
          }
          ++playback_ticks;
        }
        ++streams;
        break;
      }
      default:
        throw format_error{"unknown recording fixture operation"};
      }
    }
    std::cout << ticks << " recorder ticks, " << keys << " key calls, " << streams << " streams, " << playback_ticks << " playback ticks and " << view_keys << " camera filter cases matched\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
