#include <cstdlib>
#include <iostream>
#include "network/actor_codec.h"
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
    if(argc != 4) {
      throw std::invalid_argument{"usage: flanker_network_actor_check ASSETS FIXTURE ALLOCATION_BASE"};
    }
    game_data const data{argv[1]};
    auto const raw{read_file(argv[2], 256U * 1024U * 1024U)};
    binary_reader in{binary_view{raw}};
    if(in.read<uint32_t>() != 0x3343414e) {
      throw format_error{"not an NAC3 fixture"};
    }
    auto const blob{[&]{
      auto const n{in.read<uint32_t>()};
      auto const b{in.take(n)};
      return bytes(b.begin(), b.end());
    }};
    auto const blocks{[&]{
      std::map<uint32_t, bytes> result;
      auto const n{in.read<uint32_t>()};
      for(uint32_t i{0}; i < n; ++i) {
        auto const a{in.read<uint32_t>()};
        result.emplace(a, blob());
      }
      return result;
    }};
    angle_table angles;
    for(uint32_t i{0}; i < angles.size(); ++i) {
      angles[i] = binary_view{data.image.read(0x462658 + i * 2, 2)}.read<uint16_t>(0);
    }
    // The native decoder has no length checks. Require each truncated base
    // update to fail safely before reading past its message.
    bytes base_packet(41);
    base_packet[0] = 7;
    for(size_t size{0}; size < base_packet.size(); ++size) {
      flanker::simulation::detail::world_state world{data.image};
      world.blocks[0x20000000] = bytes(1024);
      flanker::network::actor_codec codec{world, data.trigonometry, angles};
      binary_reader packet{binary_view{std::span{base_packet}.first(size)}};
      bool rejected{false};
      try {
        codec.decode(0x20000000, flanker::network::actor_layout::base, packet);
      } catch(format_error const &) {
        rejected = true;
      }
      if(!rejected) {
        throw format_error{"accepted truncated network actor update"};
      }
    }
    while(in.remaining()) {
      auto const operation{in.read<uint32_t>()};
      auto const layout{static_cast<flanker::network::actor_layout>(in.read<uint32_t>())};
      auto const actor{in.read<uint32_t>()};
      flanker::simulation::detail::world_state world{data.image};
      world.blocks = blocks();
      auto const payload{blob()};
      auto const expected{blocks()};
      uint32_t cursor{static_cast<uint32_t>(std::stoul(argv[3]))};
      std::vector<std::pair<uint32_t, uint32_t>> allocations;
      world.allocate = [&](size_t n){
        auto const p{cursor};
        cursor += static_cast<uint32_t>((n + 15) & ~size_t{15});
        world.blocks[p] = bytes(n);
        allocations.emplace_back(p, static_cast<uint32_t>(n));
        return p;
      };
      flanker::network::actor_codec codec{world, data.trigonometry, angles};
      uint32_t trails{0};
      codec.attach_effect_trail = [&](uint32_t){++trails;};
      std::vector<std::array<uint32_t, 3>> ground;
      codec.select_ground_target = [&](uint32_t slot, int32_t x, int32_t z){
        ground.push_back({slot, static_cast<uint32_t>(x), static_cast<uint32_t>(z)});
        auto const pointer{world.get<uint32_t>(0x467d30) + 1024U};
        world.reference(slot, pointer);
      };
      uint32_t result{0};
      size_t consumed{0};
      if(!operation) {
        if(codec.encode(actor, layout) != payload) {
          throw format_error{"native actor encoding mismatch, case " + std::to_string(count)};
        }
      } else {
        binary_reader packet{binary_view{payload}};
        result = codec.decode(actor, layout, packet);
        consumed = packet.position();
      }
      auto const n{in.read<uint32_t>()};
      std::vector<std::pair<uint32_t, uint32_t>> wanted;
      for(uint32_t i{0}; i < n; ++i) {
        auto const p{in.read<uint32_t>()};
        auto const size{in.read<uint32_t>()};
        wanted.emplace_back(p, size);
      }
      if(allocations != wanted) {
        throw format_error{"native actor allocation mismatch, case " + std::to_string(count)};
      }
      if(in.read<uint32_t>() != trails) {
        throw format_error{"native effect trail count mismatch"};
      }
      auto const selections{in.read<uint32_t>()};
      if(selections != ground.size()) {
        throw format_error{"native ground selection count mismatch"};
      }
      for(auto const &g : ground) {
        for(auto v : g) {
          if(v != in.read<uint32_t>()) {
            throw format_error{"native ground target request mismatch"};
          }
        }
      }
      if(operation) {
        auto const value{in.read<uint32_t>()};
        auto const length{in.read<uint32_t>()};
        if(result != value || consumed != length) {
          throw format_error{"native actor decode result mismatch, case " + std::to_string(count)};
        }
      }
      for(auto const &[p, b] : expected) {
        if(world.blocks.at(p) != b) {
          auto const &actual{world.blocks.at(p)};
          size_t at{0};
          while(at < b.size() && actual[at] == b[at]) {
            ++at;
          }
          std::cerr << "actor case " << count << " differs at " << std::hex << p + at << ": " << int{actual[at]} << " vs " << int{b[at]} << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      ++count;
    }
    std::cout << count << " actor messages and complete states matched original code\n";
  } catch(std::exception const &error) {
    std::cerr << "actor case " << count << ": " << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
