#include <cstdlib>
#include <iostream>
#include "flight/airports.h"
#include "render/flight_view.h"

namespace flanker {
struct flight_view_probe {
  static auto const &state(flight_view const &view) {
    return view.cameras;
  }
  static void camera(flight_view &view, simulation::mission_runtime &run) {
    run.prepare_frame();
    view.update_camera(run.telemetry(), run.world().get(0x462b70), run.substep(), &run.presentation_state());
  }
};
}
int main(int argc, char **argv) {
  using flanker::decode_mission;
  using flanker::flight_camera;
  using flanker::flight_view;
  using flanker::flight_view_probe;
  using flanker::format_error;
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::narrow16;
  using flanker::read_file;
  using flanker::vector3i;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_view_flow_check ASSETS MISSION"};
    }
    game_data data{argv[1]};
    auto source{decode_mission(read_file(argv[2]))};
    source.header[14] &= uint8_t{253};
    bool found{false};
    for(auto &a : source.aircraft) {
      if(a.skills[0] == 4) {
        a.flags &= uint16_t{65471};
        a.start_tick = 64;
        found = true;
      }
    }
    if(!found) {
      throw format_error{"test mission needs a player flight"};
    }
    auto other{source.aircraft.front()};
    other.start_tick = 0;
    other.skills = {1, 1, 1, 1};
    other.wing_size_index = 0;
    other.flags &= uint16_t{65471};
    for(auto &w : other.route) {
      w.position[0] += 20000;
    }
    source.aircraft.push_back(other);
    flanker::simulation::mission_runtime run{data, source};
    flight_view view{data};
    framebuffer frame;
    auto const check{[](bool value, char const *message){
      if(!value) {
        throw format_error{message};
      }
    }};
    {
      auto const general{decode_mission(read_file(std::filesystem::path{argv[1]} / "mission/general1.mis"))};
      flanker::simulation::mission_runtime observer{data, general};
      flight_view outside{data};
      auto const &camera{flight_view_probe::state(outside)};
      auto subject{[&]{
        return camera.get<uint32_t>(observer.world().get<uint32_t>(0x465970) + 8);
      }};
      auto press{[&](uint32_t code){
        observer.key(code);
        observer.key(code | 128U);
        for(auto const &event : observer.take_events()) {
          outside.event(event);
        }
        outside.draw(frame, observer);
      }};
      outside.draw(frame, observer);
      check(!observer.player_present() && outside.selected() == flight_camera::outside, "observer mission did not open in Outside");
      check(subject() && data.registry.at(camera.get<uint16_t>(subject() + 0x7f)) == "katersm4", "GENERAL1 did not open on the Tarantul-2");
      check(camera.get<uint8_t>(0x4643fc) == general.header[10], "observer camera lost the mission side");
      press(0x3e);
      check(outside.selected() == flight_camera::ground && subject() && (camera.get<uint32_t>(subject() + 0x87) & 0x800), "observer F4 did not show a ground unit");
      press(0x42);
      check(outside.selected() == flight_camera::ships && subject() && (camera.get<uint32_t>(subject() + 0x87) & 0x200), "observer F8 did not show a ship");
      press(0x3c);
      auto const first{subject()};
      press(0x3c);
      check(outside.selected() == flight_camera::outside && first && subject() && first != subject(), "observer F2 did not cycle subjects");
      press(0x3b);
      check(outside.selected() == flight_camera::outside && !observer.player_present(), "observer F1 entered a cockpit");
    }
    {
      auto const general{decode_mission(read_file(std::filesystem::path{argv[1]} / "mission/general6.mis"))};
      for(unsigned const key : {2U, 4U, 5U, 6U, 7U, 8U}) {
        flanker::simulation::mission_runtime manual{data, general};
        flight_view view{data};
        auto const candidates{view.opening_subjects(manual, key)};
        auto const roster{view.opening_subjects(manual)};
        check(candidates.size() >= 4 && candidates.size() < roster.size(), "GENERAL6 camera subjects missing from opening roster");
        auto const render{[&](flight_view &camera, flanker::simulation::mission_runtime &mission){
          for(auto const &event : mission.take_events()) camera.event(event);
          camera.draw(frame, mission);
          auto const &memory{flight_view_probe::state(camera)};
          auto const actor{memory.get<uint32_t>(mission.world().get<uint32_t>(0x465970) + 8)};
          return actor ? memory.get<int16_t>(actor + 16) : int16_t{0};
        }};
        auto const press{[&](flanker::simulation::mission_runtime &mission){
          mission.key(0x3a + key);
          mission.key((0x3a + key) | 0x80);
        }};
        view.draw(frame, manual);
        for(size_t i{0}; i < candidates.size(); ++i) {
          press(manual);
          check(render(view, manual) == candidates[i].id, "opening view numbers differ from the live camera cycle");
        }
        press(manual);
        check(render(view, manual) == candidates.front().id, "opening roster missed a camera subject");
        auto const unit{std::ranges::find(roster, candidates[2].id, &flanker::camera_subject::id)};
        check(unit != roster.end(), "view-specific subject missing from complete roster");
        flanker::simulation::mission_runtime direct{data, general};
        flight_view selected{data};
        selected.follow(direct, unit->function_key == key ? *unit : candidates[2]);
        check(render(selected, direct) == candidates[2].id, "opening camera selected the wrong individual unit");
        press(direct);
        check(render(selected, direct) == candidates[3].id, "manual camera cycle did not continue from --follow");
      }
    }
    auto const events{[&]{
      for(auto const &event : run.take_events()) {
        view.event(event);
      }
    }};
    auto const key{[&](uint32_t code){
      run.key(code);
      run.key(code | 128U);
      events();
    }};
    check(!run.player_present(), "delayed player spawned immediately");
    key(0x57);
    check(run.fast_forward() && view.selected() == flight_camera::launch_clock, "F11 did not enable the launch clock");
    view.draw(frame, run);
    while(!run.player_present() && run.ticks() < 80) {
      run.step();
      events();
    }
    check(run.player_present() && !run.fast_forward() && view.selected() == flight_camera::cockpit, "player launch did not leave fast-forward and return to cockpit");
    view.draw(frame, run);
    key(0x44);
    check(view.selected() == flight_camera::tactical_map, "F10 did not select map");
    view.draw(frame, run);
    run.key(0x1d);
    key(0x44);
    run.key(0x9d);
    check(run.fast_forward(), "Ctrl+F10 did not accelerate");
    run.key(0x1d);
    key(0x44);
    run.key(0x9d);
    check(!run.fast_forward(), "Ctrl+F10 did not cancel acceleration");
    uint32_t selected{0};
    for(auto a{run.world().get<uint32_t>(0x482450)}; a; a = run.world().get<uint32_t>(a + 8)) {
      if(a != 0x481d50 && (run.world().get<uint32_t>(a + 0x87) & 0x1010) == 0x1010) {
        selected = a;
        break;
      }
    }
    check(selected != 0, "test mission has no other aircraft");
    auto &e{run.presentation_state()};
    e.put<uint8_t>(0x4cfe4b, e.get<uint8_t>(0x4cfe4b) | 4);
    e.put<int16_t>(0x4cfe5c, e.get<int16_t>(selected + 16));
    key(0x3c);
    view.draw(frame, run);
    check(flight_view_probe::state(view).get<uint32_t>(0x484dc8) == selected, "outside view ignored map selection");
    key(0x43);
    view.draw(frame, run);
    check(flight_view_probe::state(view).get<uint32_t>(0x482344) != 0, "F9 failed to frame a nearby aircraft");
    flanker::flight::airports fields{data.image};
    size_t towers{0};
    for(auto const &field : fields.entries) {
      if(auto const eye = run.tower_position(field.centre)) {
        check((*eye)[1] > 0, "tower eye is below ground");
        ++towers;
      }
    }
    check(towers != 0, "no nearby airport towers were found");
    key(0x3d);
    view.draw(frame, run);
    key(0x57);
    view.draw(frame, run);
    key(0x3b);
    view.draw(frame, run);
    check(!run.fast_forward(), "leaving F11 retained fast-forward");
    // A real ground collision must reach the external input controller and
    // retain an orbitable subject through and after the native death timer.
    e.put(0x481f58, -1280);
    e.put(0x481f64, -10240);
    e.put(0x481d79, -320);
    e.put(0x481f82, -320);
    e.put(0x481fee, -2560);
    e.put<uint16_t>(0x481e57, 0);
    for(int j{0}; j < 16 && !run.player_crashed(); ++j) {
      run.step();
      events();
    }
    check(run.player_crashed(), "ground collision did not retire the player");
    view.draw(frame, run);
    check(view.selected() == flight_camera::outside && e.get<uint32_t>(0x465970) == 0x484dc0, "crash left renderer and keyboard in different views");
    auto const &camera{flight_view_probe::state(view)};
    check(camera.get<uint32_t>(0x484dc8) == 0x481d50, "crash camera lost the player before its hold period");
    for(int j{0}; j < 4; ++j) {
      check(camera.get<uint32_t>(0x484dc8) == 0x481d50, "Redux crash inspection cycled away from the wreck");
      auto const yaw{camera.get<int16_t>(0x484dce)};
      key(0x4b);
      view.draw(frame, run);
      check(camera.get<int16_t>(0x484dce) == narrow16(yaw + 128), "keypad orbit stopped working after a crash");
      for(int k{0}; k < 128 * 7; ++k) {
        run.step();
        events();
      }
      view.draw(frame, run);
    }
    auto const zoom{camera.get<int16_t>(0x484dcc)};
    key(0x37);
    view.draw(frame, run);
    check(camera.get<int16_t>(0x484dcc) < zoom, "post-crash zoom was overwritten");
    auto const manual_zoom{camera.get<int16_t>(0x484dcc)};
    for(int k{0}; k < 128 * 3; ++k) {
      run.step();
      events();
    }
    view.draw(frame, run);
    check(camera.get<int16_t>(0x484dcc) == manual_zoom, "crash camera discarded manual zoom");
    key(0x3b);
    view.draw(frame, run);
    check(view.selected() == flight_camera::outside, "F1 returned to a destroyed cockpit");
    // Real legacy playback keeps the subject and its chase camera on the same
    // clock. Within one coarse tick, render-time extrapolation moves both by
    // exactly the same amount, rather than zooming through a stationary missile.
    {
      game_data legacy{argv[1], true};
      auto demo{decode_mission(read_file(std::filesystem::path{argv[1]} / "mission/sweep2.trk"))};
      flanker::simulation::mission_runtime playback{legacy, demo, true};
      flight_view replay_view{legacy};
      size_t samples{0};
      int32_t previous_tick{-1};
      vector3i previous_relative{};
      for(int step{0}; step < 4608; ++step) {
        playback.step();
        for(auto const &event : playback.take_events()) {
          replay_view.event(event);
        }
        if(step % 2) {
          continue;
        }
        flight_view_probe::camera(replay_view, playback);
        if(replay_view.selected() != flight_camera::stores_chase) {
          continue;
        }
        auto const &camera{flight_view_probe::state(replay_view)};
        auto const subject{camera.get<uint32_t>(0x484e10)};
        if(!subject) {
          continue;
        }
        auto const model{static_cast<uint16_t>(camera.get<uint32_t>(subject + 0x7f) & 511)};
        if(legacy.registry.at(model) != "r77") {
          continue;
        }
        auto const position{camera.vector<int32_t>(subject + 0x43)};
        auto const eye{camera.vector<int32_t>(0x51af83)};
        vector3i relative;
        for(size_t i{0}; i < 3; ++i) {
          relative[i] = position[i] - eye[i];
        }
        check(camera.get(0x462b94) == 0, "legacy chase camera advanced between coarse poses");
        check(camera.get(0x462b98) == playback.world().get(0x462b98), "camera and missile used different interpolation times");
        if(previous_tick == playback.ticks()) {
          check(relative == previous_relative, "missile follow distance jumps within a legacy tick");
        }
        previous_tick = playback.ticks();
        previous_relative = relative;
        ++samples;
      }
      check(samples > 100, "Sweep 2 did not reach the recorded R-77 camera handoff");
      check(playback.can_take_control(), "single-player demo cannot be taken over");
      playback.key(1);
      check(playback.world().get(0x47bac0) == 7, "demo Escape did not request its confirmation dialog");
      playback.resume();
      check(playback.replaying(), "declining takeover stopped the recording");
      auto const time{playback.ticks()};
      auto const position{playback.world().vector<int32_t>(0x481d75)};
      auto const throttle{playback.input.throttle};
      playback.take_control();
      check(!playback.replaying() && !playback.replay_finished() && !playback.can_take_control(), "takeover retained playback state");
      check(playback.ticks() == time && playback.world().vector<int32_t>(0x481d75) == position, "takeover restarted or moved the aircraft");
      check(playback.input.throttle == throttle && playback.world().get<uint32_t>(0x4643f8) == 0x30314d46, "takeover changed throttle or legacy physics");
      check(playback.speed() == 1 && playback.world().get(0x47bac0) == 0, "takeover left the exit menu active");
      check(!playback.can_save_recording(), "takeover permits a recording that omits its starting state");
      auto const roll{playback.input.roll};
      bool const left{roll <= 0};
      auto const key{left ? 0x6bU : 0x6dU};
      playback.key(key);
      for(int j{0}; j < 8; ++j) {
        playback.step();
      }
      playback.key(key | 128U);
      check((left ? 1 : -1) * (playback.input.roll - roll) > 0, "live controls did not work after demo takeover");
      check(!playback.saved_mission().aircraft.empty(), "takeover disabled tactical situation saving");
      std::cout << samples << " legacy missile-camera samples and demo takeover passed\n";
    }
    std::cout << "Delayed launch, F11, Ctrl+F10, map-to-aircraft selection, F9 and " << towers << " airport tower queries, ground crash, camera handoff and post-crash orbit passed\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
