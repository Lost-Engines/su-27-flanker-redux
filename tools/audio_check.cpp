#include <cstdlib>
#include <iostream>
#include <memory>
#include "audio/mixer.h"

int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::read_file;
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_audio_check FIXTURES"};
    }
    auto const file{read_file(argv[1], 128U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "MIX1") {
      throw format_error{"not a MIX1 fixture"};
    }
    std::unique_ptr<flanker::audio::mixer> m;
    size_t frames{0};
    size_t sequences{0};
    size_t requests{0};
    size_t primitives{0};
    while(r.remaining()) {
      auto const op{r.read<uint8_t>()};
      if(op == 0) {
        flanker::audio::sample_bank bank;
        auto const count{r.read<uint32_t>()};
        if(count > 17) {
          throw format_error{"invalid sample count"};
        }
        for(uint32_t i{0}; i < count; ++i) {
          auto const n{r.read<uint32_t>()};
          auto const size{r.read<uint32_t>()};
          auto const b{r.take(size)};
          bank.emplace(n, bytes{b.begin(), b.end()});
        }
        std::array<flanker::audio::curve, 2> curves;
        for(auto &c : curves) {
          auto const n{r.read<uint32_t>()};
          if(n > 32) {
            throw format_error{"oversized sound curve"};
          }
          for(uint32_t i{0}; i < n; ++i) {
            c.push_back({r.read<int16_t>(), r.read<int16_t>()});
          }
        }
        m = std::make_unique<flanker::audio::mixer>(std::move(bank), std::move(curves[0]), std::move(curves[1]));
        ++sequences;
      } else if(op == 4) {
        auto const kind{r.read<int32_t>()};
        auto const argument{r.read<int32_t>()};
        auto const input{r.take(r.read<uint32_t>())};
        auto const expected{r.take(r.read<uint32_t>())};
        bytes result;
        if(kind == 0) {
          result = flanker::audio::normalise(input);
        } else if(kind == 1) {
          auto const table{flanker::audio::gain_table(argument)};
          for(auto v : input) {
            result.push_back(table[v]);
          }
        } else if(kind == 2 && argument >= 0) {
          result = flanker::audio::resample(input, static_cast<size_t>(argument));
        } else {
          throw format_error{"unknown sample operation"};
        }
        if(result.size() != expected.size() || !std::equal(result.begin(), result.end(), expected.begin())) {
          throw format_error{"audio primitive differs in case " + std::to_string(primitives)};
        }
        ++primitives;
      } else if(!m) {
        throw format_error{"missing mixer setup"};
      } else if(op == 1) {
        m->engine_average = r.read<int32_t>();
        m->delay = r.read<int32_t>();
      } else if(op == 2) {
        m->flags = r.read<uint32_t>();
        auto const n{r.read<uint32_t>()};
        m->request(n, r.read<int32_t>());
        ++requests;
      } else if(op == 3) {
        m->flags = r.read<uint32_t>();
        auto const identity{r.read<uint32_t>()};
        auto const size{r.read<uint32_t>()};
        std::array<int32_t, 8> state;
        for(auto &v : state) {
          v = r.read<int32_t>();
        }
        auto const seed{r.take(size)};
        bytes output{seed.begin(), seed.end()};
        auto const expected{r.take(r.read<uint32_t>())};
        m->mix(identity, output, {state[0], state[1], static_cast<uint16_t>(state[2]), state[3], state[4], state[5], static_cast<uint16_t>(state[6])});
        bytes actual;
        auto const word{[&](int64_t v){
          for(int i{0}; i < 4; ++i) {
            actual.push_back(static_cast<uint8_t>(static_cast<uint64_t>(v) >> (i * 8)));
          }
        }};
        word(m->flags);
        word(m->requested);
        word(m->previous);
        word(m->delay);
        word(m->engine_average);
        word(m->stops);
        word(m->finished);
        word(static_cast<int64_t>(m->samples.at(0).size()));
        actual.insert(actual.end(), m->samples.at(0).begin(), m->samples.at(0).end());
        word(static_cast<int64_t>(m->queue.size()));
        for(auto const &v : m->queue) {
          word(v.sample);
          word(static_cast<int64_t>(v.cursor));
          word(v.shift);
          word(v.delay);
        }
        for(auto const &v : m->loops) {
          word(v ? static_cast<int64_t>(v->cursor) : -1);
        }
        actual.insert(actual.end(), output.begin(), output.end());
        if(actual.size() != expected.size() || !std::equal(actual.begin(), actual.end(), expected.begin())) {
          size_t at{0};
          while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
            ++at;
          }
          std::cerr << "sequence " << sequences << " frame " << frames << " differs at byte " << at << '\n';
          return EXIT_FAILURE;
        }
        ++frames;
      } else {
        throw format_error{"unknown mixer operation"};
      }
    }
    std::cout << sequences << " continuous mixer sequences, " << frames << " blocks, " << requests << " requests and " << primitives << " sample operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
