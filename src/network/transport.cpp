#include "transport.h"
#include <algorithm>
#include <functional>

namespace flanker::network {
namespace {
void word(bytes &out,uint32_t value) {
  for(int j{0}; j < 4; ++j) { out.push_back(static_cast<uint8_t>(value >> (8 * j))); }
}
}
uint32_t transport::now() const {
  if(!milliseconds) { throw format_error{"transport clock is not connected"}; }
  return milliseconds();
}
void transport::deliver(socket_address const &address,std::span<uint8_t const> packet) {
  if(!emit) { throw format_error{"datagram output is not connected"}; } emit(address,packet);
}
bool transport::same(socket_address const &first,socket_address const &second) const {
  return std::equal(first.begin(),first.begin() + (ipv4 ? 16 : 14),second.begin());
}
void transport::request_join(socket_address const &host_address) {
  if(host || stopped) { throw format_error{"invalid client discovery state"}; }
  deliver(host_address,encode_datagram({0,packet_kind::join,0,0,bytes{host_address.begin(),host_address.end()}}));
}
bool transport::accept_initial_peers(socket_address const &source,std::span<uint8_t const> const raw) {
  auto const packet{decode_datagram(raw)};
  if(host || stopped || !packet || packet->delivery != 1 || packet->kind != packet_kind::peers || packet->payload.size() != 320) { return false; }
  binary_view const payload{packet->payload}; socket_address first;
  std::copy_n(packet->payload.begin() + 4,16,first.begin());
  if(!payload.read<uint32_t>(0) || !same(first,source) || same(source,local_address)) { return false; }
  for(size_t i{0}; i < peers.size(); ++i) {
    auto &peer{peers[i]}; peer.active = payload.read<uint32_t>(i * 20) != 0;
    auto const address{payload.range(i * 20 + 4,16)}; std::copy(address.begin(),address.end(),peer.address.begin());
    if(!peer.active) { continue; }
    peer.failed = false; peer.last_receive = now();
    if(is_local && is_local(peer.address)) { local_slot = static_cast<uint8_t>(i); local_address = peer.address; }
  }
  deliver(host_address, encode_datagram({0, packet_kind::join, 0, 0, bytes{host_address.begin(), host_address.end()}}));
}
bool transport::accept_initial_peers(socket_address const &source, std::span<uint8_t const> const raw) {
  auto const packet{decode_datagram(raw)};
  if(host || stopped || !packet || packet->delivery != 1 || packet->kind != packet_kind::peers || packet->payload.size() != 320) {
    return false;
  }
  binary_view const payload{packet->payload};
  socket_address first;
  std::copy_n(packet->payload.begin() + 4, 16, first.begin());
  if(!payload.read<uint32_t>(0) || !same(first, source) || same(source, local_address)) {
    return false;
  }
  for(size_t i{0}; i < peers.size(); ++i) {
    auto &peer{peers[i]};
    peer.active = payload.read<uint32_t>(i * 20) != 0;
    auto const address{payload.range(i * 20 + 4, 16)};
    std::copy(address.begin(), address.end(), peer.address.begin());
    if(!peer.active) {
      continue;
    }
    peer.failed = false;
    peer.last_receive = now();
    if(is_local && is_local(peer.address)) {
      local_slot = static_cast<uint8_t>(i);
      local_address = peer.address;
    }
  }
  if(!local_slot || local_slot >= 16) {
    return false;
  }
  deliver(source, encode_datagram({0, packet_kind::acknowledgement, packet->sequence, 0, {}}));
  return true;
}
void transport::add(socket_address const &address) {
  for(auto const &peer : peers) { if(peer.active && same(peer.address,address)) { return; } }
  for(auto &peer : peers) { if(!peer.active) { peer.active = true; peer.failed = false; peer.last_receive = now() + 200000; peer.address = address; return; } }
}
void transport::release(transport_peer &peer,size_t const index) {
  auto &raw{*peer.queued.at(index)}; if(raw[5] > 1) { --raw[5]; }
  peer.queued.erase(peer.queued.begin() + static_cast<ptrdiff_t>(index));
}
void transport::drop(uint32_t const slot) {
  if(slot >= peers.size()) {
    return;
  }
  auto &peer{peers[slot]};
  peer.active = peer.failed = false;
  while(!peer.queued.empty()) {
    release(peer, 0);
  }
  peer.pending.packets.clear();
  peer.received.words.fill(0);
}
void transport::fail(uint32_t const slot) {
  if(slot >= peers.size()) { return; }
  if(host) { drop(slot); announce_peers(); } else if(slot) { drop(slot); announce_leave(slot,0); } else { stopped = true; }
}
void transport::announce_peers() {
  datagram packet;
  packet.kind = packet_kind::peers;
  for(auto const &peer : peers) {
    word(packet.payload, peer.active ? 1U : 0U);
    packet.payload.insert(packet.payload.end(), peer.address.begin(), peer.address.end());
  }
  send(std::move(packet), 255, true);
}
void transport::announce_leave(uint32_t const peer,uint8_t const recipient) {
  for(int i{0}; i < 3; ++i) { datagram packet; packet.kind = packet_kind::leave; word(packet.payload,peer); send(std::move(packet),recipient,false); }
}
void transport::send(datagram packet, uint8_t const recipient, bool const reliable) {
  if(stopped) {
    return;
  }
  packet.delivery = reliable ? 1 : 0;
  packet.sequence = reliable ? next_sequence : 0;
  packet.references = 0;
  if(reliable && ++next_sequence > 1023) {
    next_sequence = 1;
  }
  auto raw{std::make_shared<bytes>(encode_datagram(packet))};
  uint32_t const first{recipient == 255 ? 0U : recipient < 16 ? recipient : local_slot};
  uint32_t const last{recipient == 255 ? 15U : first};
  for(uint32_t i{first}; i <= last; ++i) {
    if(i == local_slot || !peers[i].active) { continue; }
    auto &peer{peers[i]}; deliver(peer.address,*raw);
    // The native deadline compares absolute unsigned times, not elapsed time.
    if(now() > peer.last_receive + 20000U) { peer.failed = true; fail(i); continue; }
    if(!reliable) { continue; }
    if(!peer.failed && peer.pending.packets.size() >= 200) { peer.failed = true; fail(i); continue; }
    ++(*raw)[5]; peer.pending.add(packet.sequence,now()); peer.queued.insert(peer.queued.begin(),raw);
  }
  retry_pending();
}
void transport::service() {
  if(!stopped) { retry_pending(); }
}
void transport::retry_pending() {
  for(uint32_t i{0}; i < peers.size(); ++i) {
    auto &peer{peers[i]}; if(i == local_slot || !peer.active || peer.failed) { continue; }
    for(size_t j{0}; j < peer.pending.packets.size(); ++j) {
      auto &pending{peer.pending.packets[j]}; if(now() - pending.sent_at <= 1000) { continue; }
      if(pending.retries > 50) { peer.failed = true; fail(i); return; }
      deliver(peer.address,*peer.queued.at(j)); pending.sent_at = now(); ++pending.retries;
    }
  }
}
std::optional<received_payload> transport::receive(socket_address const &source,std::span<uint8_t const> const raw) {
  auto packet{decode_datagram(raw)}; if(!packet || same(source,local_address)) { return {}; }
  uint32_t slot{0}; while(slot < peers.size() && (!peers[slot].active || !same(peers[slot].address,source))) { ++slot; }
  if(slot == peers.size() && (!host || packet->kind != packet_kind::join)) { return {}; }
  if(slot < peers.size()) { peers[slot].last_receive = now(); }
  // The original writes a timestamp through peer index -1 for a new join.
  // Unknown peers have no record yet; no write is made outside the peer array.
  if(packet->delivery == 1) {
    if(slot == peers.size()) { return {}; }
    deliver(source,encode_datagram({0,packet_kind::acknowledgement,packet->sequence,0,{}}));
    if(!peers[slot].received.observe(packet->sequence)) { return {}; }
  }
  binary_view const payload{packet->payload};
  switch(packet->kind) {
  case packet_kind::data: last_sender = static_cast<uint8_t>(slot); return received_payload{last_sender,std::move(packet->payload)};
  case packet_kind::acknowledgement: {
    auto &peer{peers[slot]}; auto const &queue{peer.pending.packets};
    size_t const removed{!queue.empty() && queue.front().sequence == packet->sequence ? 0U : 1U};
    if(peer.pending.acknowledge(packet->sequence)) { release(peer,removed); } break;
  }
  case packet_kind::join: {
    if(!host || packet->payload.size() < 16) { break; }
    socket_address requested; std::copy_n(packet->payload.begin(),16,requested.begin());
    if(ipv4 && !binary_view{local_address}.read<uint32_t>(4) && is_local && is_local(requested)) { local_address = requested; peers[0].address = requested; }
    if(same(requested,ipv4 ? local_address : source)) { add(source); announce_peers(); } break;
  }
  case packet_kind::peers:
    if(host || packet->payload.size() < 320) { break; }
    for(uint32_t i{0}; i < peers.size(); ++i) {
      bool const active{payload.read<uint32_t>(i * 20) != 0}; auto &peer{peers[i]};
      if(peer.active && !active) { drop(i); } else if(!peer.active && active) {
        peer.active = true; peer.failed = false; peer.last_receive = now() + 200000;
        auto const address{payload.range(i * 20 + 4,ipv4 ? 16 : 14)}; std::copy(address.begin(),address.end(),peer.address.begin());
      }
    }
    if(!peers.at(local_slot).active || !peers[0].active) {
      stopped = true;
    }
    break;
  case packet_kind::leave:
    if(packet->payload.size() < 4) { break; }
    if(payload.read<uint32_t>(0) >= peers.size()) { break; }
    drop(payload.read<uint32_t>(0)); if(host) { announce_peers(); } else { stopped = true; } break;
  }
  return {};
}

} // namespace flanker::network
