#pragma once
#include <optional>
#include "io/binary.h"

namespace flanker::network {

inline uint16_t constexpr default_port{10325};
inline size_t constexpr datagram_header_size{12};
inline size_t constexpr maximum_datagram_size{512};
enum class packet_kind : uint8_t {
  data,
  acknowledgement,
  join,
  peers,
  leave
};

struct datagram {
  uint8_t delivery{0};                                                         // Exactly 1 requests acknowledgement and duplicate filtering.
  packet_kind kind{packet_kind::data};
  uint16_t sequence{0};
  uint8_t references{0};                                                       // Original shared-send-buffer reference count, ignored on receipt.
  bytes payload;
};

bytes encode_datagram(datagram const &packet);
std::optional<datagram> decode_datagram(std::span<uint8_t const> data);

} // namespace flanker::network
