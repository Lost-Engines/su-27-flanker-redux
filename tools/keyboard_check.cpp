#include <cstdlib>
#include <iostream>
#include "flight/keyboard.h"

int main(int argc, char **argv) {
  using flanker::address_space;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::data_tables;
  using flanker::format_error;
  using flanker::read_file;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_keyboard_check EXECUTABLE FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    auto const file{read_file(argv[2], 512U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "KBD1") {
      throw format_error{"not a KBD1 fixture"};
    }
    size_t cases{0};
    while(r.remaining()) {
      auto const size{r.read<uint32_t>()};
      auto const expected_size{r.read<uint32_t>()};
      auto const event_count{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}};
      auto const expected{r.take(expected_size)};
      auto const code{input.read<uint32_t>()};
      auto const count{input.read<uint32_t>()};
      address_space e{image};
      for(uint32_t i{0}; i < count; ++i) {
        auto const p{input.read<uint32_t>()};
        auto const n{input.read<uint32_t>()};
        auto const b{input.take(n)};
        e.blocks.emplace(p, bytes{b.begin(), b.end()});
      }
      input.done();
      using event = std::array<uint32_t, 3>;
      std::vector<event> events;
      std::vector<event> wanted;
      for(uint32_t i{0}; i < event_count; ++i) {
        event v;
        for(auto &n : v) {
          n = r.read<uint32_t>();
        }
        wanted.push_back(v);
      }
      auto const record{[&](uint32_t type, uint32_t a = 0, uint32_t b = 0){events.push_back({type, a, b});}};
      flanker::flight::keyboard k{e};
      k.system_key = [&](uint32_t code){record(1, code);};
      k.reload_payload = [&]{record(2);};
      k.jettison = [&]{
        record(3);
        return std::pair<uint16_t, int16_t>{0x16, 7};
      };
      k.refill_countermeasures = [&]{record(4);};
      k.sound_options = [&]{record(5);};
      k.calibrate = [&]{record(6);};
      k.smoke = [&]{record(7);};
      k.switch_camera = [&]{
        record(8);
        e.put<uint32_t>(0x465970, e.get<uint32_t>(0x46596c));
      };
      k.next_camera = [&](uint32_t p){record(9, p);};
      k.camera_key = [&](uint32_t p, uint8_t code){record(10, p, code);};
      k.lower_view = [&](uint8_t code){record(11, code);};
      k.event(code);
      k.latch();
      size_t offset{0};
      for(auto const &[p, b] : e.blocks) {
        for(size_t j{0}; j < b.size(); ++j, ++offset) {
          if(offset >= expected.size() || b[j] != expected[offset]) {
            std::cerr << "case " << cases << " code " << code << " differs at 0x" << std::hex << p + j << std::dec << " actual " << int{b[j]} << " expected " << (offset < expected.size() ? int{expected[offset]} : -1) << '\n';
            return EXIT_FAILURE;
          }
        }
      }
      if(events != wanted) {
        std::cerr << "case " << cases << " code " << code << " callback mismatch\n";
        for(auto const &v : events) {
          std::cerr << "got " << v[0] << ' ' << v[1] << ' ' << v[2] << '\n';
        }
        for(auto const &v : wanted) {
          std::cerr << "want " << v[0] << ' ' << v[1] << ' ' << v[2] << '\n';
        }
        return EXIT_FAILURE;
      }
      ++cases;
    }
    std::cout << cases << " complete keyboard states and callback sequences matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
