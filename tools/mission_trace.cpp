#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include "audio/mission_audio.h"
#include "simulation/detail/mission_runtime_state.h"

namespace flanker::simulation {
struct mission_probe { static auto &state(mission_runtime &run) {
  return *run.state;
} };
}

namespace {
void word(std::ostream &out,uint32_t v) {
  for(int j{0}; j < 4; ++j) { out.put(static_cast<char>(v >> (j * 8))); }
}
void raw(std::ostream &out,std::span<uint8_t const> data) {
  out.write(reinterpret_cast<char const *>(data.data()),static_cast<std::streamsize>(data.size()));
}
void blob(std::ostream &out,std::span<uint8_t const> data) {
  word(out,static_cast<uint32_t>(data.size()));
  raw(out,data);
}
void block(std::ostream &out,uint32_t p,std::span<uint8_t const> data) {
  word(out,p);
  blob(out,data);
}
void audio_events(std::ostream &out,std::span<flanker::simulation::runtime_event const> events) {
  using kind = flanker::simulation::runtime_event::kind;
  std::vector<std::array<uint32_t,3>> selected;
  for(auto const &event : events) {
    if(event.type == kind::sound) { selected.push_back({0,static_cast<uint32_t>(event.values[0]),static_cast<uint32_t>(event.values[1])}); } else if(event.type == kind::sound_start) { selected.push_back({1,0,0}); } else if(event.type == kind::settings && event.values[0] == 0) { selected.push_back({2,0,0}); }
  }
}
void raw(std::ostream &out, std::span<uint8_t const> data) {
  out.write(reinterpret_cast<char const *>(data.data()), static_cast<std::streamsize>(data.size()));
}
void blob(std::ostream &out, std::span<uint8_t const> data) {
  word(out, static_cast<uint32_t>(data.size()));
  raw(out, data);
}
void block(std::ostream &out, uint32_t p, std::span<uint8_t const> data) {
  word(out, p);
  blob(out, data);
}
void audio_events(std::ostream &out, std::span<flanker::simulation::runtime_event const> events) {
  using kind = flanker::simulation::runtime_event::kind;
  std::vector<std::array<uint32_t, 3>> selected;
  for(auto const &event : events) {
    if(event.type == kind::sound) {
      selected.push_back({0, static_cast<uint32_t>(event.values[0]), static_cast<uint32_t>(event.values[1])});
    } else if(event.type == kind::sound_start) {
      selected.push_back({1, 0, 0});
    } else if(event.type == kind::settings && event.values[0] == 0) {
      selected.push_back({2, 0, 0});
    }
  }
  word(out, static_cast<uint32_t>(selected.size()));
  for(auto const &event : selected) {
    for(auto v : event) {
      word(out, v);
    }
  }
}
void audio_state(std::ostream &out, flanker::audio::mission_audio const &audio) {
  auto const &mix{audio.mixing_state()};
  for(auto v : {mix.flags, mix.requested, mix.previous, static_cast<uint32_t>(mix.delay), static_cast<uint32_t>(mix.engine_average), mix.stops, mix.finished, static_cast<uint32_t>(audio.mixed_blocks()), static_cast<uint32_t>(audio.options())}) {
    word(out, v);
  }
  blob(out, mix.samples.contains(0) ? std::span<uint8_t const>{mix.samples.at(0)} : std::span<uint8_t const>{});
  word(out, static_cast<uint32_t>(mix.queue.size()));
  for(auto const &v : mix.queue) {
    word(out, v.sample);
    word(out, static_cast<uint32_t>(v.cursor));
    word(out, static_cast<uint32_t>(v.shift));
    word(out, static_cast<uint32_t>(v.delay));
  }
  for(auto const &v : mix.loops) {
    word(out, v ? static_cast<uint32_t>(v->cursor) : UINT32_MAX);
  }
}
} // anonymous namespace
int main(int argc,char **argv) {
  try {
    if(argc < 5 || argc > 7) {
      std::cerr << "Usage: flanker_mission_trace ASSETS MISSION TICKS OUTPUT [--replay] [--audio]\n";
      return 2;
    }
    bool replay{false};
    bool sound{false};
    for(int i{5}; i < argc; ++i) {
      if(std::string{argv[i]} == "--replay") { replay = true; } else if(std::string{argv[i]} == "--audio") { sound = true; } else { throw flanker::format_error{"unknown mission trace option"}; }
    }
    auto const scenario{flanker::decode_mission(flanker::read_file(argv[2]))};
    flanker::game_data data{argv[1], replay && scenario.format == "FM10"};
    flanker::simulation::mission_runtime run{data, scenario, replay};
    std::unique_ptr<flanker::audio::mission_audio> audio;
    auto const initial_events{run.take_events()};
    if(sound) {
      audio = std::make_unique<flanker::audio::mission_audio>(data);
      audio->update(run.presentation_state(), initial_events, false);
    }
    int const ticks{std::stoi(argv[3])};
    if(ticks < 0) {
      throw flanker::format_error{"negative trace duration"};
    }
    std::ofstream out{argv[4], std::ios::binary};
    out.write(sound ? "MRT4" : replay ? "MRT3" : "MRT2", 4);
    if(replay || sound) {
      blob(out, replay ? std::span<uint8_t const>{scenario.recording} : std::span<uint8_t const>{});
    }
    auto const &e{run.world()};
    word(out, static_cast<uint32_t>(e.blocks.size()));
    for(auto const &[p, b] : e.blocks) {
      block(out, p, b);
    }
    auto &s{flanker::simulation::mission_probe::state(run)};
    word(out,s.guard); word(out,static_cast<uint32_t>(s.scenery.cells.size()));
    for(auto const &[key,p] : s.scenery.cells) { word(out,key[0]); word(out,key[1]); word(out,p); }
    if(audio) { audio_events(out,initial_events); audio_state(out,*audio); }
    std::vector<std::array<uint32_t,2>> allocations; auto allocate{s.e.allocate};
    s.e.allocate = [&](size_t size){ auto const p{allocate(size)}; allocations.push_back({p,static_cast<uint32_t>(size)}); return p; };
    for(int i{0}; i < ticks; ++i) {
      allocations.clear();
      for(int j{0}; j < 8; ++j) {
        run.step();
      }
      auto const events{run.take_events()};
      std::map<uint32_t, flanker::bytes> selected;
      for(auto const &[p, n] : std::array<std::array<uint32_t, 2>, 9>{{{0x462a30, 24}, {0x462b70, 4}, {0x463818, 0x508}, {0x4645dc, 36}, {0x4654e8, 2}, {0x465760, 12}, {0x464450, 4}, {0x481b58, 0x58c}, {0x482450, 0x408}}}) {
        flanker::bytes b(n);
        for(uint32_t j{0}; j < n; ++j) {
          b[j] = e.get<uint8_t>(p + j);
        }
        selected.emplace(p, std::move(b));
      }
      for(auto const &[p, b] : e.blocks) {
        if(p >= 0x20000000) {
          selected.emplace(p, b);
        }
      }
      word(out, static_cast<uint32_t>(allocations.size()));
      for(auto const &a : allocations) {
        word(out, a[0]);
        word(out, a[1]);
      }
      word(out, static_cast<uint32_t>(selected.size()));
      for(auto const &[p, b] : selected) {
        block(out, p, b);
      }
      if(audio) {
        audio_events(out, events);
        audio->update(run.presentation_state(), events, false);
        // A specified device cadence, independent of host audio or wall-clock scheduling.
        flanker::bytes pcm(static_cast<size_t>((int64_t{i} + 1) * 11025 / 16 - int64_t{i} * 11025 / 16));
        audio->render(pcm); blob(out,pcm); audio_state(out,*audio);
      }
    }
    if(!out) { throw flanker::format_error{"cannot write mission trace"}; } return EXIT_SUCCESS;
  } catch(std::exception const &error) { std::cerr << error.what() << '\n'; return EXIT_FAILURE; }
}
