#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include "network/session_actions.h"
#include "simulation/detail/explosions.h"

namespace {
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::data_tables;
using flanker::format_error;
using flanker::vector3i;
bytes read(std::ifstream &stream, size_t n) {
  if(n > 1048576) {
    throw format_error{"oversized explosion fixture"};
  }
  bytes b(n);
  stream.read(reinterpret_cast<char *>(b.data()), static_cast<std::streamsize>(n));
  if(!stream) {
    throw format_error{"truncated explosion fixture"};
  }
  return b;
}
} // anonymous namespace
int main(int argc, char const *const *argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_explosion_check ASSETS FIXTURES"};
    }
    data_tables const image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    std::ifstream stream{argv[2], std::ios::binary};
    auto const magic{read(stream, 4)};
    bool const online{magic == bytes{'E', 'X', 'P', '2'}};
    if(!online && magic != bytes{'E', 'X', 'P', '1'}) {
      throw format_error{"not an EXP1/EXP2 fixture"};
    }
    size_t count{0};
    while(stream.peek() != std::char_traits<char>::eof()) {
      auto const h{read(stream, 8)};
      auto const before{read(stream, binary_view{h}.read<uint32_t>(0))};
      auto const expected{read(stream, binary_view{h}.read<uint32_t>(4))};
      binary_reader r{binary_view{before}};
      auto const source{r.read<uint32_t>()};
      auto const definition{r.read<uint32_t>()};
      auto const contact{r.read<uint32_t>()};
      vector3i position{r.read<int32_t>(), r.read<int32_t>(), r.read<int32_t>()};
      auto const blocks{r.read<uint32_t>()};
      if(blocks > 1024) {
        throw format_error{"too many explosion blocks"};
      }
      flanker::simulation::detail::world_state e{image};
      e.blocks.clear();
      for(uint32_t j{0}; j < blocks; ++j) {
        auto const p{r.read<uint32_t>()};
        auto const n{r.read<uint32_t>()};
        auto const raw{r.take(n)};
        e.blocks.emplace(p, bytes{raw.begin(), raw.end()});
      }
      r.done();
      flanker::simulation::detail::explosion_system explosion{e};
      std::vector<std::array<uint32_t, 12>> events;
      auto const record{[&](std::initializer_list<int64_t> values){
        if(values.size() > 12) {
          throw format_error{"oversized explosion event"};
        }
        std::array<uint32_t, 12> event{};
        size_t j{0};
        for(auto v : values) {
          event[j++] = static_cast<uint32_t>(v);
        }
        events.push_back(event);
      }};
      uint32_t draws{0};
      explosion.random = [&](uint16_t bound){
        record({3, bound});
        return static_cast<int32_t>((count * 37 + draws++ * 17) % std::max(size_t{1}, size_t{bound}));
      };
      explosion.effect = [&](flanker::simulation::detail::effect_request const &v){
        if(v.motion == flanker::simulation::detail::effect_motion::stationary) {
          record({0, v.model, v.position[0], v.position[1], v.position[2], v.duration, v.scale});
        } else if(v.motion == flanker::simulation::detail::effect_motion::moving) {
          record({1, v.model, v.position[0], v.position[1], v.position[2], v.velocity[0], v.velocity[1], v.velocity[2], v.duration, v.drag, v.scale});
        } else {
          record({2, v.model, v.position[0], v.position[1], v.position[2], v.speed, v.velocity[0], v.velocity[1], v.velocity[2], v.duration, v.drag});
        }
      };
      explosion.sound = [&](int32_t sample, int32_t volume){record({4, sample, volume});};
      e.log = [&](uint32_t code, uint32_t actor, uint32_t from){record({5, code, actor, from});};
      explosion.crater = [&](int16_t model, vector3i const &p, int16_t heading){record({6, model, p[0], p[1], p[2], heading});};
      explosion.record_crater = [&](int16_t model, vector3i const &p, int16_t heading, int32_t tick){record({7, model, p[0], p[1], p[2], heading, tick});};
      explosion.record_blast = [&](vector3i const &p, int16_t power, int16_t radius, int32_t tick){record({8, p[0], p[1], p[2], power, radius, tick});};
      explosion.area_damage = [&](vector3i const &p, int16_t power, int16_t radius, int16_t kind, int16_t from){record({9, p[0], p[1], p[2], power, radius, kind, from});};
      explosion.direct_damage = [&](uint32_t actor, int16_t power, int16_t from){record({10, actor, power, from});};
      flanker::network::session_outbox outbox;
      flanker::network::session_actions actions{e, outbox};
      std::vector<flanker::network::session_packet> packets;
      uint32_t services{0};
      outbox.send = [&](auto const &p){packets.push_back(p);};
      outbox.service = [&]{++services;};
      explosion.network_retire = [&](uint16_t id){actions.retire(id);};
      explosion.network_direct_damage = [&](uint16_t id, int16_t power, uint16_t from){actions.direct_damage(id, power, from);};
      explosion.network_area_damage = [&](auto const &p, int16_t power, int16_t radius, int16_t kind, uint16_t from){actions.area_damage(p, power, radius, kind, from);};
      explosion.explode(source, position, definition, contact);
      bytes actual;
      for(auto const &[p, raw] : e.blocks) {
        actual.insert(actual.end(), raw.begin(), raw.end());
      }
      auto const append{[&](uint32_t v){
        for(size_t j{0}; j < 4; ++j) {
          actual.push_back(static_cast<uint8_t>(v >> (j * 8)));
        }
      }};
      for(auto v : position) {
        append(static_cast<uint32_t>(v));
      }
      append(static_cast<uint32_t>(events.size()));
      for(auto const &event : events) {
        for(auto v : event) {
          append(v);
        }
      }
      if(online) {
        auto const blob{[&](bytes const &data){
          append(static_cast<uint32_t>(data.size()));
          actual.insert(actual.end(), data.begin(), data.end());
        }};
        append(static_cast<uint32_t>(packets.size()));
        for(auto const &p : packets) {
          append(p.recipient);
          append(p.reliable);
          blob(p.payload);
        }
        append(services);
        blob(outbox.pending(true));
        blob(outbox.pending(false));
      }
      if(actual != expected) {
        size_t at{0};
        while(at < std::min(actual.size(), expected.size()) && actual[at] == expected[at]) {
          ++at;
        }
        std::cerr << "explosion case " << count << " differs at " << at;
        size_t base{0};
        for(auto const &[p, raw] : e.blocks) {
          if(at >= base && at < base + raw.size()) {
            std::cerr << " address 0x" << std::hex << (p + at - base) << std::dec;
          }
          base += raw.size();
        }
        std::cerr << '\n';
        for(size_t j{at}; j < std::min(at + 16, std::min(actual.size(), expected.size())); ++j) {
          std::cerr << j << ": " << int{actual[j]} << '/' << int{expected[j]} << '\n';
        }
        return EXIT_FAILURE;
      }
      ++count;
    }
    std::cout << count << " explosion operations matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
