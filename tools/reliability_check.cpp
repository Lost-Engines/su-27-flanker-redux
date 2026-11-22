#include <cstdlib>
#include <iostream>
#include "io/binary.h"
#include "network/reliability.h"

int main(int argc, char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::format_error;
  using flanker::read_file;
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_reliability_check FIXTURE"};
    }
    auto const bytes{read_file(argv[1])};
    binary_reader input{binary_view{bytes}};
    if(input.read<uint32_t>() != 0x314c524e) {
      throw format_error{"not an NRL1 reliability fixture"};
    }
    size_t count{0};
    while(input.remaining()) {
      auto const operation{input.read<uint32_t>()};
      if(operation == 0) {
        flanker::network::duplicate_window window;
        for(auto &v : window.words) {
          v = input.read<uint32_t>();
        }
        auto const sequence{input.read<uint16_t>()};
        auto const expected{input.read<uint8_t>()};
        if(window.observe(sequence) != (expected != 0)) {
          throw format_error{"native duplicate decision mismatch"};
        }
        for(auto v : window.words) {
          if(v != input.read<uint32_t>()) {
            throw format_error{"native duplicate window mismatch"};
          }
        }
      } else if(operation == 1 || operation == 2) {
        flanker::network::pending_packets queue;
        auto const n{input.read<uint32_t>()};
        for(uint32_t i{0}; i < n; ++i) {
          queue.packets.push_back({input.read<uint16_t>(), input.read<uint32_t>(), input.read<uint32_t>()});
        }
        if(operation == 1) {
          auto const sequence{input.read<uint16_t>()};
          auto const removed{input.read<uint8_t>()};
          if(queue.acknowledge(sequence) != (removed != 0)) {
            throw format_error{"native acknowledgement mismatch"};
          }
        } else {
          auto const now{input.read<uint32_t>()};
          auto const result{queue.retry(now)};
          auto const sent{input.read<uint32_t>()};
          if(result.sequences.size() != sent) {
            throw format_error{"native retry count mismatch"};
          }
          for(auto sequence : result.sequences) {
            if(sequence != input.read<uint16_t>()) {
              throw format_error{"native retry order mismatch"};
            }
          }
          auto const failed{input.read<int32_t>()};
          if((result.failed_sequence ? int{*result.failed_sequence} : -1) != failed) {
            throw format_error{"native retry exhaustion mismatch"};
          }
        }
        if(queue.packets.size() != input.read<uint32_t>()) {
          throw format_error{"native pending count mismatch"};
        }
        for(auto const &p : queue.packets) {
          if(p.sequence != input.read<uint16_t>() || p.sent_at != input.read<uint32_t>() || p.retries != input.read<uint32_t>()) {
            throw format_error{"native pending packet mismatch"};
          }
        }
      } else {
        throw format_error{"unknown reliability fixture operation"};
      }
      ++count;
    }
    std::cout << count << " reliability decisions and complete states matched original code\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
