#include <cstdlib>
#include <iostream>
#include "network/session_commands.h"
#include "resources/game_data.h"

int main(int argc, char **argv) {
  using flanker::angle_table;
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  using flanker::vector3i;
  size_t count{0};
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_session_commands_check ASSETS FIXTURE"};
    }
    game_data const data{argv[1]};
    auto const raw{read_file(argv[2], 512U * 1024U * 1024U)};
    binary_reader in{binary_view{raw}};
    if(in.read<uint32_t>() != 0x3143534e) {
      throw format_error{"not an NSC1 fixture"};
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
      auto cursor{in.read<uint32_t>()};
      auto const wanted_consumed{in.read<uint32_t>()};
      flanker::simulation::detail::world_state e{data.image};
      e.blocks = blocks();
      auto const payload{blob()};
      auto const expected{blocks()};
      std::vector<std::pair<uint32_t, uint32_t>> allocations;
      std::vector<std::pair<uint32_t, uint32_t>> wanted_allocations;
      auto const n{in.read<uint32_t>()};
      for(uint32_t i{0}; i < n; ++i) {
        auto const p{in.read<uint32_t>()};
        auto const size{in.read<uint32_t>()};
        wanted_allocations.emplace_back(p, size);
      }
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
      auto const wanted_queued{blob()};
      e.allocate = [&](size_t size){
        auto const p{cursor};
        cursor += static_cast<uint32_t>((size + 15) & ~size_t{15});
        allocations.emplace_back(p, static_cast<uint32_t>(size));
        e.blocks[p] = bytes(size, 85);
        return p;
      };
      e.log = [&](uint32_t code, uint32_t actor, uint32_t source){events.push_back({13, {code, actor, source}});};
      e.update_placement = [&](uint32_t a){events.push_back({14, {a}});};
      flanker::network::actor_codec codec{e, data.trigonometry, angles};
      flanker::network::session_outbox outbox;
      flanker::network::actor_replication actors{e, codec, outbox};
      flanker::network::session_commands commands{e, actors};
      commands.host_left = [&]{events.push_back({0, {}});};
      commands.reset_world = [&]{events.push_back({1, {}});};
      commands.seed_random = [&](uint32_t v){events.push_back({2, {v}});};
      commands.load_world = [&](uint32_t v){events.push_back({3, {v}});};
      commands.set_time = [&](uint32_t v){events.push_back({4, {v}});};
      commands.broadcast_clock = [&]{events.push_back({6, {}});};
      commands.reply_clock = [&](uint8_t v){events.push_back({7, {v}});};
      commands.accept_clock = [&](uint32_t v){events.push_back({8, {v}});};
      commands.direct_damage = [&](uint32_t a, int16_t power, uint16_t source){events.push_back({9, {a, static_cast<uint16_t>(power), source}});};
      commands.area_damage = [&](vector3i const &p, int16_t power, int16_t radius, int16_t kind, uint16_t source){
        events.push_back({10, {static_cast<uint32_t>(p[0]), static_cast<uint32_t>(p[1]), static_cast<uint32_t>(p[2]), static_cast<uint16_t>(power), static_cast<uint16_t>(radius), static_cast<uint16_t>(kind), source}});
      };
      commands.create_scenery = [&](int16_t model, vector3i const &p, int16_t heading, uint8_t side){flanker::network::create_session_scenery(e, model, p, heading, side);};
      commands.contact_log = [&](uint8_t code, uint32_t a, uint16_t flags){events.push_back({12, {code, a, flags}});};
      binary_reader input{binary_view{payload}};
      commands.receive(input);
      if(input.position() != wanted_consumed) {
        throw format_error{"command consumed " + std::to_string(input.position()) + " bytes, expected " + std::to_string(wanted_consumed)};
      }
      if(allocations != wanted_allocations) {
        throw format_error{"command allocation sequence mismatch"};
      }
      if(events != wanted_events) {
        throw format_error{"command callback sequence mismatch"};
      }
      auto const &queued{outbox.pending(true)};
      bytes body;
      if(!queued.empty()) {
        body.assign(queued.begin() + 10, queued.end());
      }
      if(body != wanted_queued) {
        throw format_error{"full actor update reply differs"};
      }
      if(e.blocks.size() != expected.size()) {
        throw format_error{"command live block count mismatch"};
      }
      for(auto const &[p, b] : expected) {
        auto const &actual{e.blocks.at(p)};
        if(actual != b) {
          size_t at{0};
          while(at < std::min(actual.size(), b.size()) && actual[at] == b[at]) {
            ++at;
          }
          std::cerr << "command case " << count << " differs at " << std::hex << p + at;
          if(at < b.size() && at < actual.size()) {
            std::cerr << ": " << int{actual[at]} << " vs " << int{b[at]};
          }
          std::cerr << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      ++count;
    }
    // Command 22's native receiver uses uninitialised stack fields. Check the
    // corrected parser against its sender layout and every truncated length.
    bytes const marked{22, 0x78, 0x56, 0x34, 0x12, 0x21, 0x43, 0x65, 0x07, 0xff, 0xff, 0xff, 0xff, 3};
    for(size_t n{0}; n <= marked.size(); ++n) {
      flanker::simulation::detail::world_state e{data.image};
      flanker::network::actor_codec codec{e, data.trigonometry, angles};
      flanker::network::session_outbox outbox;
      flanker::network::actor_replication actors{e, codec, outbox};
      flanker::network::session_commands commands{e, actors};
      bool called{false};
      bool rejected{false};
      commands.mark_scenery = [&](vector3i const &p, uint8_t side){
        if(p != vector3i{0x12345678, 0x07654321, -1} || side != 3) {
          throw std::runtime_error{"wrong scenery-target fields"};
        }
        called = true;
      };
      binary_reader input{binary_view{std::span{marked}.first(n)}};
      try {
        commands.receive(input);
      } catch(format_error const &) {
        rejected = true;
      }
      if(called != (n == marked.size()) || rejected != (n < marked.size())) {
        throw format_error{"scenery-target bounds check failed"};
      }
    }
    std::cout << count << " original mission command transitions matched; corrected scenery-target bounds passed\n";
  } catch(std::exception const &error) {
    std::cerr << "command case " << count << ": " << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
