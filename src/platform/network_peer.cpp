#include "network_peer.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <utility>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif // WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif // NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif // _WIN32

namespace flanker {
namespace {
#ifdef _WIN32
using socket_handle = SOCKET;
using address_size = int;
using buffer_size = int;
auto constexpr invalid_socket{INVALID_SOCKET};
void close_socket(socket_handle s) {
  closesocket(s);
}
bool would_block() {
  return WSAGetLastError() == WSAEWOULDBLOCK;
}
#else
using socket_handle = int;
using address_size = socklen_t;
using buffer_size = size_t;
auto constexpr invalid_socket{-1};
void close_socket(socket_handle s) {
  close(s);
}
bool would_block() {
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}
#endif // _WIN32
struct socket_owner {
  socket_handle value{invalid_socket};
  ~socket_owner() {
    if(value != invalid_socket) {
      close_socket(value);
    }
  }
};
network::socket_address wire_address(sockaddr_in const &a) {
  network::socket_address out{};
  out[0] = 2;
  std::memcpy(out.data() + 2, &a.sin_port, 2);
  std::memcpy(out.data() + 4, &a.sin_addr, 4);
  return out;
}
sockaddr_in socket_address(network::socket_address const &a) {
  sockaddr_in out{};
  out.sin_family = AF_INET;
  std::memcpy(&out.sin_port, a.data() + 2, 2);
  std::memcpy(&out.sin_addr, a.data() + 4, 4);
  return out;
}
network::socket_address resolve(std::string const &name, uint16_t port) {
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_protocol = IPPROTO_UDP;
  addrinfo *result{nullptr};
  if(getaddrinfo(name.c_str(), std::to_string(port).c_str(), &hints, &result) || !result) {
    throw format_error{"cannot resolve multiplayer address: " + name};
  }
  auto const address{wire_address(*reinterpret_cast<sockaddr_in const *>(result->ai_addr))};
  freeaddrinfo(result);
  return address;
}
uint32_t milliseconds() {
  return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
network::socket_address route_address(network::socket_address const &target, uint16_t port) {
  socket_owner probe{socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)};
  auto remote{socket_address(target)};
  if(probe.value == invalid_socket || connect(probe.value, reinterpret_cast<sockaddr *>(&remote), sizeof(remote))) {
    return {};
  }
  sockaddr_in local{};
  address_size size{sizeof(local)};
  if(getsockname(probe.value, reinterpret_cast<sockaddr *>(&local), &size)) {
    return {};
  }
  local.sin_port = htons(port);
  return wire_address(local);
}
} // anonymous namespace
struct network_peer::implementation {
#ifdef _WIN32
  struct winsock {
    winsock() {
      WSADATA data{};
      if(WSAStartup(MAKEWORD(2, 2), &data)) {
        throw format_error{"WinSock initialisation failed"};
      }
    }
    ~winsock() {
      WSACleanup();
    }
  } api;
#endif // _WIN32
  socket_owner socket;
  network::transport transport;
  network::socket_address target{};
  std::vector<network::received_payload> incoming;
  uint16_t bound_port{0};
  std::optional<uint32_t> last_join;
  bool connected{false};
  bool left{false};

  void poll();
  bool ready() const {
    return connected && !transport.stopped && !left;
  }

