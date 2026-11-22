#include <cstdlib>
#include <iostream>
#include <memory>
#include "platform/network_peer.h"

int main(int argc, char **argv) {
  using flanker::decode_mission;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::network_peer;
  using flanker::read_file;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_network_socket_mission_check ASSETS MISSION"};
    }
    auto const check{[](bool v, char const *m){
      if(!v) {
        throw format_error{m};
      }
    }};
    game_data data{argv[1]};
    auto const mission{decode_mission(read_file(argv[2]))};
    network_peer host{{true, {}, 10325, 0, "127.0.0.1"}};
    network_peer client{{false, "127.0.0.1", host.port(), 0, "127.0.0.1"}};
    uint32_t wall{100000};
    host.protocol().milliseconds = client.protocol().milliseconds = [&]{return wall;};
    for(int i{0}; i < 100 && !client.ready(); ++i) {
      client.poll();
      host.poll();
    }
    check(client.ready(), "socket discovery did not complete");
    flanker::simulation::mission_runtime first{data, mission, false, 3, host.mission_connection()};
    flanker::simulation::mission_runtime second{data, mission, false, 3, client.mission_connection()};
    second.network_join_request();
    auto const deliver{[](auto &peer, auto &run){
      peer.poll();
      for(auto const &p : peer.take_packets()) {
        run.network_receive(p.sender, p.payload);
      }
    }};
    int joined{-1};
    for(int tick{0}; tick < 4000; ++tick) {
      wall += 16;
      deliver(host, first);
      deliver(client, second);
      first.network_advance();
      second.network_advance();
      first.network_update();
      second.network_update();
      if(joined < 0 && second.network_ready()) {
        joined = tick;
      }
      if(joined >= 0 && tick - joined > 2000) {
        break;
      }
    }
    check(joined >= 0, "mission join never completed over reliable UDP");
    auto const &a{first.world()};
    auto const &b{second.world()};
    check(std::abs(a.get(0x462b70) - b.get(0x462b70)) < 3, "peer simulation clocks drifted apart");
    check(second.ticks() > 400, "client simulation did not advance");
    auto const before{first.ticks()};
    wall += 5000;
    first.network_advance();
    check(first.ticks() - before <= 16, "unbounded frame catch-up");
    first.network_leave();
    host.leave();
    client.poll();
    check(!client.ready(), "host departure missed");
    std::cout << "Live missions joined over loopback UDP at pump " << joined << "; 32 seconds of synchronised flight, reliable snapshots and bounded clock catch-up passed\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
