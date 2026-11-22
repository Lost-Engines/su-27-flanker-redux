#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include "platform/network_peer.h"

int main() {
  using flanker::format_error;
  using flanker::network_peer;
  try {
    auto const check{[](bool v, char const *m){
      if(!v) {
        throw format_error{m};
      }
    }};
    // Loopback UDP still arrives asynchronously on some platforms.
    auto const wait_for{[&](auto const &complete, auto const &poll, char const *message){
      auto const until{std::chrono::steady_clock::now() + std::chrono::seconds{5}};
      for(;;) {
        poll();
        if(complete()) {
          return;
        }
        check(std::chrono::steady_clock::now() < until, message);
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
      }
    }};
    network_peer host{{true, {}, 10325, 0, "127.0.0.1"}};
    network_peer client{{false, "127.0.0.1", host.port(), 0, "127.0.0.1"}};
    auto const pair_poll{[&]{
      client.poll();
      host.poll();
      client.poll();
    }};
    wait_for([&]{return client.ready() && host.protocol().peers[1].active;}, pair_poll, "loopback peer discovery timed out");
    check(client.protocol().local_slot == 1, "wrong discovered slot");
    for(uint16_t i{0}; i < 64; ++i) {
      flanker::network::datagram packet;
      packet.payload = {static_cast<uint8_t>(i), 0, 255, 128};
      client.protocol().send(packet, 0, true);
      std::vector<flanker::network::received_payload> incoming;
      wait_for([&]{return !incoming.empty() && client.protocol().peers[0].pending.packets.empty();}, [&]{
        pair_poll();
        for(auto &p : host.take_packets()) {
          incoming.push_back(std::move(p));
        }
      }, "reliable loopback delivery timed out");
      check(incoming.size() == 1 && incoming[0].sender == 1 && incoming[0].payload == packet.payload, "loopback payload differs");
    }
    network_peer second{{false, "127.0.0.1", host.port(), 0, "127.0.0.1"}};
    auto const all_poll{[&]{
      second.poll();
      pair_poll();
      second.poll();
    }};
    wait_for([&]{
      return second.ready() && host.protocol().peers[2].active && client.protocol().peers[2].active;
    }, all_poll, "second client discovery timed out");
    check(second.protocol().local_slot == 2, "second client was not assigned its own slot");
    flanker::network::datagram packet;
    packet.payload = {42, 43, 44};
    host.protocol().send(packet, 255, false);
    std::vector<flanker::network::received_payload> first_broadcast;
    std::vector<flanker::network::received_payload> second_broadcast;
    wait_for([&]{return !first_broadcast.empty() && !second_broadcast.empty();}, [&]{
      all_poll();
      for(auto &p : client.take_packets()) {
        first_broadcast.push_back(std::move(p));
      }
      for(auto &p : second.take_packets()) {
        second_broadcast.push_back(std::move(p));
      }
    }, "broadcast missed a client");
    check(first_broadcast.size() == 1 && second_broadcast.size() == 1
      && first_broadcast[0].payload == packet.payload && second_broadcast[0].payload == packet.payload, "broadcast payload differs");
    second.leave();
    wait_for([&]{return !host.protocol().peers[2].active && !client.protocol().peers[2].active;}, pair_poll, "departed client remains present");
    host.leave();
    wait_for([&]{return !client.ready();}, [&]{client.poll();}, "client missed host departure");
    flanker::simulation::mission_network closed;
    {
      network_peer transient{{true, {}, 10325, 0, "127.0.0.1"}};
      closed = transient.mission_connection();
    }
    closed.service();
    closed.send({{}, 255, true});
    check(!closed.peer_active(0) && !closed.pending(0), "closed transport callbacks remain active");
    static_cast<void>(closed.milliseconds());
    std::cout << "IPv4 loopback: three peers, 64 reliable exchanges, broadcast and departures passed\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