  explicit implementation(peer_options const &o) {
    socket.value = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if(socket.value == invalid_socket) {
      throw format_error{"cannot open multiplayer UDP socket"};
    }
#ifdef _WIN32
    u_long nonblocking{1};
    if(ioctlsocket(socket.value, FIONBIO, &nonblocking)) {
      throw format_error{"cannot make multiplayer socket non-blocking"};
    }
#else
    auto const flags{fcntl(socket.value, F_GETFL, 0)};
    if(flags < 0 || fcntl(socket.value, F_SETFL, flags | O_NONBLOCK) < 0) {
      throw format_error{"cannot make multiplayer socket non-blocking"};
    }
#endif // _WIN32
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(o.local_port);
    if(!o.bind_address.empty()) {
      address = socket_address(resolve(o.bind_address, o.local_port));
    }
    if(bind(socket.value, reinterpret_cast<sockaddr *>(&address), sizeof(address))) {
      throw format_error{"cannot bind multiplayer UDP port " + std::to_string(o.local_port)};
    }
    address_size size{sizeof(address)};
    if(getsockname(socket.value, reinterpret_cast<sockaddr *>(&address), &size)) {
      throw format_error{"cannot read multiplayer socket address"};
    }
    bound_port = ntohs(address.sin_port);
    transport.local_address = wire_address(address);
    transport.host = o.host;
    connected = o.host;
    transport.milliseconds = milliseconds;
    transport.emit = [this](auto const &destination, std::span<uint8_t const> data){
      auto address{socket_address(destination)};
      auto const sent{sendto(socket.value, reinterpret_cast<char const *>(data.data()), static_cast<buffer_size>(data.size()), 0, reinterpret_cast<sockaddr *>(&address), sizeof(address))};
      if(sent < 0 && !would_block()) {
        throw format_error{"multiplayer UDP send failed"};
      }
    };
    transport.is_local = [this](auto const &a){
      if(a[2] != transport.local_address[2] || a[3] != transport.local_address[3]) {
        return false;
      }
      return a == transport.local_address || a == route_address(a, bound_port);
    };
    if(o.host) {
      auto &host{transport.peers[0]};
      host.active = true;
      host.address = transport.local_address;
      host.last_receive = milliseconds() + 200000;
    } else {
      if(o.server.empty()) {
        throw format_error{"multiplayer server address is empty"};
      }
      target = resolve(o.server, o.port);
      transport.local_address = route_address(target, bound_port);
      if(transport.local_address[0] != 2) {
        throw format_error{"no IPv4 route to multiplayer server"};
      }
    }
  }
};
network_peer::network_peer(peer_options const &o) : state{std::make_shared<implementation>(o)} {}
network_peer::~network_peer() {
  try {
    leave();
  } catch(...) {}
}
bool network_peer::ready() const {
  return state->ready();
}
uint16_t network_peer::port() const {
  return state->bound_port;
}
network::transport &network_peer::protocol() {
  return state->transport;
}
std::vector<network::received_payload> network_peer::take_packets() {
  return std::exchange(state->incoming, {});
}
void network_peer::poll() {
  state->poll();
}
void network_peer::implementation::poll() {
  auto &s{*this};
  if(s.left || s.transport.stopped) {
    return;
  }
  auto const now{milliseconds()};
  if(!s.connected && (!s.last_join || now - *s.last_join >= 2000)) {
    s.transport.request_join(s.target);
    s.last_join = now;
  }
  for(int i{0}; i < 256; ++i) {
    std::array<uint8_t, 2048> data;
    sockaddr_in address{};
    address_size size{sizeof(address)};
    auto const count{recvfrom(s.socket.value, reinterpret_cast<char *>(data.data()), static_cast<buffer_size>(data.size()), 0, reinterpret_cast<sockaddr *>(&address), &size)};
    if(count < 0) {
#ifdef _WIN32
      if(WSAGetLastError() == WSAEMSGSIZE || WSAGetLastError() == WSAECONNRESET) {
        continue;
      }
#endif // _WIN32
      if(would_block()) {
        break;
      }
      throw format_error{"multiplayer UDP receive failed"};
    }
    auto const source{wire_address(address)};
    auto const raw{std::span<uint8_t const>{data}.first(static_cast<size_t>(count))};
    if(!s.connected) {
      if(source == s.target && s.transport.accept_initial_peers(source, raw)) {
        s.connected = true;
      }
    } else if(auto p = s.transport.receive(source, raw)) {
      s.incoming.push_back(std::move(*p));
    }
  }
  s.transport.service();
}
simulation::mission_network network_peer::mission_connection() {
  if(!ready()) {
    throw format_error{"peer discovery has not completed"};
  }
  simulation::mission_network out;
  out.slot = state->transport.local_slot;
  // A disconnected mission may remain open for debriefing or recording export.
  // Keep its callbacks valid even after the window releases its peer object.
  out.send = [s=state](network::session_packet const &p){
    if(s->ready()) {
      network::datagram d;
      d.payload = p.payload;
      s->transport.send(std::move(d), p.recipient, p.reliable);
    }
  };
  out.service = [s=state]{s->poll();};
  out.peer_active = [s=state](uint8_t p){return s->ready() && p < 16 && s->transport.peers[p].active;};
  out.pending = [s=state](uint8_t p){return s->ready() && p < 16 ? s->transport.peers[p].pending.packets.size() : 0;};
  out.milliseconds = [s=state]{return s->transport.milliseconds();};
  return out;
}
void network_peer::leave() {
  auto &s{*state};
  if(s.left) {
    return;
  }
  if(ready()) {
    s.transport.announce_leave(s.transport.local_slot, 255);
  }
  s.left = true;
  close_socket(s.socket.value);
  s.socket.value = invalid_socket;
}
} // namespace flanker
