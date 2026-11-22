#pragma once
#include <functional>
#include <memory>
#include "datagram.h"
#include "reliability.h"

namespace flanker::network {

using socket_address = std::array<uint8_t, 16>;                                // Original WinSock wire representation.
struct transport_peer {
  bool active{false};
  bool failed{false};
  uint32_t last_receive{0};
  socket_address address{};
  duplicate_window received;
  pending_packets pending;
  std::vector<std::shared_ptr<bytes>> queued;
};
struct received_payload {
  uint8_t sender;
  bytes payload;
};

// Socket-independent original peer protocol. A platform adapter supplies time
// and datagram delivery; tests can deliver packets without opening a socket.
class transport {
public:
  std::function<uint32_t()> milliseconds;
  std::function<void(socket_address const &, std::span<uint8_t const>)> emit;
  std::function<bool(socket_address const &)> is_local;
  std::array<transport_peer, 16> peers;
  socket_address local_address{};
  uint8_t local_slot{0};
  uint8_t last_sender{0};
  uint16_t next_sequence{1};
  bool host{false};
  bool stopped{false};
  bool ipv4{true};

  void request_join(socket_address const &host_address);
  bool accept_initial_peers(socket_address const &source, std::span<uint8_t const> packet);
  void add(socket_address const &address);
  void drop(uint32_t peer);
  void fail(uint32_t peer);
  void announce_peers();
  void announce_leave(uint32_t peer, uint8_t recipient);
  void send(datagram packet, uint8_t recipient, bool reliable);
  void service();
  std::optional<received_payload> receive(socket_address const &source, std::span<uint8_t const> packet);
private:
  bool same(socket_address const &first, socket_address const &second) const;
  void release(transport_peer &peer, size_t index);
  void deliver(socket_address const &address, std::span<uint8_t const> packet);
  uint32_t now() const;
  void retry_pending();
};

} // namespace flanker::network
