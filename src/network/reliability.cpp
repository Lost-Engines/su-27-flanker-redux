#include "reliability.h"

namespace flanker::network {

bool duplicate_window::observe(uint16_t const sequence) {
  if(sequence >= 1024) {
    return false;
  }
  auto const group{static_cast<size_t>(sequence >> 5)};
  auto const bit{1U << (sequence & 31)};
  bool const first{(words[group] & bit) == 0};
  if(first) {
    words[group] |= bit;
  }
  words[group ^ 16] = 0;
  return first;
}

void pending_packets::add(uint16_t const sequence, uint32_t const now) {
  packets.insert(packets.begin(), pending_packet{sequence, now, 0});
}
bool pending_packets::acknowledge(uint16_t const sequence) {
  if(packets.empty()) {
    return false;
  }
  if(packets.front().sequence == sequence) {
    packets.erase(packets.begin());
    return true;
  }
  // 0x4482d3 clears EAX, then compares the acknowledgement with AX rather than
  // each node's sequence. Nonzero acknowledgements cannot remove an older node.
  if(sequence == 0 && packets.size() > 1) {
    packets.erase(packets.begin() + 1);
    return true;
  }
  return false;
}
retry_batch pending_packets::retry(uint32_t const now) {
  retry_batch result;
  for(auto &packet : packets) {
    if(now - packet.sent_at <= 1000) {
      continue;
    }
    if(packet.retries > 50) {
      result.failed_sequence = packet.sequence;
      break;
    }
    result.sequences.push_back(packet.sequence);
    packet.sent_at = now;
    ++packet.retries;
  }
  return result;
}

} // namespace flanker::network
