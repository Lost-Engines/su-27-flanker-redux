#include <cstdlib>
#include <iostream>
#include "network/actor_replication.h"
#include "resources/game_data.h"

int main(int argc, char **argv) {
  using flanker::angle_table;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  size_t count{0};
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_actor_replication_check ASSETS FIXTURE"};
    }
    game_data const data{argv[1]};
    auto const raw{read_file(argv[2], 256U * 1024U * 1024U)};
    binary_reader in{binary_view{raw}};
    if(in.read<uint32_t>() != 0x3152414e) {
      throw format_error{"not an NAR1 fixture"};
    }
    auto const blob{[&]{
      auto const n{in.read<uint32_t>()};
      auto const b{in.take(n)};
      return bytes(b.begin(), b.end());
    }};
    auto const blocks{[&]{
      std::map<uint32_t, bytes> b;
      auto const n{in.read<uint32_t>()};
      for(uint32_t i{0}; i < n; ++i) {
        auto const p{in.read<uint32_t>()};
        b.emplace(p, blob());
      }
      return b;
    }};
    angle_table angles;
    for(uint32_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{data.image.read(0x462658 + i * 2, 2)}.read<uint16_t>(0);
    }
    while(in.remaining()) {
      auto const operation{in.read<uint32_t>()};
      auto const value{in.read<uint32_t>()};
      auto const identifier{in.read<uint32_t>()};
      auto const owner{in.read<uint32_t>()};
      auto cursor{in.read<uint32_t>()};
      flanker::simulation::detail::world_state e{data.image};
      e.blocks = blocks();
      auto const payload{blob()};
      auto const wanted_result{in.read<uint32_t>()};
      auto const wanted_consumed{in.read<uint32_t>()};
      auto const expected{blocks()};
      std::vector<std::pair<uint32_t, uint32_t>> allocations;
      std::vector<std::pair<uint32_t, uint32_t>> wanted_allocations;
      auto const allocation_count{in.read<uint32_t>()};
      for(uint32_t i{0}; i < allocation_count; ++i) {
        auto const p{in.read<uint32_t>()};
        auto const n{in.read<uint32_t>()};
        wanted_allocations.emplace_back(p, n);
      }
      using event = std::pair<uint32_t, std::vector<uint32_t>>;
      std::vector<event> events;
      std::vector<event> wanted_events;
      auto const event_count{in.read<uint32_t>()};
      for(uint32_t i{0}; i < event_count; ++i) {
        auto const tag{in.read<uint32_t>()};
        auto const n{in.read<uint32_t>()};
        std::vector<uint32_t> args;
        for(uint32_t j{0}; j < n; ++j) {
          args.push_back(in.read<uint32_t>());
        }
        wanted_events.emplace_back(tag, args);
      }
      auto const wanted_queued{blob()};
      e.allocate = [&](size_t n){
        auto const p{cursor};
        cursor += static_cast<uint32_t>((n + 15) & ~size_t{15});
        e.blocks[p] = bytes(n, 85);
        allocations.emplace_back(p, static_cast<uint32_t>(n));
        return p;
      };
      e.destroy_actor = [&](uint32_t p){
        events.push_back({6, {p}});
        e.blocks.erase(p);
      };
      e.log = [&](uint32_t code, uint32_t actor, uint32_t source){events.push_back({0, {code, actor, source}});};
      e.update_placement = [&](uint32_t p){events.push_back({1, {p}});};
      e.actor_tick = [&](uint32_t p){
        events.push_back({2, {p}});
        e.put<uint32_t>(p + 0x91, e.get<uint32_t>(p + 0x91) + 1);
        return 0;
      };
      flanker::network::actor_codec codec{e, data.trigonometry, angles};
      flanker::network::session_outbox outbox;
      flanker::network::actor_replication replication{e, codec, outbox};
      replication.missile_trail = [&](uint32_t){events.push_back({4, {0}});};
      replication.move_fine = [&](uint32_t p){
        events.push_back({3, {p}});
        e.put<uint32_t>(p + 0x25, e.get<uint32_t>(p + 0x25) + 1);
      };
      replication.defer_activation = [&](uint16_t id, uint32_t delay){
        auto const p{e.allocate(14)};
        e.put<uint32_t>(p, 0x45e580);
        e.put<uint16_t>(p + 12, id);
        events.push_back({5, {p, delay}});
      };
      uint32_t result{0};
      size_t consumed{0};
      switch(operation) {
      case 0:
        result = flanker::network::create_remote_actor(e, static_cast<uint8_t>(value));
        break;
      case 1:
        e.register_remote_actor(value, static_cast<uint16_t>(identifier));
        break;
      case 2:
        {
        binary_reader input{binary_view{payload}};
        replication.receive(static_cast<uint8_t>(owner), static_cast<uint16_t>(identifier), input);
        consumed = input.position();
        break;
      }
      default:
        throw format_error{"unknown replication fixture operation"};
      }
      if(result != wanted_result || consumed != wanted_consumed) {
        throw format_error{"replication return/consumption mismatch: " + std::to_string(result) + "/" + std::to_string(consumed) + " expected " + std::to_string(wanted_result) + "/" + std::to_string(wanted_consumed)};
      }
      if(allocations != wanted_allocations) {
        throw format_error{"replication allocation sequence mismatch"};
      }
      if(events != wanted_events) {
        throw format_error{"replication callback sequence mismatch"};
      }
      auto const &queued{outbox.pending(true)};
      bytes body;
      if(!queued.empty()) {
        body.assign(queued.begin() + 10, queued.end());
      }
      if(body != wanted_queued) {
        throw format_error{"missing-actor update request mismatch"};
      }
      if(e.blocks.size() != expected.size()) {
        throw format_error{"replication live block count mismatch"};
      }
      for(auto const &[p, b] : expected) {
        auto const &actual{e.blocks.at(p)};
        if(actual != b) {
          size_t at{0};
          while(at < std::min(b.size(), actual.size()) && actual[at] == b[at]) {
            ++at;
          }
          std::cerr << "replication case " << count << " differs at " << std::hex << p + at;
          if(at < actual.size() && at < b.size()) {
            std::cerr << ": " << int{actual[at]} << " vs " << int{b[at]};
          }
          std::cerr << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      ++count;
    }
    std::cout << count << " original actor factory, registration and dispatch transitions matched\n";
  } catch(std::exception const &error) {
    std::cerr << "replication case " << count << ": " << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
