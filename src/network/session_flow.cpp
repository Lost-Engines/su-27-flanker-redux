#include "session_flow.h"
#include "datagram.h"
#include "render/actor_animation.h"

namespace flanker::network {
namespace {
void append(bytes &out, auto value) {
  for(size_t i{0}; i < sizeof(value); ++i) {
    out.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (8 * i)));
  }
}
class snapshot_batch {
public:
  snapshot_batch(address_space &e, uint8_t recipient, std::function<void(session_packet const &)> const &send)
    : e{e},
      recipient{recipient},
      send{send} {
    reset();
  }
  void message(uint16_t id, std::span<uint8_t const> body) {
    auto const message{session_message(0, id, body)};
    if(message.size() - 4 > 500 - data.size()) {
      flush();
      reset(true);
    }
    data.insert(data.end(), message.begin() + 4, message.end());
  }
  void threshold() {
    if(500 - data.size() < 100) {
      flush();
      reset(true);
    }
  }
  void flush() {
    if(!send) {
      throw format_error{"session transport is not connected"};
    }
    send({data, recipient, true});
  }
private:
  address_space &e;
  uint8_t recipient;
  std::function<void(session_packet const &)> const &send;
  bytes data;
  // The original refill helper writes the tick count, unlike the initial packet.
  void reset(bool refill = false) {
    data.clear();
    append(data, e.get<uint32_t>(refill ? 0x462b70 : 0x462b88));
  }
};
void guard(size_t count) {
  if(count > 65536) {
    throw format_error{"cyclic session snapshot list"};
  }
}
} // anonymous namespace
void session_flow::receive(uint8_t const sender, uint32_t const received_at, std::span<uint8_t const> const payload) {
  if(sender >= 16 || payload.size() > maximum_datagram_size - datagram_header_size) {
    throw format_error{"invalid session packet"};
  }
  e.put<uint32_t>(0x48287d, sender);
  binary_reader input{binary_view{payload}};
  clock.receive(input.read<uint32_t>(), received_at);
  while(find_session_marker(input)) {
    auto const id{input.read<uint16_t>()};
    if(id & 0xfff) {
      actors.receive(static_cast<uint8_t>(id >> 12), id, input);
    } else {
      commands.receive(input);
    }
  }
}
void session_flow::snapshot(uint8_t const peer) {
  snapshot_batch batch{e, peer, send};
  auto p{e.get<uint32_t>(0x46444c)};
  for(size_t n{0}; p; p = e.get<uint32_t>(p + 4), ++n) {
    guard(n);
    auto const a{e.get<uint32_t>(p)};
    bytes b{21};
    append(b, e.get<int16_t>(a + 0x7f));
    for(auto v : e.vector<int32_t>(a + 0x25)) {
      append(b, v);
    }
    append(b, e.get<int16_t>(a + 0x8d));
    append(b, e.get<uint8_t>(a + 18));
    batch.message(0xf000, b);
    batch.threshold();
  }
  p = e.get<uint32_t>(0x46285c);
  for(size_t n{0}; p; p = e.get<uint32_t>(p + 20), ++n) {
    guard(n);
    bytes b{17};
    for(auto v : e.vector<int32_t>(p)) {
      append(b, v);
    }
    for(auto offset : {14U, 12U, 16U, 18U}) {
      append(b, e.get<uint16_t>(p + offset));
    }
    batch.message(0xf000, b);
    batch.threshold();
  }
  p = e.get<uint32_t>(0x482450);
  for(size_t n{0}; p; p = e.get<uint32_t>(p + 8), ++n) {
    guard(n);
    if(e.get<uint32_t>(p + 0x87) & 0x80000 || !persistent_network_actor(actor_class(e, p))) {
      continue;
    }
    e.put<uint8_t>(p + 0xa1, 255);
    batch.message(e.get<uint16_t>(p + 16), codec.encode(p, network_layout(e, p)));
    batch.threshold();
  }
  batch.flush();
}
void session_flow::join_step(uint8_t const peer) {
  if(peer >= 16 || !service || !pending) {
    throw format_error{"session peer synchronisation is not connected"};
  }
  service();
  auto const phase{0x482861U + peer};
  if(e.get<uint8_t>(phase) == 1) {
    e.put<uint32_t>(0x482362, e.get<uint32_t>(0x462b70));
    bytes b{4};
    auto const header{e.read_bytes(0x482360, 39)};
    b.insert(b.end(), header.begin(), header.end());
    bytes name;
    auto const p{e.get<uint32_t>(0x464420)};
    if(p) {
      for(uint32_t i{0}; ; ++i) {
        if(i > 65535) {
          throw format_error{"oversized network mission name"};
        }
        auto const ch{e.get<uint8_t>(p + i)};
        if(!ch) {
          break;
        }
        name.push_back(ch);
      }
    }
    append(b, static_cast<uint16_t>(name.size()));
    b.insert(b.end(), name.begin(), name.end());
    snapshot_batch batch{e, peer, send};
    batch.message(0xf000, b);
    b = {5};
    auto const weather{e.read_bytes(0x465770, 52)};
    b.insert(b.end(), weather.begin(), weather.end());
    batch.message(0xf000, b);
    batch.flush();
    e.put<uint8_t>(phase, 2);
  }
  if(e.get<uint8_t>(phase) == 2 && !pending(peer)) {
    snapshot_batch batch{e, peer, send};
    batch.message(0xf000, std::array<uint8_t, 1>{3});
    batch.flush();
    e.put<uint8_t>(phase, 3);
  }
  if(e.get<uint8_t>(phase) == 3 && !pending(peer)) {
    snapshot(peer);
    e.put<uint8_t>(phase, 4);
  }
  if(e.get<uint8_t>(phase) == 4 && !pending(peer)) {
    snapshot_batch batch{e, peer, send};
    bytes time{9};
    append(time, e.get<uint32_t>(0x462b88));
    batch.message(0xf000, time);
    batch.message(0xf000, std::array<uint8_t, 1>{13});
    batch.flush();
    if(!schedule_contacts) {
      throw format_error{"session contact synchronisation is not connected"};
    }
    schedule_contacts(32, 160);
    e.put<uint8_t>(phase, 5);
  }
}
void session_flow::update() {
  if(!(e.get<uint8_t>(0x482860) & 4)) {
    return;
  }
  if(!peer_active) {
    throw format_error{"session peer state is not connected"};
  }
  for(uint8_t peer{1}; peer < 16; ++peer) {
    auto const phase{e.get<uint8_t>(0x482861 + peer)};
    if(!peer_active(peer)) {
      e.put<uint8_t>(0x482861 + peer, 0);
    } else if(phase && phase != 5) {
      join_step(peer);
    }
  }
  auto const flags{e.get<uint8_t>(0x482860)};
  auto const tick{e.get<uint32_t>(0x462b70)};
  auto const elapsed{e.get<uint32_t>(0x4646ac) - tick};
  if((flags & 64) || (elapsed != 0 && elapsed != 0xffffffffU)) {
    auto a{e.get<uint32_t>(0x482450)};
    for(size_t n{0}; a; a = e.get<uint32_t>(a + 8), ++n) {
      guard(n);
      if(e.get<uint8_t>(a + 0xa1)) {
        actors.send_update(a, (e.get<uint8_t>(0x482860) & 64) != 0);
      }
    }
    e.put<uint32_t>(0x4646ac, e.get<uint32_t>(0x462b70));
    outbox.append(false, e.get<uint32_t>(0x462b88), 0xf000, std::array<uint8_t, 1>{20});
  }
  outbox.flush();
  e.put<uint8_t>(0x482860, e.get<uint8_t>(0x482860) & ~64U);
}
void session_flow::broadcast_contacts() {
  for(uint32_t side{0}; side < 7; ++side) {
    auto const p{e.get<uint32_t>(0x468fd0 + side * 4)};
    if(!p) {
      continue;
    }
    for(uint32_t i{0}; i < 40; ++i) {
      if(auto const a{e.find(e.get<int16_t>(p + 5 + i * 22))}) {
        bytes b{23};
        append(b, e.get<uint16_t>(a + 16));
        append(b, e.get<uint8_t>(a + 0x8b));
        outbox.append(true, e.get<uint32_t>(0x462b88), 0xf000, b);
      }
    }
  }
}
} // namespace flanker::network
