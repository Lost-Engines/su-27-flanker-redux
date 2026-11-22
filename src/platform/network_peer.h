#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "network/transport.h"
#include "simulation/mission_runtime.h"

namespace flanker {
struct peer_options {
  bool host{true};
  std::string server;
  uint16_t port{10325};
  uint16_t local_port{10325};
  std::string bind_address;                                                    // Empty means all local IPv4 interfaces.
};

// Owns one non-blocking IPv4 socket. No threads and no discovery broadcasts.
class network_peer {
public:
  explicit network_peer(peer_options const &options);
  ~network_peer();
  network_peer(network_peer const &) = delete;
  network_peer &operator=(network_peer const &) = delete;
  void poll();
  void leave();
  bool ready() const;
  uint16_t port() const;
  network::transport &protocol();
  simulation::mission_network mission_connection();
  std::vector<network::received_payload> take_packets();
private:
  struct implementation;
  std::shared_ptr<implementation> state;
};
} // namespace flanker
