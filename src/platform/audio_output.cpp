#include "audio_output.h"
#include <algorithm>
#include <mutex>
#include <miniaudio.h>
#include "audio/mission_audio.h"

namespace flanker {

struct audio_output::implementation {
  audio::mission_audio playback;
  std::mutex mutex;
  ma_device device{};
  bool initialised{false};
  bool failed{false};
  explicit implementation(game_data const &data, bool null_device, int options) : playback{data, options} {
    auto config{ma_device_config_init(ma_device_type_playback)};
    config.playback.format = ma_format_u8;
    config.playback.channels = 1;
    config.sampleRate = 11025;
    config.pUserData = this;
    config.dataCallback = [](ma_device *device, void *output, void const *, ma_uint32 frames){
      auto &self{*static_cast<implementation *>(device->pUserData)};
      auto buffer{std::span{static_cast<uint8_t *>(output), static_cast<size_t>(frames)}};
      std::lock_guard lock{self.mutex};
      try {
        if(self.failed) {
          std::ranges::fill(buffer, 128);
          return;
        }
        self.playback.render(buffer);
      } catch(...) {
        self.failed = true;
        std::ranges::fill(buffer, 128);
      }
    };
    ma_backend const backend{ma_backend_null};
    auto const result{null_device ? ma_device_init_ex(&backend, 1, nullptr, &config, &device) : ma_device_init(nullptr, &config, &device)};
    if(result != MA_SUCCESS) {
      throw std::runtime_error{std::string{"cannot open sound device: "} + ma_result_description(result)};
    }
    initialised = true;
  }
  ~implementation() {
    if(initialised) {
      ma_device_uninit(&device);
    }
  }
};

audio_output::audio_output(game_data const &data, bool null_device, int options) : state{std::make_unique<implementation>(data, null_device, options)} {
  auto const result{ma_device_start(&state->device)};
  if(result != MA_SUCCESS) {
    throw std::runtime_error{std::string{"cannot start sound device: "} + ma_result_description(result)};
  }
}
audio_output::~audio_output() = default;
void audio_output::options(int mode) {
  std::lock_guard lock{state->mutex};
  state->playback.options(mode);
}
int audio_output::options() const {
  std::lock_guard lock{state->mutex};
  return state->playback.options();
}
uint64_t audio_output::mixed_blocks() const {
  std::lock_guard lock{state->mutex};
  return state->playback.mixed_blocks();
}
void audio_output::update(simulation::mission_runtime &mission, std::span<simulation::runtime_event const> events, bool paused) {
  auto &s{*state};
  std::lock_guard lock{s.mutex};
  if(s.failed) {
    throw format_error{"audio mixer failed in the playback callback"};
  }
  s.playback.update(mission.presentation_state(), events, paused);
}

} // namespace flanker
