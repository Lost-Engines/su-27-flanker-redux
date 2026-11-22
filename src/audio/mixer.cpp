#include "mixer.h"
#include <algorithm>
#include <cstdlib>
#include <format>
#include "math/fixed.h"

namespace flanker::audio {
namespace {
int signed_byte(uint8_t v) {
  return v < 128 ? v : int{v} - 256;
}
void apply_gain(bytes &sample,int32_t gain) {
  auto const table{gain_table(gain)};
  for(auto &v : sample) { v = table[v]; }
}
int32_t interpolate(curve const &points,int32_t x) {
  if(points.empty()) { throw format_error{"empty engine sound curve"}; }
  if(x <= points.front()[0]) { return points.front()[1]; }
  for(size_t i{1}; i < points.size(); ++i) {
    auto const [x0,y0]{points[i - 1]}; auto const [x1,y1]{points[i]};
    if(x <= x1) { return y0 + divide((y1 - y0) * (x - x0),x1 - x0); }
  }
  return points.back()[1];
}
sample_bank load_samples(game_data const &data) {
  sample_bank samples;
  for(uint32_t i{0}; i < 17; ++i) {
    auto const found{data.cockpit_resources.members().find(std::format("snd{:02}.snd", i))};
    if(found != data.cockpit_resources.members().end() && !found->second.empty()) {
      samples.emplace(i, normalise(found->second));
    }
  }
  return samples;
}
curve load_curve(data_tables const &image,uint32_t address,size_t size) {
  auto const raw{image.read(address,size * 4)}; binary_view v{raw}; curve points;
  for(size_t i{0}; i < size; ++i) { points.push_back({v.read<int16_t>(i * 4),v.read<int16_t>(i * 4 + 2)}); } return points;
}
} // anonymous namespace

std::array<uint8_t, 256> gain_table(int32_t gain) {
  std::array<uint8_t, 256> table{};
  table[128] = 128;
  int64_t error{-8192};
  int value{0};
  for(size_t i{1}; i < 128; ++i) {
    error += gain;
    if(error > 0) {
      auto const steps{(error + 16383) >> 14};
      error -= steps * 16384;
      for(int64_t j{0}; j < steps; ++j) {
        ++value;
        if(value == 127) {
          gain = 0;
        }
      }
    }
    table[i] = static_cast<uint8_t>(value); table[256 - i] = static_cast<uint8_t>(-value);
  }
  return table;
}
bytes normalise(std::span<uint8_t const> const sample) {
  bytes output(sample.size()); int peak{40};
  for(size_t i{0}; i < sample.size(); ++i) { output[i] = static_cast<uint8_t>(sample[i] + 128); peak = std::max(peak,signed_byte(static_cast<uint8_t>(std::abs(signed_byte(output[i]))))); }
  if(peak < 51 || peak > 61) { apply_gain(output,917504 / peak); } return output;
}
bytes resample(std::span<uint8_t const> const sample, size_t const length) {
  if(sample.empty() || !length) {
    return {};
  }
  bytes result(length);
  for(size_t i{0}; i < length; ++i) {
    result[i] = sample[i * sample.size() / length];
  }
  return result;
}
mixer::mixer(sample_bank values,curve pitch,curve gain) : samples{std::move(values)},pitch{std::move(pitch)},gain{std::move(gain)} {
  for(auto const &[n,bytes] : samples) { if(n >= 17 || bytes.empty()) { throw format_error{"invalid audio sample"}; } }
  if(samples.contains(0)) { original_engine = samples.at(0); }
  for(uint32_t n{0}; n < loops.size(); ++n) { if(samples.contains(n)) { loops[n] = voice{n}; } }
}
mixer::mixer(game_data const &data) : mixer{load_samples(data),load_curve(data.image,0x462b10,6),load_curve(data.image,0x462b28,5)} {}

void mixer::request(uint32_t const sample,int32_t const shift) {
  if((flags & 5) != 5 || sample >= 17 || !samples.contains(sample) || queue.size() >= 6 || (requested & (1U << sample))) { return; }
  requested |= 1U << sample;
  queue.insert(queue.begin(),voice{sample,0,shift,sample == 5 ? 2 : sample == 6 || sample == 7 ? 1 : 0});
}
bool mixer::update_engine(int32_t left,int32_t right) {
  auto const average{narrow32(int64_t{left} + right) >> 1};
  if(std::abs(int64_t{engine_average} - average) < 5) { return true; }
  engine_average = average; if(average < 1 || !loops[0]) { return false; }
  auto const factor{interpolate(pitch,std::max(left,right))};
  if(factor <= 0) { throw format_error{"invalid engine pitch factor"}; }
  auto const length{static_cast<size_t>(int64_t{static_cast<int32_t>(original_engine.size())} * 16384 / factor)};
  if(!length || length > 4U * 1024U * 1024U) { throw format_error{"invalid engine sample length"}; }
  auto &sample{samples.at(0)}; loops[0]->cursor = loops[0]->cursor * length / sample.size();
  sample = resample(original_engine,length); apply_gain(sample,interpolate(gain,average)); return true;
}
bool mixer::mix_voice(std::span<uint8_t> output,voice &source,bool loop) {
  auto const &sample{samples.at(source.sample)}; auto const shift{source.shift > 0 ? source.shift & 31 : 0}; size_t offset{0};
  for(;;) {
    if(source.cursor > sample.size()) { throw format_error{"audio cursor outside sample"}; }
    auto const remaining{sample.size() - source.cursor}, n{std::min(remaining,output.size() - offset)};
    for(size_t i{0}; i < n; ++i) { output[offset + i] = static_cast<uint8_t>(output[offset + i] + (signed_byte(sample[source.cursor + i]) >> shift)); }
    offset += n;
    if(n < remaining) { source.cursor += n; return false; }
    if(!loop) { return true; }
    source.cursor = 0; if(offset >= output.size()) { return false; }
  }
}
mixer::mixer(game_data const &data) : mixer{load_samples(data), load_curve(data.image, 0x462b10, 6), load_curve(data.image, 0x462b28, 5)} {}

void mixer::request(uint32_t const sample, int32_t const shift) {
  if((flags & 5) != 5 || sample >= 17 || !samples.contains(sample) || queue.size() >= 6 || (requested & (1U << sample))) {
    return;
  }
  requested |= 1U << sample;
  queue.insert(queue.begin(), voice{sample, 0, shift, sample == 5 ? 2 : sample == 6 || sample == 7 ? 1 : 0});
}
bool mixer::update_engine(int32_t left, int32_t right) {
  auto const average{narrow32(int64_t{left} + right) >> 1};
  if(std::abs(int64_t{engine_average} - average) < 5) {
    return true;
  }
  engine_average = average;
  if(average < 1 || !loops[0]) {
    return false;
  }
  auto const factor{interpolate(pitch, std::max(left, right))};
  if(factor <= 0) {
    throw format_error{"invalid engine pitch factor"};
  }
  auto const length{static_cast<size_t>(int64_t{static_cast<int32_t>(original_engine.size())} * 16384 / factor)};
  if(!length || length > 4U * 1024U * 1024U) {
    throw format_error{"invalid engine sample length"};
  }
  auto &sample{samples.at(0)};
  loops[0]->cursor = loops[0]->cursor * length / sample.size();
  sample = resample(original_engine, length);
  apply_gain(sample, interpolate(gain, average));
  return true;
}
bool mixer::mix_voice(std::span<uint8_t> output, voice &source, bool loop) {
  auto const &sample{samples.at(source.sample)};
  auto const shift{source.shift > 0 ? source.shift & 31 : 0};
  size_t offset{0};
  for(;;) {
    if(source.cursor > sample.size()) {
      throw format_error{"audio cursor outside sample"};
    }
    auto const remaining{sample.size() - source.cursor};
    auto const n{std::min(remaining, output.size() - offset)};
    for(size_t i{0}; i < n; ++i) {
      output[offset + i] = static_cast<uint8_t>(output[offset + i] + (signed_byte(sample[source.cursor + i]) >> shift));
    }
    offset += n;
    if(n < remaining) {
      source.cursor += n;
      return false;
    }
    if(!loop) {
      return true;
    }
    source.cursor = 0;
    if(offset >= output.size()) {
      return false;
    }
  }
}
void mixer::mix(uint32_t const identity, std::span<uint8_t> output, mix_state const &s) {
  if((flags & 5) != 5 || !identity || identity == previous) {
    return;
  }
  previous = identity;
  requested = 0;
  std::ranges::fill(output, 128);
  if(delay > 0) {
    --delay;
    return;
  }
  if(!s.running || !s.time_scale) {
    return;
  }
  if((s.options & 0x8000) || s.health < 1) {
    flags &= ~1U;
    ++stops;
    return;
  }
  if((flags & 2) && update_engine(s.left, s.right) && loops[0]) {
    mix_voice(output, *loops[0], true);
  }
  for(int n{4}; n > 0; --n) {
    if((s.warnings & (1 << n)) && loops[static_cast<size_t>(n)]) {
      mix_voice(output, *loops[static_cast<size_t>(n)], true);
      break;
    }
  }
  for(auto it{queue.begin()}; it != queue.end();) {
    if(it->delay > 0) { --it->delay; ++it; } else if(mix_voice(output,*it,false)) { ++finished; it = queue.erase(it); } else { ++it; }
  }
}
void mixer::cycle_options() {
  if(!(flags & 4)) { return; }
  if(!(flags & 3)) { flags |= 1; if(!original_engine.empty()) { flags |= 2; } } else if(flags & 2) { flags &= ~2U; } else { flags &= ~1U; }
}

} // namespace flanker::audio
