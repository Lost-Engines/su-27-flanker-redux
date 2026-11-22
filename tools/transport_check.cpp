#include <cstdlib>
#include <iostream>
#include <map>
#include "network/transport.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::format_error;
using flanker::read_file;

using flanker::network::decode_datagram;
using flanker::network::pending_packet;
using flanker::network::received_payload;
using flanker::network::socket_address;
using flanker::network::transport;
bytes blob(binary_reader &in) {
  auto const size{in.read<uint32_t>()};
  auto const b{in.take(size)};
  return {b.begin(),b.end()};
}
socket_address address(binary_reader &in) {
  socket_address out;
  auto const b{in.take(16)};
  std::copy(b.begin(),b.end(),out.begin());
  return out;
}
transport state(bytes const &raw) {
  binary_reader in{binary_view{raw}}; transport out; out.local_slot = static_cast<uint8_t>(in.read<uint32_t>()); out.last_sender = static_cast<uint8_t>(in.read<uint32_t>());
  out.next_sequence = static_cast<uint16_t>(in.read<uint32_t>()); out.host = in.read<uint32_t>() != 0; out.stopped = in.read<uint32_t>() != 0; out.ipv4 = in.read<uint32_t>() != 0; out.local_address = address(in);
  std::map<uint32_t,std::shared_ptr<bytes>> packets;
  for(auto &peer : out.peers) {
    peer.active = in.read<uint32_t>() != 0; peer.failed = in.read<uint32_t>() != 0; peer.last_receive = in.read<uint32_t>(); peer.address = address(in);
    for(auto &word : peer.received.words) { word = in.read<uint32_t>(); } auto const n{in.read<uint32_t>()};
    for(uint32_t j{0}; j < n; ++j) {
      pending_packet p; p.sequence = in.read<uint16_t>(); p.sent_at = in.read<uint32_t>(); p.retries = in.read<uint32_t>(); auto const id{in.read<uint32_t>()}; auto const b{blob(in)};
      if(!packets.contains(id)) { packets[id] = std::make_shared<bytes>(b); } else if(*packets[id] != b) { throw format_error{"inconsistent shared packet fixture"}; }
      peer.pending.packets.push_back(p); peer.queued.push_back(packets[id]);
    }
  }
  in.done();
  return out;
}
void compare(transport const &a,transport const &b) {
  if(a.local_slot != b.local_slot || a.last_sender != b.last_sender || a.next_sequence != b.next_sequence || a.host != b.host || a.stopped != b.stopped || a.ipv4 != b.ipv4 || a.local_address != b.local_address) { throw format_error{"transport globals differ"}; }
  for(size_t i{0}; i < a.peers.size(); ++i) {
    auto const &p{a.peers[i]}, &q{b.peers[i]}; auto const mismatch{[&](char const *what){ throw format_error{"peer " + std::to_string(i) + " " + what}; }};
    if(p.active != q.active || p.failed != q.failed || p.last_receive != q.last_receive || p.address != q.address || p.received.words != q.received.words) { mismatch("state mismatch"); }
    if(p.pending.packets.size() != q.pending.packets.size() || p.queued.size() != q.queued.size()) { mismatch("queue length mismatch"); }
    for(size_t j{0}; j < p.pending.packets.size(); ++j) {
      auto const &x{p.pending.packets[j]}, &y{q.pending.packets[j]};
      if(x.sequence != y.sequence || x.sent_at != y.sent_at || x.retries != y.retries || *p.queued[j] != *q.queued[j]) { std::cerr << "queued " << j << " seq " << x.sequence << "/" << y.sequence << " time " << x.sent_at << "/" << y.sent_at << " retry " << x.retries << "/" << y.retries << " refs " << int{(*p.queued[j])[5]} << "/" << int{(*q.queued[j])[5]} << '\n'; mismatch("pending packet mismatch"); }
    }
  }
}
} // anonymous namespace
int main(int argc,char **argv) {
  size_t count{0};
  try {
    if(argc != 2) { throw std::invalid_argument{"usage: flanker_transport_check FIXTURE"}; }
    auto const raw{read_file(argv[1],128U * 1024U * 1024U)}; binary_reader in{binary_view{raw}}; if(in.read<uint32_t>() != 0x3150544e) { throw format_error{"not an NTP1 fixture"}; }
    while(in.remaining()) {
      auto const op{in.read<uint32_t>()},now{in.read<uint32_t>()},peer{in.read<uint32_t>()},dest{in.read<uint32_t>()},reliable{in.read<uint32_t>()}; auto const source{address(in)}; auto const packet{blob(in)};
      auto actual{state(blob(in))}; auto const expected{state(blob(in))}; std::vector<std::pair<socket_address,bytes>> sent;
      actual.milliseconds = [now]{ return now; }; actual.emit = [&](auto const &to,auto data){ sent.emplace_back(to,bytes(data.begin(),data.end())); }; actual.is_local = [](auto const &){ return false; };
      std::optional<received_payload> received; bool joined{false};
      switch(op) {
      case 0: actual.add(source); break;
      case 1: actual.drop(peer); break;
      case 2: actual.send(*decode_datagram(packet),static_cast<uint8_t>(dest),reliable != 0); break;
      case 3: actual.service(); break;
      case 4: received = actual.receive(source,packet); break;
      case 5: actual.fail(peer); break;
      case 6: actual.announce_peers(); break;
      case 7: actual.announce_leave(peer,static_cast<uint8_t>(dest)); break;
      case 8: {
        auto const local{actual.local_address}; actual.is_local = [local](auto const &a){ return a == local; };
        joined = actual.accept_initial_peers(source,packet); break;
      }
      case 9:
        actual.request_join(source);
        break;
      default:
        throw format_error{"unknown transport fixture operation"};
      }
      compare(actual, expected);
      auto const n{in.read<uint32_t>()};
      std::vector<std::pair<socket_address, bytes>> expected_sent;
      for(uint32_t j{0}; j < n; ++j) {
        auto const to{address(in)};
        expected_sent.emplace_back(to, blob(in));
      }
      if(sent != expected_sent) {
        throw format_error{"sent packet/address sequence mismatch (" + std::to_string(sent.size()) + " vs " + std::to_string(n) + ")"};
      }
      bool const delivered{in.read<uint32_t>() != 0};
      auto const payload{blob(in)};
      if(delivered != (op == 8 ? joined : received.has_value()) || (received && received->payload != payload)) {
        throw format_error{"delivered payload mismatch"};
      }
      compare(actual,expected); auto const n{in.read<uint32_t>()}; std::vector<std::pair<socket_address,bytes>> expected_sent;
      for(uint32_t j{0}; j < n; ++j) { auto const to{address(in)}; expected_sent.emplace_back(to,blob(in)); }
      if(sent != expected_sent) { throw format_error{"sent packet/address sequence mismatch (" + std::to_string(sent.size()) + " vs " + std::to_string(n) + ")"}; }
      bool const delivered{in.read<uint32_t>() != 0}; auto const payload{blob(in)};
      if(delivered != (op == 8 ? joined : received.has_value()) || (received && received->payload != payload)) { throw format_error{"delivered payload mismatch"}; }
      ++count;
    }
    std::cout << count << " native peer protocol transitions passed\n";
  } catch(std::exception const &error) { std::cerr << "transport case " << count << ": " << error.what() << '\n'; return EXIT_FAILURE; }
}
