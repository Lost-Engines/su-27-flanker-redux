#include <cstdlib>
#include <iostream>
#include "math/fixed.h"
#include "network/session_actions.h"
#include "simulation/detail/mission_tasks.h"
#include "simulation/detail/task_queue.h"

int main(int argc,char **argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  using flanker::data_tables;
  using flanker::format_error;
  using flanker::read_file;
  using flanker::vector3i;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_mission_tasks_check ASSETS FIXTURE"};
    }
    data_tables image{std::filesystem::path{argv[1]} / "tables/flight.tbl"};
    auto const input{read_file(argv[2])};
    binary_reader r{binary_view{input}};
    auto const magic{r.take(4)};
    std::string const version{magic.begin(), magic.end()};
    bool const online{version == "MTS2"};
    if(!online && version != "MTS1") {
      throw format_error{"not an MTS1/MTS2 fixture"};
    }
    size_t count{0};
    while(r.remaining()) {
      auto const op{r.read<uint32_t>()}, task{r.read<uint32_t>()}, node{r.read<uint32_t>()}, actor{r.read<uint32_t>()}; auto const payload{r.take(r.read<uint32_t>())};
      flanker::simulation::detail::world_state e{image}; e.blocks.clear();
      for(auto n{r.read<uint32_t>()}; n; --n) { auto const p{r.read<uint32_t>()}; auto const raw{r.take(r.read<uint32_t>())}; e.blocks.emplace(p,bytes{raw.begin(),raw.end()}); }
      e.allocate = [&](size_t size){ if(size != 17) { throw format_error{"unexpected task allocation"}; } return node; };
      e.allocate_temporary = [&](size_t size){ e.blocks[0x2ff00000] = bytes(size); return 0x2ff00000U; };
      flanker::simulation::detail::task_queue queue{e}; flanker::simulation::detail::mission_tasks tasks{e}; std::vector<uint32_t> events;
      tasks.schedule = [&](uint32_t t,uint32_t delay){ queue.schedule(t,delay); };
      tasks.random = [&](uint16_t limit){ auto const seed{e.get<uint32_t>(0x465768) * 0x15a4e35U + 1}; e.put<uint32_t>(0x465768,seed); return static_cast<uint16_t>(((seed >> 16) & 32767) * limit >> 15); };
      tasks.fail_systems = [&](uint16_t mask){ events.push_back(mask); };
      tasks.select_target = [&](uint32_t out,vector3i const &p,int32_t radius,uint16_t include,uint16_t exclude){ for(auto v : {static_cast<uint32_t>(p[2]),static_cast<uint32_t>(p[0]),static_cast<uint32_t>(radius),uint32_t{include},uint32_t{exclude}}) { events.push_back(v); } e.reference(out,actor); };
      flanker::network::session_outbox outbox; flanker::network::session_actions actions{e,outbox}; std::vector<flanker::network::session_packet> packets; uint32_t services{0};
      outbox.send = [&](auto const &packet){ packets.push_back(packet); }; outbox.service = [&]{ ++services; };
      tasks.record_target = [&](auto const &position,uint8_t side){ actions.mark_scenery(position,side); };
      uint32_t result{0};
      if(op == 0) { tasks.load_failure(task,payload); } else if(op == 1) { tasks.load_target(task,payload); } else if(op == 2) { result = tasks.failure(task); } else if(op == 3) { result = tasks.target(task); } else { throw format_error{"unknown mission task operation"}; }
      if(result != r.read<uint32_t>()) { throw format_error{"mission task return differs"}; }
      for(auto n{r.read<uint32_t>()}; n; --n) {
        auto const p{r.read<uint32_t>()}; auto const expected{r.take(r.read<uint32_t>())}; auto const actual{e.read_bytes(p,expected.size())};
        if(!std::ranges::equal(actual,expected)) { std::cerr << "mission task case " << count << " op " << op << " at " << std::hex << p << std::dec << '\n'; return EXIT_FAILURE; }
      }
      e.allocate = [&](size_t size){
        if(size != 17) {
          throw format_error{"unexpected task allocation"};
        }
        return node;
      };
      e.allocate_temporary = [&](size_t size){
        e.blocks[0x2ff00000] = bytes(size);
        return 0x2ff00000U;
      };
      flanker::simulation::detail::task_queue queue{e};
      flanker::simulation::detail::mission_tasks tasks{e};
      std::vector<uint32_t> events;
      tasks.schedule = [&](uint32_t t, uint32_t delay){queue.schedule(t, delay);};
      tasks.random = [&](uint16_t limit){
        auto const seed{e.get<uint32_t>(0x465768) * 0x15a4e35U + 1};
        e.put<uint32_t>(0x465768, seed);
        return static_cast<uint16_t>(((seed >> 16) & 32767) * limit >> 15);
      };
      tasks.fail_systems = [&](uint16_t mask){events.push_back(mask);};
      tasks.select_target = [&](uint32_t out, vector3i const &p, int32_t radius, uint16_t include, uint16_t exclude){
        for(auto v : {static_cast<uint32_t>(p[2]), static_cast<uint32_t>(p[0]), static_cast<uint32_t>(radius), uint32_t{include}, uint32_t{exclude}}) {
          events.push_back(v);
        }
        e.reference(out, actor);
      };
      flanker::network::session_outbox outbox;
      flanker::network::session_actions actions{e, outbox};
      std::vector<flanker::network::session_packet> packets;
      uint32_t services{0};
      outbox.send = [&](auto const &packet){packets.push_back(packet);};
      outbox.service = [&]{++services;};
      tasks.record_target = [&](auto const &position, uint8_t side){actions.mark_scenery(position, side);};
      uint32_t result{0};
      if(op == 0) {
        tasks.load_failure(task, payload);
      } else if(op == 1) {
        tasks.load_target(task, payload);
      } else if(op == 2) {
        result = tasks.failure(task);
      } else if(op == 3) {
        result = tasks.target(task);
      } else {
        throw format_error{"unknown mission task operation"};
      }
      if(result != r.read<uint32_t>()) {
        throw format_error{"mission task return differs"};
      }
      for(auto n{r.read<uint32_t>()}; n; --n) {
        auto const p{r.read<uint32_t>()};
        auto const expected{r.take(r.read<uint32_t>())};
        auto const actual{e.read_bytes(p, expected.size())};
        if(!std::ranges::equal(actual, expected)) {
          std::cerr << "mission task case " << count << " op " << op << " at " << std::hex << p << std::dec << '\n';
          return EXIT_FAILURE;
        }
      }
      auto const n{r.read<uint32_t>()};
      if(n != events.size()) {
        throw format_error{"mission task event count differs"};
      }
      for(auto value : events) {
        auto const expected{r.read<uint32_t>()};
        if(value != expected) {
          throw format_error{"mission task event differs at case " + std::to_string(count) + ": " + std::to_string(value) + "/" + std::to_string(expected)};
        }
      }
      if(online) {
        auto const n{r.read<uint32_t>()};
        if(n != packets.size()) {
          throw format_error{"target packet count differs"};
        }
        for(auto const &packet : packets) {
          auto const recipient{r.read<uint32_t>()};
          auto const reliable{r.read<uint32_t>()};
          auto const body{r.take(r.read<uint32_t>())};
          if(recipient != packet.recipient || reliable != packet.reliable || !std::ranges::equal(body, packet.payload)) {
            throw format_error{"target packet differs"};
          }
        }
        if(services != r.read<uint32_t>()) {
          throw format_error{"target service count differs"};
        }
        for(bool reliable : {true, false}) {
          auto const expected{r.take(r.read<uint32_t>())};
          if(!std::ranges::equal(expected, outbox.pending(reliable))) {
            throw format_error{"target pending data differs"};
          }
        }
      }
      ++count;
    }
    std::cout << count << " original mission failure/target tasks matched\n";
  } catch(std::exception const &error) { std::cerr << error.what() << '\n'; return EXIT_FAILURE; }
}
