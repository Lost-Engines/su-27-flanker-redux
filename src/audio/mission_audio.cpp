#include "mission_audio.h"
#include <algorithm>
#include "simulation/mission_runtime.h"

namespace flanker::audio {
namespace {
uint32_t constexpr sound_enabled_bit{0b0001u};
uint32_t constexpr engine_enabled_bit{0b0010u};
uint32_t constexpr sound_options_mask{sound_enabled_bit | engine_enabled_bit};
} // anonymous namespace

mission_audio::mission_audio(game_data const &data,int mode) : mix{data} {
  input.running = 0;
  options(mode);
}
void mission_audio::apply_options() {
  mix.flags = (mix.flags & ~3U) | (preferred_options == 0 ? 3U : preferred_options == 1 ? 1U : 0U);
}
void mission_audio::options(int mode) {
  preferred_options = std::clamp(mode,0,2);
  apply_options();
}

void mission_audio::update(address_space &world,std::span<simulation::runtime_event const> events,bool paused) {
  input = {world.get(0x462428),paused ? 0 : world.get<int16_t>(0x462ba8),world.get<uint16_t>(0x463820),world.get(0x481dd3),world.get(0x463c84),world.get(0x463c88),world.get<uint16_t>(0x481d3c)};
  for(auto const &event : events) {
    using kind = simulation::runtime_event::kind;
    if(event.type == kind::sound) { mix.request(static_cast<uint32_t>(event.values[0]),event.values[1]); } else if(event.type == kind::sound_start) { apply_options(); } else if(event.type == kind::settings && event.values[0] == 0) { mix.cycle_options(); preferred_options = (mix.flags & 2) ? 0 : (mix.flags & 1) ? 1 : 2; }
  }
  mix.flags = (mix.flags & ~sound_options_mask) | enabled;
}
void mission_audio::options(int mode) {
  preferred_options = std::clamp(mode, 0, 2);
  apply_options();
}

void mission_audio::update(address_space &world, std::span<simulation::runtime_event const> events, bool paused) {
  input = {
    .running{world.get(0x462428)},
    .time_scale{paused ? 0 : world.get<int16_t>(0x462ba8)},
    .options{world.get<uint16_t>(0x463820)},
    .health{world.get(0x481dd3)},
    .left{world.get(0x463c84)},
    .right{world.get(0x463c88)},
    .warnings{world.get<uint16_t>(0x481d3c)},
  };

  using event_kind = simulation::runtime_event::kind;
  for(auto const &event : events) {
    switch(event.type) {
    case event_kind::sound:
      mix.request(static_cast<uint32_t>(event.values[0]), event.values[1]);
      break;
    case event_kind::sound_start:
      apply_options();
      break;
    case event_kind::settings:
      if(event.values[0] != 0) break;
      mix.cycle_options();
      if(mix.flags & engine_enabled_bit) {
        preferred_options = 0;
      } else if(mix.flags & sound_enabled_bit) {
        preferred_options = 1;
      } else {
        preferred_options = 2;
      }
      break;
    default:
      break;
    }
  }
  world.put<uint32_t>(0x462cc0, mix.flags);
}

void mission_audio::render(std::span<uint8_t> output) {
  while(!output.empty()) {
    if(cursor == block.size()) {
      identity = identity % 4 + 1;
      block.fill(128);
      mix.mix(identity, block, input);
      ++blocks;
      cursor = 0;
    }
    auto const n{std::min(output.size(),block.size() - cursor)};
    std::copy_n(block.begin() + static_cast<ptrdiff_t>(cursor),n,output.begin()); cursor += n; output = output.subspan(n);
  }
}

} // namespace flanker::audio
