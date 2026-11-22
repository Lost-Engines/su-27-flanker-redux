#include <cstdlib>
#include <iostream>
#include "network/session_flow.h"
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
      throw std::invalid_argument{"usage: flanker_session_flow_check ASSETS FIXTURE"};
    }
    game_data const data{argv[1]};
    auto const raw{read_file(argv[2], 512U * 1024U * 1024U)};
    binary_reader in{binary_view{raw}};
    if(in.read<uint32_t>() != 0x3146534e) {
      throw format_error{"not an NSF1 fixture"};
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
    auto const words{[&]{
      std::vector<uint32_t> v;
      auto const n{in.read<uint32_t>()};
      for(uint32_t i{0}; i < n; ++i) {
        v.push_back(in.read<uint32_t>());
      }
      return v;
    }};
    angle_table angles;
    for(uint32_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{data.image.read(0x462658 + i * 2, 2)}.read<uint16_t>(0);
    }
    while(in.remaining()) {
      auto const operation{in.read<uint32_t>()};
      auto const peer{in.read<uint32_t>()};
      auto const received{in.read<uint32_t>()};
      auto const platform{in.read<uint32_t>()};
      in.read<uint32_t>();
      auto const active{in.take(16)};
      auto const waiting{in.take(3)};
      flanker::simulation::detail::world_state e{data.image};
      e.blocks = blocks();
      auto const payload{blob()};
      auto const expected{blocks()};
      std::vector<flanker::network::session_packet> sent;
      std::vector<flanker::network::session_packet> wanted_sent;
      auto const packets{in.read<uint32_t>()};
      for(uint32_t i{0}; i < packets; ++i) {
        auto const recipient{in.read<uint32_t>()};
        auto const reliable{in.read<uint32_t>()};
        wanted_sent.push_back({blob(), static_cast<uint8_t>(recipient), reliable != 0});
      }
      auto const wanted_services{in.read<uint32_t>()};
      auto const wanted_queries{words()};
      std::vector<std::pair<uint32_t, uint32_t>> scheduled;
      std::vector<std::pair<uint32_t, uint32_t>> wanted_scheduled;
      auto const schedules{in.read<uint32_t>()};
      for(uint32_t i{0}; i < schedules; ++i) {
        auto const delay{in.read<uint32_t>()};
        auto const repeat{in.read<uint32_t>()};
        wanted_scheduled.emplace_back(delay, repeat);
      }
      auto const wanted_adjusted{words()};
      auto const wanted_wall_calls{in.read<uint32_t>()};
      std::array<bytes, 2> const wanted_pending{blob(), blob()};
      uint32_t services{0};
      uint32_t wall_calls{0};
      std::vector<uint32_t> queries;
      std::vector<uint32_t> adjusted;
      flanker::network::actor_codec codec{e, data.trigonometry, angles};
      flanker::network::session_clock clock{e};
      flanker::network::session_outbox outbox;
      flanker::network::actor_replication actors{e, codec, outbox};
      flanker::network::session_commands commands{e, actors};
      flanker::network::session_flow flow{e, codec, actors, commands, clock, outbox};
      flow.send = clock.send = outbox.send = [&](flanker::network::session_packet const &packet){sent.push_back(packet);};
      flow.service = outbox.service = [&]{++services;};
      flow.peer_active = [&](uint8_t p){return active[p] != 0;};
      flow.pending = [&](uint8_t p)->size_t {
        auto const n{queries.size()};
        queries.push_back(p);
        return waiting[std::min<size_t>(n, 2)];
      };
      flow.schedule_contacts = [&](uint32_t delay, uint32_t repeat){scheduled.emplace_back(delay, repeat);};
      clock.platform_time = [&]{return platform + wall_calls++;};
      clock.set_time = commands.set_time = [&](uint32_t v){adjusted.push_back(v);};
      commands.broadcast_clock = [&]{clock.broadcast();};
      commands.reply_clock = [&](uint8_t p){clock.reply(p);};
      commands.accept_clock = [&](uint32_t v){clock.accept(v);};
      switch(operation) {
      case 0:
        flow.join_step(static_cast<uint8_t>(peer));
        break;
      case 1:
        flow.update();
        break;
      case 2:
        flow.broadcast_contacts();
        break;
      case 3:
        flow.receive(static_cast<uint8_t>(peer), received, payload);
        break;
      default:
        throw format_error{"unknown flow operation"};
      }
      if(sent != wanted_sent) {
        std::cerr << "packet counts " << sent.size() << '/' << wanted_sent.size() << '\n';
        for(size_t i{0}; i < std::min(sent.size(), wanted_sent.size()); ++i) {
          if(sent[i] != wanted_sent[i]) {
            std::cerr << "packet " << i << " lengths " << sent[i].payload.size() << '/' << wanted_sent[i].payload.size() << '\n';
            auto const &a{sent[i].payload};
            auto const &b{wanted_sent[i].payload};
            for(size_t j{0}; j < std::min(a.size(), b.size()); ++j) {
              if(a[j] != b[j]) {
                std::cerr << "byte " << j << ": " << int{a[j]} << '/' << int{b[j]} << '\n';
                break;
              }
            }
            break;
          }
        }
        throw format_error{"session packet output mismatch"};
      }
      if(services != wanted_services || queries != wanted_queries || scheduled != wanted_scheduled || adjusted != wanted_adjusted || wall_calls != wanted_wall_calls) {
        throw format_error{"session flow callback mismatch"};
      }
      if(outbox.pending(true) != wanted_pending[0] || outbox.pending(false) != wanted_pending[1]) {
        throw format_error{"session pending message mismatch"};
      }
      for(auto const &[p, b] : expected) {
        auto const &actual{e.blocks.at(p)};
        if(actual != b) {
          size_t at{0};
          while(at < std::min(actual.size(), b.size()) && actual[at] == b[at]) {
            ++at;
          }
          std::cerr << "flow case " << count << " differs at " << std::hex << p + at;
          if(at < b.size() && at < actual.size()) {
            std::cerr << ": " << int{actual[at]} << " vs " << int{b[at]};
          }
          std::cerr << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      ++count;
    }
    std::cout << count << " original session join/update/contact/receive transitions matched\n";
  } catch(std::exception const &error) {
    std::cerr << "flow case " << count << ": " << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
