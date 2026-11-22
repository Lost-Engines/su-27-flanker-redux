#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "network/datagram.h"

int main(int argc, char **argv) {
  using flanker::binary_view;
  using flanker::format_error;
  using flanker::read_file;
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_datagram_check FIXTURE"};
    }
    auto const bytes{read_file(argv[1])};
    binary_view const input{bytes};
    if(bytes.size() < 4 || input.read<uint32_t>(0) != 0x31544744) {
      throw format_error{"not a DGT1 datagram fixture"};
    }
    size_t offset{4};
    size_t encoded{0};
    size_t decoded{0};
    while(offset < bytes.size()) {
      auto const operation{input.read<uint32_t>(offset)};
      auto const size{input.read<uint32_t>(offset + 4)};
      offset += 8;
      auto const raw{input.range(offset, size)};
      offset += size;
      if(operation == 0) {
        auto const packet{flanker::network::decode_datagram(raw)};
        auto const accepted{input.read<uint8_t>(offset++)};
        if(packet.has_value() != bool{accepted != 0}) {
          throw format_error{"native datagram acceptance mismatch at " + std::to_string(decoded)};
        }
        if(packet && (packet->delivery != raw[1] || static_cast<uint8_t>(packet->kind) != raw[2] || packet->sequence != binary_view{raw}.read<uint16_t>(3) || packet->references != raw[5] || !std::ranges::equal(packet->payload, raw.subspan(12)))) {
          throw format_error{"datagram field mismatch"};
        }
        ++decoded;
      } else if(operation == 1) {
        binary_view const fields{raw};
        flanker::network::datagram packet{fields.read<uint8_t>(0), static_cast<flanker::network::packet_kind>(fields.read<uint8_t>(1)), fields.read<uint16_t>(2), fields.read<uint8_t>(4), flanker::bytes(raw.begin() + 5, raw.end())};
        auto const result{flanker::network::encode_datagram(packet)};
        // The length word precedes the native datagram bytes.
        auto const length{input.read<uint32_t>(offset)};
        offset += 4;
        if(!std::ranges::equal(result, input.range(offset, length))) {
          throw format_error{"native datagram encoding mismatch at " + std::to_string(encoded)};
        }
        offset += length;
        ++encoded;
      } else {
        throw format_error{"unknown datagram fixture operation"};
      }
    }
    std::cout << encoded << " encoded datagrams and " << decoded << " receive decisions matched original code\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
