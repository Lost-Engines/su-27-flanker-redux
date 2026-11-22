#include <cstdlib>
#include <iostream>
#include "network/actor_replication.h"
#include "network/session_actions.h"
#include "resources/game_data.h"
#include "simulation/detail/damage.h"
#include "simulation/detail/shared_contacts.h"

int main(int argc, char **argv) {
  using flanker::angle_table;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::narrow16;
  using flanker::read_file;
  size_t count{0};
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_world_network_check ASSETS FIXTURE"};
    }
    game_data const data{argv[1]};
    auto const raw{read_file(argv[2], 512U * 1024U * 1024U)};
    binary_reader in{binary_view{raw}};
    if(in.read<uint32_t>() != 0x3157534e) {
      throw format_error{"not an NSW1 fixture"};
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
      auto const op{in.read<uint32_t>()};
      auto const pointer{in.read<uint32_t>()};
      auto const country{in.read<uint32_t>()};
      std::array<int16_t, 4> v;
      for(auto &x : v) {
        x = narrow16(in.read<uint32_t>());
      }
      auto cursor{in.read<uint32_t>()};
      auto const wanted_result{in.read<uint32_t>()};
      flanker::simulation::detail::world_state e{data.image};
      e.blocks = blocks();
      auto const expected{blocks()};
      using event = std::pair<uint32_t, std::vector<uint32_t>>;
      std::vector<event> events;
      std::vector<event> wanted_events;
      auto const number{in.read<uint32_t>()};
      for(uint32_t i{0}; i < number; ++i) {
        auto const tag{in.read<uint32_t>()};
        auto const size{in.read<uint32_t>()};
        std::vector<uint32_t> values;
        for(uint32_t j{0}; j < size; ++j) {
          values.push_back(in.read<uint32_t>());
        }
        wanted_events.emplace_back(tag, values);
      }
      std::vector<flanker::network::session_packet> sent;
      std::vector<flanker::network::session_packet> wanted_sent;
      auto const packets{in.read<uint32_t>()};
      for(uint32_t i{0}; i < packets; ++i) {
        auto const recipient{in.read<uint32_t>()};
        auto const reliable{in.read<uint32_t>()};
        wanted_sent.push_back({blob(), static_cast<uint8_t>(recipient), reliable != 0});
      }
      auto const wanted_services{in.read<uint32_t>()};
      std::array<bytes, 2> const wanted_pending{blob(), blob()};
      uint32_t services{0};
      e.allocate = [&](size_t size){
        auto const p{cursor};
        cursor += static_cast<uint32_t>((size + 15) & ~size_t{15});
        e.blocks[p] = bytes(size);
        return p;
      };
      e.log = [&](uint32_t code, uint32_t actor, uint32_t source){events.push_back({0, {code, actor, source}});};
      flanker::network::actor_codec codec{e, data.trigonometry, angles};
      flanker::network::session_outbox outbox;
      flanker::network::actor_replication actors{e, codec, outbox};
      actors.connect_registry();
      outbox.send = [&](auto const &p){sent.push_back(p);};
      outbox.service = [&]{++services;};
      flanker::network::session_actions actions{e, outbox};
      auto const contact{[&](int16_t id, uint8_t mask){actions.contact(id, mask);}};
      uint32_t result{0};
      switch(op) {
      case 0:
        e.enqueue({v[0], v[1], v[2], v[3]});
        break;
      case 1:
        e.register_actor(pointer);
        break;
      case 2:
        e.remove_actor(pointer);
        break;
      case 3:
        result = static_cast<uint32_t>(flanker::simulation::detail::expire_shared_contacts(e, angles, country, contact));
        break;
      case 4:
        flanker::simulation::detail::report_shared_contact(e, angles, country, pointer, v[2] & 15, contact);
        break;
      case 5:
        flanker::simulation::detail::remember_area_damage(e, e.vector<int32_t>(pointer + 0x25), v[0], v[1], v[2], static_cast<uint16_t>(v[3]));
        break;
      default:
        throw format_error{"unknown network world operation"};
      }
      if(result != wanted_result || sent != wanted_sent || events != wanted_events || services != wanted_services || outbox.pending(true) != wanted_pending[0] || outbox.pending(false) != wanted_pending[1]) {
        throw format_error{"network world result or side effect differs"};
      }
      if(e.blocks.size() != expected.size()) {
        throw format_error{"network world block count differs"};
      }
      for(auto const &[p, b] : expected) {
        auto const &actual{e.blocks.at(p)};
        if(actual != b) {
          size_t at{0};
          while(at < std::min(actual.size(), b.size()) && actual[at] == b[at]) {
            ++at;
          }
          std::cerr << "case " << count << " differs at " << std::hex << p + at;
          if(at < b.size() && at < actual.size()) {
            std::cerr << ": " << int{actual[at]} << " vs " << int{b[at]};
          }
          std::cerr << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      ++count;
    }
    std::cout << count << " original network actor lifecycle/event/contact transitions matched\n";
  } catch(std::exception const &error) {
    std::cerr << "network world case " << count << ": " << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
