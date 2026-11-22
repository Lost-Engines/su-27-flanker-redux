#include "session_protocol.h"
#include <algorithm>
#include "math/fixed.h"
#include "datagram.h"

namespace flanker::network {
namespace {
std::array<uint8_t, 6> constexpr marker{4, 0, 0xd1, 0xd3, 0x32, 0x37};
size_t constexpr capacity{maximum_datagram_size - datagram_header_size};
template<typename T> void write(bytes &out, T value) {
  for(size_t i{0}; i < sizeof(T); ++i) {
    out.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8)));
  }
}
void append_message(bytes &out, uint16_t identifier, std::span<uint8_t const> body) {
  out.insert(out.end(), marker.begin(), marker.end());
  write(out, identifier);
  out.insert(out.end(), body.begin(), body.end());
}
}

bool find_session_marker(binary_reader &input) {
  while(input.remaining() > 6) {
    auto probe{input};
    auto const size{probe.read<uint16_t>()};
    auto const tag{probe.take(4)};
    if(std::equal(tag.begin(), tag.end(), marker.begin() + 2)) {
      input.take(2);
      input.take(size);
      return true;
    }
    input.take(1);
  }
  return false;
}
bytes session_message(uint32_t const timestamp, uint16_t const identifier, std::span<uint8_t const> const body) {
  if(body.size() > capacity - 12) {
    throw format_error{"session message exceeds datagram capacity"};
  }
  bytes result;
  write(result, timestamp);
  append_message(result, identifier, body);
  return result;
}
void session_outbox::prepare(bool const reliable) {
  auto const &out{buffers[reliable ? 0 : 1]};
  if(!out.empty() && capacity - out.size() < 100) {
    flush();
  }
}
void session_outbox::append(bool const reliable, uint32_t const timestamp, uint16_t const identifier, std::span<uint8_t const> const body) {
  if(body.size() > capacity - 12) {
    throw format_error{"session message exceeds datagram capacity"};
  }
  auto &out{buffers[reliable ? 0 : 1]};
  // The original flushes when fewer than 100 bytes remain. Also ensure a large
  // individual message fits, rather than taking its unchecked overflow path.
  if(!out.empty() && (capacity - out.size() < 100 || body.size() + 8 > capacity - out.size())) {
    flush();
  }
  if(out.empty()) {
    write(out, timestamp);
  }
  append_message(out, identifier, body);
}
void session_outbox::flush() {
  bool sent{false};
  for(size_t i{0}; i < buffers.size(); ++i) {
    if(buffers[i].empty()) {
      continue;
    }
    if(!send) {
      throw format_error{"session transport is not connected"};
    }
    send(session_packet{buffers[i], 255, i == 0});
    buffers[i].clear();
    sent = true;
  }
  if(!sent && service) {
    service();
  }
}
void session_clock::initialise() {
  e.put<uint8_t>(a, 0);
  for(uint32_t i{1}; i < 17; ++i) {
    e.put<uint8_t>(a + i, 0);
  }
  for(auto offset : {0x11U, 0x15U, 0x19U, 0x21U, 0x25U, 0x29U, 0x2dU, 0x31U}) {
    e.put(a + offset, 0);
  }
}
void session_clock::receive(uint32_t const timestamp, uint32_t const received_at) {
  auto const difference{narrow32(int64_t{received_at} - timestamp)};
  e.put(a + 0x2d, difference);
  e.put<uint32_t>(a + 0x31, timestamp);
  e.put(a + 0x25, divide(narrow32(int64_t{difference} * 16), 1000));
  e.put<uint32_t>(a + 0x29, (timestamp << 4) / 1000);
  auto const flags{e.get<uint8_t>(a)};
  if((flags & 0x44) && !(flags & 2) && (difference < -300 || difference > 300)) {
    request();
  }
}
void session_clock::send_clock(uint8_t const command, uint8_t const recipient) {
  if(!send) {
    throw format_error{"session clock transport is not connected"};
  }
  bytes body{command};
  auto const now{e.get<uint32_t>(0x462b88)};
  write(body, now);
  send(session_packet{session_message(now, 0xf000, body), recipient, false});
}
void session_clock::broadcast() {
  if(!(e.get<uint8_t>(a) & 4)) {
    return;
  }
  auto const now{e.get<uint32_t>(0x462b88)};
  if(now - e.get<uint32_t>(0x4643f0) < 300) {
    return;
  }
  e.put<uint32_t>(0x4643f0, now);
  if(e.get<uint8_t>(a) & 1) {
    send_clock(9, 255);
  }
}
void session_clock::request() {
  auto const now{e.get<uint32_t>(0x462b88)};
  if(now - e.get<uint32_t>(a + 0x21) < 1200) {
    return;
  }
  e.put<uint32_t>(a + 0x21, now);
  if(e.get<uint8_t>(a) & 1) {
    send_clock(24, 0);
  }
}
void session_clock::reply(uint8_t const recipient) {
  if(e.get<uint8_t>(a) & 1) {
    send_clock(25, recipient);
  }
}
void session_clock::accept(uint32_t const remote_time) {
  if(!platform_time || !set_time) {
    throw format_error{"session clock adjustment is not connected"};
  }
  if(platform_time() - e.get<uint32_t>(0x4643f4) < 1200) {
    return;
  }
  e.put<uint32_t>(0x4643f4, platform_time());
  auto const now{e.get<uint32_t>(0x462b88)};
  auto const elapsed{narrow32(int64_t{now} - e.get<uint32_t>(a + 0x21))};
  if(elapsed > 1000) {
    return;
  }
  auto const correction{std::clamp(narrow32(int64_t{elapsed >> 1} - now + remote_time), -500, 500)};
  set_time(now + static_cast<uint32_t>(correction));
}

} // namespace flanker::network
