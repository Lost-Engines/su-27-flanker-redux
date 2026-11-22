#include <cstdlib>
#include <iostream>
#include "network/session_protocol.h"
#include "resources/game_data.h"

int main(int argc,char **argv) {
  using flanker::address_space;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;

  using flanker::network::find_session_marker;
  using flanker::network::session_clock;
  using flanker::network::session_outbox;
  using flanker::network::session_packet;
   size_t count{0};
  try {
    if(argc != 3) { throw std::invalid_argument{"usage: flanker_session_protocol_check ASSETS FIXTURE"}; }
    game_data const data{argv[1]}; auto const raw{read_file(argv[2])}; binary_reader in{binary_view{raw}};
    if(in.read<uint32_t>() != 0x31505353) { throw format_error{"not an SSP1 fixture"}; }
    auto blob{[&]{ auto const size{in.read<uint32_t>()}; auto const part{in.take(size)}; return bytes(part.begin(),part.end()); }};
    std::vector<session_packet> sent; uint32_t serviced{0}; session_outbox outbox;
    outbox.send = [&](auto const &packet){ sent.push_back(packet); }; outbox.service = [&]{ ++serviced; };
    auto check_packets{[&]{
      std::vector<session_packet> expected; auto const n{in.read<uint32_t>()};
      for(uint32_t i{0}; i < n; ++i) { auto const peer{in.read<uint32_t>()},reliable{in.read<uint32_t>()}; expected.push_back({blob(),static_cast<uint8_t>(peer),reliable != 0}); }
      if(expected != sent || in.read<uint32_t>() != serviced) { throw format_error{"session packet/order mismatch"}; }
    }};
    while(in.remaining()) {
      sent.clear();
      serviced = 0;
      auto const operation{in.read<uint32_t>()};
      if(operation < 6) {
        auto const stamp{in.read<uint32_t>()};
        auto const metadata{in.read<uint32_t>()};
        auto const peer{in.read<uint32_t>()};
        auto const wall{in.read<uint32_t>()};
        address_space e{data.image};
        std::map<uint32_t, bytes> expected;
        for(auto const [p, size] : std::array<std::pair<uint32_t, size_t>, 4>{{{0x482860, 53}, {0x462b88, 4}, {0x4643f0, 4}, {0x4643f4, 4}}}) {
          auto const before{in.take(size)};
          auto const after{in.take(size)};
          e.blocks.emplace(p, bytes(before.begin(), before.end()));
          expected.emplace(p, bytes(after.begin(), after.end()));
        }
        session_clock clock{e}; uint32_t wall_calls{0}; std::vector<uint32_t> adjustments;
        clock.send = outbox.send; clock.platform_time = [&]{ return wall + wall_calls++; }; clock.set_time = [&](auto value){ adjustments.push_back(value); };
        switch(operation) {
        case 0:
          clock.initialise();
          break;
        case 1:
          clock.receive(stamp, metadata);
          break;
        case 2:
          clock.broadcast();
          break;
        case 3:
          clock.request();
          break;
        case 4:
          clock.reply(static_cast<uint8_t>(peer));
          break;
        case 5:
          clock.accept(stamp);
          break;
        }
        if(e.blocks != expected) {
          throw format_error{"session clock state mismatch"};
        }
        check_packets();
        auto const n{in.read<uint32_t>()};
        std::vector<uint32_t> expected_adjustments;
        for(uint32_t i{0}; i < n; ++i) {
          expected_adjustments.push_back(in.read<uint32_t>());
        }
        if(adjustments != expected_adjustments || wall_calls != in.read<uint32_t>()) {
          throw format_error{"clock correction mismatch"};
        }
        if(e.blocks != expected) { throw format_error{"session clock state mismatch"}; }
        check_packets(); auto const n{in.read<uint32_t>()}; std::vector<uint32_t> expected_adjustments;
        for(uint32_t i{0}; i < n; ++i) { expected_adjustments.push_back(in.read<uint32_t>()); }
        if(adjustments != expected_adjustments || wall_calls != in.read<uint32_t>()) { throw format_error{"clock correction mismatch"}; }
      } else if(operation == 6) {
        auto const message{blob()}; binary_reader message_reader{binary_view{message}}; message_reader.take(in.read<uint32_t>());
        bool const result{find_session_marker(message_reader)}; auto const expected{in.read<uint32_t>()},position{in.read<uint32_t>()};
        if(result != (expected != 0) || message_reader.position() != position) { throw format_error{"marker scan mismatch"}; }
      } else if(operation == 7) {
        auto const flush{in.read<uint32_t>()},reliable{in.read<uint32_t>()},stamp{in.read<uint32_t>()}; auto const id{in.read<uint16_t>()}; auto const body{blob()};
        if(flush) { outbox.flush(); } else { outbox.append(reliable != 0,stamp,id,body); }
        check_packets(); auto const first{blob()},second{blob()};
        if(first != outbox.pending(true) || second != outbox.pending(false)) { throw format_error{"session pending bytes mismatch"}; }
      } else { throw format_error{"unknown session fixture operation"}; }
      ++count;
    }
    std::cout << count << " native session timing, framing and buffering checks passed\n";
  } catch(std::exception const &error) { std::cerr << "session case " << count << ": " << error.what() << '\n'; return EXIT_FAILURE; }
}
