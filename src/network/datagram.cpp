#include "datagram.h"
#include <algorithm>
#include "io/crc16.h"

namespace flanker::network {

bytes encode_datagram(datagram const &packet) {
  if(packet.payload.size() > maximum_datagram_size - datagram_header_size) {
    throw format_error{"network payload exceeds datagram capacity"};
  }
  auto const size{static_cast<uint16_t>(packet.payload.size() + datagram_header_size)};
  bytes output(size);
  output[0] = 0xab;
  output[1] = packet.delivery;
  output[2] = static_cast<uint8_t>(packet.kind);
  output[5] = packet.references;
  auto const word{[&](size_t at, uint16_t value){
    output[at] = static_cast<uint8_t>(value);
    output[at + 1] = static_cast<uint8_t>(value >> 8);
  }};
  word(3, packet.sequence);
  word(6, crc16(packet.payload));
  word(8, size);
  word(10, static_cast<uint16_t>(~size));
  std::ranges::copy(packet.payload, output.begin() + datagram_header_size);
  return output;
}

std::optional<datagram> decode_datagram(std::span<uint8_t const> const data) {
  if(data.size() < datagram_header_size || data.size() > maximum_datagram_size || data[0] != 0xab) {
    return std::nullopt;
  }
  binary_view const input{data};
  auto const size{input.read<uint16_t>(8)};
  if(size != data.size() || input.read<uint16_t>(10) != static_cast<uint16_t>(~size)) {
    return std::nullopt;
  }
  auto const body{data.subspan(datagram_header_size)};
  // The original skips checksum validation for a header-only packet.
  if(!body.empty() && input.read<uint16_t>(6) != crc16(body)) {
    return std::nullopt;
  }
  return datagram{data[1], static_cast<packet_kind>(data[2]), input.read<uint16_t>(3), data[5], bytes(body.begin(), body.end())};
}

} // namespace flanker::network
