#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include "simulation/mission_runtime.h"

namespace {
using flanker::bytes;
using flanker::format_error;
struct delivery { uint8_t from; flanker::network::session_packet packet; };
void check(bool value,char const *message) {
  if(!value) { throw format_error{message}; }
}
bytes signature(flanker::simulation::mission_runtime const &run) {
  auto const &e{run.world()}; bytes result;
  auto const append{[&](uint32_t address,size_t size){ auto const b{e.read_bytes(address,size)}; result.insert(result.end(),b.begin(),b.end()); }};
  // Pointer-free live state: player flight, controls, route progress, health and RNG.
  for(auto [address, size] : {std::pair{0x481d63U, 30U}, {0x481dd3U, 4U}, {0x481de5U, 12U}, {0x481e4fU, 4U}, {0x465768U, 4U}}) {
    append(address, size);
  }
  std::map<uint16_t, uint32_t> actors;
  auto a{e.get<uint32_t>(0x482450)};
  while(a) { actors.emplace(e.get<uint16_t>(a + 16),a); a = e.get<uint32_t>(a + 8); }
  for(auto const &[id,p] : actors) {
    result.push_back(static_cast<uint8_t>(id)); result.push_back(static_cast<uint8_t>(id >> 8));
    append(p + 0x13,30); append(p + 0x7f,8);
  }
  return result;
}
} // anonymous namespace
int main(int argc,char **argv) {
  using flanker::bytes;
  using flanker::decode_mission;
  using flanker::encode_mission;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::read_file;
  try {
    if(argc < 3 || argc > 4) { throw std::invalid_argument{"usage: flanker_network_mission_check ASSETS MISSION [TICKS]"}; }
    game_data data{argv[1]}; auto source{decode_mission(read_file(argv[2]))};
    auto const count{argc == 4 ? std::stoi(argv[3]) : 512}; check(count > 2,"need at least three ticks");
    std::deque<delivery> wire; uint32_t time{10000}; size_t packets{0};
    std::array<std::unique_ptr<flanker::simulation::mission_runtime>,2> runs;
    auto const config{[&](uint8_t slot){
      flanker::simulation::mission_network n; n.slot = slot;
      n.send = [&,slot](auto const &p){ wire.push_back({slot,p}); ++packets; };
      n.service = []{}; n.peer_active = [](uint8_t p){ return p < 2; }; n.pending = [](uint8_t){ return size_t{0}; }; n.milliseconds = [&]{ return time; }; return n;
    }};
    runs[0] = std::make_unique<flanker::simulation::mission_runtime>(data,source,false,3,config(0));
    for(auto &flight:source.aircraft) { if(flight.skills[0] == 4) { for(auto &w:flight.route) { w.position[0] += 64000; } } }
    runs[1] = std::make_unique<flanker::simulation::mission_runtime>(data,source,false,3,config(1));
    wire.clear(); runs[1]->network_join_request();
    auto const deliver{[&]{
      size_t guard{0}; while(!wire.empty()) {
        check(++guard < 10000,"packet delivery did not settle"); auto d{std::move(wire.front())}; wire.pop_front();
        for(uint8_t p{0}; p < 2; ++p) { if(p != d.from && (d.packet.recipient == 255 || d.packet.recipient == p)) { runs[p]->network_receive(d.from,d.packet.payload); } }
      }
    }};
    for(int j{0}; j < 8 && !runs[1]->network_ready(); ++j) {
      deliver();
      for(int step{0}; step < 8; ++step) {
        runs[0]->step();
      }
      runs[0]->network_update();
      deliver();
    }
    check(runs[1]->network_ready(), "client never started");
    auto const host_id{runs[0]->world().get<uint16_t>(0x481d60)};
    auto const client_id{runs[1]->world().get<uint16_t>(0x481d60)};
    check((!host_id || !(host_id >> 12)) && (!client_id || (client_id >> 12) == 1), "player ownership is incorrect");
    if(host_id) {
      check(runs[1]->world().find(static_cast<int16_t>(host_id)) != 0, "client has no host aircraft");
    }
    std::array<std::vector<bytes>, 2> expected;
    std::array<bytes, 2> weather;
    for(uint8_t p{0}; p < 2; ++p) {
      auto const w{runs[p]->world().read_bytes(0x465770, 52)};
      weather[p].assign(w.begin(), w.end());
    }
    check(runs[1]->network_ready(),"client never started");
    auto const host_id{runs[0]->world().get<uint16_t>(0x481d60)}, client_id{runs[1]->world().get<uint16_t>(0x481d60)};
    check((!host_id || !(host_id >> 12)) && (!client_id || (client_id >> 12) == 1),"player ownership is incorrect");
    if(host_id) { check(runs[1]->world().find(static_cast<int16_t>(host_id)) != 0,"client has no host aircraft"); }
    std::array<std::vector<bytes>,2> expected;
    std::array<bytes,2> weather;
    for(uint8_t p{0}; p < 2; ++p) { auto const w{runs[p]->world().read_bytes(0x465770,52)}; weather[p].assign(w.begin(),w.end()); }
    size_t native_replay_omissions{0};
    std::array<uint32_t, 2> before{static_cast<uint32_t>(runs[0]->ticks()), static_cast<uint32_t>(runs[1]->ticks())};
    // Capture the host's initial join tick too; then verify the same run from its
    // original recording prefix rather than taking an arbitrary world snapshot.
    for(int tick{0}; tick < count; ++tick) {
      time += 63;
      for(uint8_t p{0}; p < 2; ++p) {
        auto &run{*runs[p]};
        if(tick == 40) { run.key(0x39); } if(tick == 44) { run.key(0xb9); }
        if(tick == 80) { run.key(0x3c); } if(tick == 81) { run.key(0xbc); }
        for(int step{0}; step < 8; ++step) { run.step(); }
        expected[p].push_back(signature(run)); run.network_update();
        if(tick % 32 == 0) { run.prepare_frame(); auto const scene{run.scene()}; static_cast<void>(scene); }
      }
      deliver();
      if(tick == 2 && client_id) {
        check(runs[0]->world().find(static_cast<int16_t>(client_id)) != 0, "host has no client aircraft");
      }
    }
    for(uint8_t p{0}; p < 2; ++p) {
      auto const saved{runs[p]->recorded_mission()};
      auto const encoded{encode_mission(saved)};
      auto const decoded{decode_mission(encoded)};
      check(decoded.network_slot == p && encode_mission(decoded) == encoded, "network mission wrapper roundtrip failed");
      // Original network recordings omit client weather and disable the live
      // lag-compensation branch. Compare faithful playback first. If it differs,
      // restore just that lost context in this checker and require an exact run.
      bool matched{false};
      for(int restoration{0}; restoration < 2 && !matched; ++restoration) {
        auto context{decoded};
        if(restoration && p) { context.records.insert(context.records.begin(),{10,weather[p]}); }
        flanker::simulation::mission_runtime replay{data,context,true};
        if(restoration) { auto &e{replay.presentation_state()}; e.put<uint8_t>(0x482860,e.get<uint8_t>(0x482860) | 64); }
        for(uint32_t j{0}; j < before[p] * 8; ++j) { replay.step(); }
        matched = true;
        for(size_t tick{0}; tick < expected[p].size(); ++tick) {
          for(int step{0}; step < 8; ++step) {
            replay.step();
          }
          auto const actual{signature(replay)};
          auto const &want{expected[p][tick]};
          if(actual == want) {
            continue;
          }
          matched = false;
          if(!restoration) {
            ++native_replay_omissions;
            break;
          }
          size_t offset{0};
          while(offset < std::min(actual.size(), want.size()) && actual[offset] == want[offset]) {
            ++offset;
          }
          if(offset >= 54 && offset < want.size()) {
            auto const base{54 + (offset - 54) / 40 * 40}; auto const id{uint16_t(want[base] | (want[base + 1] << 8))}; auto const a{replay.world().find(static_cast<int16_t>(id))};
            if(a) { std::cerr << "actor " << id << " vtable " << std::hex << replay.world().get<uint32_t>(a) << std::dec << " delay " << replay.world().get(0x482885) << '\n'; }
          }
          throw format_error{"network replay differs after restoring native omissions for peer " + std::to_string(p) + " tick " + std::to_string(tick) + " byte " + std::to_string(offset) + " sizes " + std::to_string(actual.size()) + "/" + std::to_string(want.size())};
        }
      }
    }
    runs[0]->network_leave(); deliver(); for(int j{0}; j < 8; ++j) { runs[1]->step(); }
    check(runs[1]->world().get(0x47bac0) == 10,"client missed host departure");
    std::cout << "Two missions joined; " << packets << " session packets, " << count * 2 << " peer ticks, host/client recordings and departure checked; " << native_replay_omissions << " recordings required native omitted context in the checker\n";
  } catch(std::exception const &e) { std::cerr << e.what() << '\n'; return EXIT_FAILURE; }
}
