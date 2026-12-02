cmake_minimum_required(VERSION 3.30)
project(su27_flanker VERSION 0.1.0 LANGUAGES C CXX)
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  message(FATAL_ERROR "Build the C++ code with GCC: set CMAKE_CXX_COMPILER to your g++ executable")
endif()
if(APPLE)
  enable_language(OBJC)
endif()
option(FLANKER_STATIC_RUNTIME "Link compiler runtimes statically" ${MINGW})
if(FLANKER_STATIC_RUNTIME)
  if(MINGW)
    add_link_options(-static)
  else()
    add_link_options("$<$<LINK_LANG_AND_ID:CXX,GNU,Clang>:-static-libgcc;-static-libstdc++>")
  endif()
endif()

set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
include(cmake/dependencies.cmake)
include(CTest)

function(configure_first_party target)
  target_compile_features(${target} PUBLIC cxx_std_26)
  target_include_directories(${target} PUBLIC "${PROJECT_SOURCE_DIR}/src")
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  target_compile_options(${target} PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall;-Wextra;-Wpedantic;-Wconversion;-ffp-contract=off>
  )
  if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU"
      AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 16
      AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 17)
    # GCC PR125151: use the runtime exception definitions in C++26 Debug builds.
    target_compile_definitions(${target} PRIVATE $<$<CONFIG:Debug>:__cpp_lib_constexpr_exceptions=0>)
  endif()
endfunction()

add_library(flanker_core
  src/render/video.cpp src/render/video.h
  src/network/session_flow.cpp src/network/session_flow.h
  src/network/session_actions.cpp src/network/session_actions.h
  src/network/session_commands.cpp src/network/session_commands.h
  src/network/actor_replication.cpp src/network/actor_replication.h
  src/network/transport.cpp src/network/transport.h
  src/network/session_protocol.cpp src/network/session_protocol.h
  src/network/remote_aircraft.cpp src/network/remote_aircraft.h
  src/network/actor_codec.cpp src/network/actor_codec.h
  src/network/datagram.cpp src/network/datagram.h
  src/network/reliability.cpp src/network/reliability.h
  src/simulation/detail/presentation.cpp src/simulation/detail/presentation.h
  src/resources/detail/terrain_partition.cpp src/resources/detail/terrain_partition.h
  src/gui/resources.cpp src/gui/resources.h
  src/resources/editor_catalog.cpp src/resources/editor_catalog.h
  src/editor/aircraft_rules.cpp src/editor/aircraft_rules.h
  src/editor/mission_rules.cpp src/editor/mission_rules.h
  src/editor/defaults.cpp src/editor/defaults.h
  src/audio/mixer.cpp src/audio/mixer.h
  src/audio/mission_audio.cpp src/audio/mission_audio.h
  src/simulation/mission_preparation.cpp
  src/simulation/mission_runtime.cpp src/simulation/mission_runtime.h
  src/simulation/detail/mission_save.cpp src/simulation/detail/mission_save.h
  src/simulation/detail/mission_tasks.cpp src/simulation/detail/mission_tasks.h
  src/simulation/detail/mission_rules.cpp src/simulation/detail/mission_rules.h
  src/simulation/mission_persistence.cpp
  src/simulation/mission_telemetry.cpp
  src/simulation/detail/mission_runtime_state.h src/simulation/detail/mission_runtime_connections.cpp
  src/simulation/detail/mission_runtime_network.cpp
  src/simulation/detail/mission_runtime_combat.cpp src/simulation/detail/mission_runtime_lifetime.cpp
  src/simulation/detail/surface_batteries.cpp src/simulation/detail/surface_batteries.h
  src/simulation/detail/surface_units.cpp src/simulation/detail/surface_units.h src/simulation/detail/temporary_state.h
  src/simulation/detail/surface_weapons.cpp src/simulation/detail/surface_weapons.h
  src/simulation/detail/surface_sensors.cpp src/simulation/detail/surface_sensors.h
  src/simulation/detail/shared_contacts.cpp src/simulation/detail/shared_contacts.h
  src/simulation/detail/ai_pursuit.cpp src/simulation/detail/ai_vectors.h
  src/simulation/detail/ai_formation.cpp src/simulation/detail/ai_combat.cpp
  src/simulation/ballistics.cpp src/simulation/ballistics.h
  src/simulation/detail/ai_ground_attack.cpp src/simulation/detail/ai_defence.cpp
  src/simulation/detail/ai_tick.cpp src/simulation/detail/ai_events.cpp src/simulation/detail/mission_spawn.cpp src/simulation/detail/task_queue.cpp src/simulation/detail/player_aircraft.cpp src/simulation/detail/player_systems.cpp src/simulation/detail/player_keys.cpp src/simulation/detail/player_tick.cpp
  src/simulation/detail/player_bomb_aim.cpp
  src/simulation/detail/player_weapon_aim.cpp
  src/simulation/detail/player_sensor_tick.cpp
  src/simulation/detail/player_ground_sensors.cpp
  src/simulation/detail/player_sensors.cpp src/simulation/detail/player_sensors.h src/simulation/detail/player_weapon_selection.cpp
  src/simulation/detail/weapon_deployment.cpp src/simulation/detail/weapon_deployment.h
  src/simulation/detail/destruction.cpp src/simulation/detail/destruction.h
  src/simulation/detail/ejection.cpp src/simulation/detail/ejection.h
  src/simulation/detail/effects.cpp src/simulation/detail/effects.h
  src/simulation/detail/explosions.cpp src/simulation/detail/explosions.h
  src/simulation/detail/damage.cpp src/simulation/detail/damage.h
  src/simulation/detail/damage_fragments.cpp src/simulation/detail/damage_fragments.h
  src/simulation/detail/missile.cpp src/simulation/detail/missile.h
  src/simulation/detail/ballistic_actor.cpp src/simulation/detail/ballistic_actor.h
  src/simulation/detail/bomb.cpp src/simulation/detail/bomb.h
  src/simulation/detail/scenery.cpp src/simulation/detail/scenery.h
  src/simulation/detail/scenery_history.cpp src/simulation/detail/scenery_history.h
  src/simulation/detail/ground_collision.cpp src/simulation/detail/object_contact.cpp src/simulation/detail/collision_schedule.cpp src/simulation/detail/ground_collision.h
  src/simulation/sensor_math.cpp src/simulation/sensor_math.h
  src/simulation/detail/formation.cpp src/simulation/detail/formation.h
  src/simulation/detail/ai_airport.cpp
  src/simulation/detail/ai_preparation.cpp
  src/simulation/detail/ai_aircraft.cpp src/simulation/detail/ai_aircraft.h
  src/simulation/detail/aircraft.cpp src/simulation/detail/aircraft.h
  src/simulation/detail/world_state.cpp src/simulation/detail/world_state.h
  src/simulation/payloads.cpp src/simulation/payloads.h
  src/flight/airports.cpp src/flight/airports.h
  src/flight/actuators.cpp src/flight/actuators.h
  src/flight/controller.cpp src/flight/controller.h src/flight/model.h
  src/flight/atmosphere.cpp src/flight/atmosphere.h
  src/flight/detail/dynamics.cpp
  src/flight/detail/environment.cpp src/flight/detail/environment.h
  src/flight/detail/initialise.cpp
  src/flight/detail/movement.cpp src/flight/detail/movement.h
  src/flight/detail/approach.h
  src/flight/detail/navigation.cpp src/flight/detail/navigation.h
  src/flight/detail/preparation.cpp
  src/flight/detail/player_state.h src/flight/detail/player_probe.h
  src/flight/engines.cpp src/flight/engines.h
  src/flight/player.cpp src/flight/player.h
  src/flight/terrain_queries.cpp src/flight/terrain_queries.h
  src/flight/input.cpp
  src/flight/keyboard.cpp src/flight/input.h
  src/io/binary.cpp src/io/binary.h
  src/io/state_record.h src/io/address_space.h
  src/math/attitude.cpp src/math/attitude.h
  src/math/fixed.cpp src/math/fixed.h
  src/render/detail/cameras.cpp src/render/detail/cameras.h
  src/render/detail/tactical_map.cpp src/render/detail/tactical_map.h src/render/detail/map_palette.h
  src/render/detail/cockpit_views.cpp src/render/detail/cockpit_views.h
  src/render/animation.cpp src/render/animation.h
  src/render/actor_animation.cpp src/render/actor_animation.h
  src/render/scene.h
  src/simulation/mission_scene.cpp
  src/simulation/mission_input.cpp
  src/render/actors.cpp src/render/actors.h
  src/render/flight_view.cpp src/render/flight_view.h src/render/observer.cpp
  src/render/mission_clock.cpp
  src/render/detail/special_views.cpp
  src/render/tactical_map.cpp src/render/tactical_map.h
  src/render/cockpit.cpp src/render/cockpit.h
  src/render/cockpit_hud.cpp
  src/render/mirrors.cpp src/render/mirrors.h
  src/render/instruments/gauges.cpp src/render/instruments/gauges.h
  src/render/instruments/overlays.cpp src/render/instruments/overlays.h
  src/render/instruments/state.cpp src/render/instruments/state.h
  src/render/instruments/hdd.cpp src/render/instruments/hdd.h
  src/render/instruments/hud.cpp src/render/instruments/hud.h
  src/render/clip.cpp src/render/clip.h
  src/render/geometry.cpp src/render/geometry.h
  src/render/lighting.cpp src/render/lighting.h
  src/render/models.cpp src/render/models.h
  src/render/opengl_commands.cpp src/render/opengl_commands.h
  src/render/raster.cpp src/render/raster.h
  src/render/plumes.cpp src/render/plumes.h
  src/render/trails.cpp src/render/trails.h
  src/render/types.h
  src/render/world.cpp src/render/world.h
  src/resources/game_data.cpp src/resources/game_data.h
  src/resources/validation.cpp src/resources/validation.h
  src/resources/resource_bank.cpp src/resources/resource_bank.h
  src/io/crc16.cpp src/io/crc16.h
  src/resources/data_tables.cpp src/resources/data_tables.h
  src/resources/image.cpp src/resources/image.h
  src/resources/font.cpp src/resources/font.h
  src/resources/mission.cpp src/resources/mission.h
  src/resources/debrief.cpp src/resources/debrief.h
  src/resources/recording.cpp src/resources/recording.h
  src/resources/shape.cpp src/resources/shape.h
  src/resources/terrain.cpp src/resources/terrain.h
)
configure_first_party(flanker_core)
target_include_directories(flanker_core SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}")
target_compile_definitions(flanker_core PRIVATE VECTORSTORM_NO_BOOST)

add_library(flanker_network_io src/platform/network_peer.cpp src/platform/network_peer.h)
configure_first_party(flanker_network_io)
target_link_libraries(flanker_network_io PUBLIC flanker_core)
if(WIN32)
  target_link_libraries(flanker_network_io PRIVATE ws2_32)
endif()
add_executable(flanker_network_socket_check tools/network_socket_check.cpp)
configure_first_party(flanker_network_socket_check)
target_link_libraries(flanker_network_socket_check PRIVATE flanker_network_io)

add_executable(flanker_network_socket_mission_check tools/network_socket_mission_check.cpp)
configure_first_party(flanker_network_socket_mission_check)
target_link_libraries(flanker_network_socket_mission_check PRIVATE flanker_network_io)

add_executable(flanker_mission_trace tools/mission_trace.cpp)
configure_first_party(flanker_mission_trace)
target_link_libraries(flanker_mission_trace PRIVATE flanker_core)
add_executable(flanker_landing_trace tools/landing_trace.cpp)
configure_first_party(flanker_landing_trace)
target_link_libraries(flanker_landing_trace PRIVATE flanker_core)

add_executable(flanker_run_mission tools/run_mission.cpp)
configure_first_party(flanker_run_mission)
target_link_libraries(flanker_run_mission PRIVATE flanker_core)

add_executable(flanker_surface_sensor_check tools/surface_sensor_check.cpp)
configure_first_party(flanker_surface_sensor_check)
target_link_libraries(flanker_surface_sensor_check PRIVATE flanker_core)

add_executable(flanker_surface_weapon_check tools/surface_weapon_check.cpp)
configure_first_party(flanker_surface_weapon_check)
target_link_libraries(flanker_surface_weapon_check PRIVATE flanker_core)

add_executable(flanker_surface_unit_check tools/surface_unit_check.cpp)
configure_first_party(flanker_surface_unit_check)
target_link_libraries(flanker_surface_unit_check PRIVATE flanker_core)

add_executable(flanker_surface_battery_check tools/surface_battery_check.cpp)
configure_first_party(flanker_surface_battery_check)
target_link_libraries(flanker_surface_battery_check PRIVATE flanker_core)

add_executable(flanker_data_check tools/data_check.cpp)
configure_first_party(flanker_data_check)
target_link_libraries(flanker_data_check PRIVATE flanker_core)

add_executable(flanker_render_flight tools/render_flight.cpp)
configure_first_party(flanker_render_flight)
target_link_libraries(flanker_render_flight PRIVATE flanker_core)

add_executable(flanker_render_dos_demo tools/render_dos_demo.cpp src/platform/opengl_scene.cpp src/platform/window.cpp)
configure_first_party(flanker_render_dos_demo)
target_link_libraries(flanker_render_dos_demo PRIVATE flanker_core glfw OpenGL::GL Boost::program_options)

add_executable(flanker_instrument_check tools/instrument_check.cpp)
configure_first_party(flanker_instrument_check)
target_link_libraries(flanker_instrument_check PRIVATE flanker_core)

add_executable(flanker_instrument_pixels tools/instrument_pixels.cpp)
configure_first_party(flanker_instrument_pixels)
target_link_libraries(flanker_instrument_pixels PRIVATE flanker_core)

add_executable(flanker_hdd_check tools/hdd_check.cpp)
configure_first_party(flanker_hdd_check)
target_link_libraries(flanker_hdd_check PRIVATE flanker_core)

add_executable(flanker_hud_check tools/hud_check.cpp)
configure_first_party(flanker_hud_check)
target_link_libraries(flanker_hud_check PRIVATE flanker_core)

add_executable(flanker_ai_pursuit_check tools/ai_pursuit_check.cpp)
configure_first_party(flanker_ai_pursuit_check)
target_link_libraries(flanker_ai_pursuit_check PRIVATE flanker_core)

add_executable(flanker_formation_check tools/formation_check.cpp)
configure_first_party(flanker_formation_check)
target_link_libraries(flanker_formation_check PRIVATE flanker_core)

add_executable(flanker_ai_airport_check tools/ai_airport_check.cpp)
configure_first_party(flanker_ai_airport_check)
target_link_libraries(flanker_ai_airport_check PRIVATE flanker_core)

add_executable(flanker_ai_update_check tools/ai_update_check.cpp)
configure_first_party(flanker_ai_update_check)
target_link_libraries(flanker_ai_update_check PRIVATE flanker_core)

add_executable(flanker_ai_navigation_check tools/ai_navigation_check.cpp)
configure_first_party(flanker_ai_navigation_check)
target_link_libraries(flanker_ai_navigation_check PRIVATE flanker_core)

add_executable(flanker_aircraft_check tools/aircraft_check.cpp)
configure_first_party(flanker_aircraft_check)
target_link_libraries(flanker_aircraft_check PRIVATE flanker_core)

add_executable(flanker_world_state_check tools/world_state_check.cpp)
configure_first_party(flanker_world_state_check)
target_link_libraries(flanker_world_state_check PRIVATE flanker_core)

add_executable(flanker_payload_check tools/payload_check.cpp)
configure_first_party(flanker_payload_check)
target_link_libraries(flanker_payload_check PRIVATE flanker_core)

add_executable(flanker_camera_check tools/camera_check.cpp)
configure_first_party(flanker_camera_check)
target_link_libraries(flanker_camera_check PRIVATE flanker_core)

add_executable(flanker_animation_check tools/animation_check.cpp)
configure_first_party(flanker_animation_check)
target_link_libraries(flanker_animation_check PRIVATE flanker_core)

add_executable(flanker_trail_check tools/trail_check.cpp)
configure_first_party(flanker_trail_check)
target_link_libraries(flanker_trail_check PRIVATE flanker_core)

add_executable(flanker_environment_check tools/environment_check.cpp)
configure_first_party(flanker_environment_check)
target_link_libraries(flanker_environment_check PRIVATE flanker_core)

add_executable(flanker_lighting_check tools/lighting_check.cpp)
configure_first_party(flanker_lighting_check)
target_link_libraries(flanker_lighting_check PRIVATE flanker_core)

add_executable(flanker_navigation_check tools/navigation_check.cpp)
configure_first_party(flanker_navigation_check)
target_link_libraries(flanker_navigation_check PRIVATE flanker_core)

add_executable(flanker_simulate tools/simulate.cpp)
configure_first_party(flanker_simulate)
target_link_libraries(flanker_simulate PRIVATE flanker_core)

add_executable(flanker_geography_check tools/geography_check.cpp)
configure_first_party(flanker_geography_check)
target_link_libraries(flanker_geography_check PRIVATE flanker_core)

add_executable(flanker_flight_check tools/flight_check.cpp)
configure_first_party(flanker_flight_check)
target_link_libraries(flanker_flight_check PRIVATE flanker_core)

add_executable(flanker_render_model tools/render_model.cpp)
configure_first_party(flanker_render_model)
target_link_libraries(flanker_render_model PRIVATE flanker_core)

add_executable(flanker_render_world tools/render_world.cpp)
configure_first_party(flanker_render_world)
target_link_libraries(flanker_render_world PRIVATE flanker_core)

if(APPLE)
  # CoreAudio headers use blocks; compile this translation unit with Apple Clang.
  set_source_files_properties(src/platform/miniaudio_implementation.c PROPERTIES LANGUAGE OBJC)
endif()
add_library(flanker_audio_device STATIC src/platform/miniaudio_implementation.c)
target_include_directories(flanker_audio_device SYSTEM PUBLIC "${miniaudio_SOURCE_DIR}")
target_link_libraries(flanker_audio_device PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

add_executable(flanker
  src/platform/audio_output.cpp src/platform/audio_output.h
  src/platform/opengl_scene.cpp src/platform/opengl_scene.h
  src/main.cpp
  src/platform/data_directory.cpp src/platform/data_directory.h
  src/platform/network_menu.cpp src/platform/network_menu.h
  src/gui/widgets.cpp src/gui/widgets.h
  src/platform/mission_editor.cpp src/platform/mission_editor.h
  src/platform/editor_dialogs.cpp src/platform/editor_workspace.cpp
  src/platform/debrief_menu.cpp src/platform/debrief_menu.h
  src/platform/user_files.cpp src/platform/user_files.h
  src/platform/settings.cpp src/platform/settings.h
  src/platform/window.cpp src/platform/window.h
)
configure_first_party(flanker)
target_link_libraries(flanker PRIVATE flanker_audio_device flanker_core flanker_network_io glfw OpenGL::GL Boost::program_options)

include(cmake/assets.cmake)
flanker_asset_files("${PROJECT_SOURCE_DIR}/assets" FLANKER_ASSET_FILES)
add_custom_target(flanker_assets ALL
  COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${PROJECT_SOURCE_DIR}/assets" "-DDESTINATION=$<TARGET_FILE_DIR:flanker>/assets" -P "${PROJECT_SOURCE_DIR}/cmake/stage_assets.cmake"
  VERBATIM
)
add_dependencies(flanker flanker_assets)

if(BUILD_TESTING)
  add_executable(flanker_core_tests tests/core_tests.cpp)
  configure_first_party(flanker_core_tests)
  target_link_libraries(flanker_core_tests PRIVATE flanker_core)
  add_test(NAME core COMMAND flanker_core_tests)
  add_executable(flanker_video_check tools/video_check.cpp)
  configure_first_party(flanker_video_check)
  target_link_libraries(flanker_video_check PRIVATE flanker_core)
  add_test(NAME redux_video COMMAND flanker_video_check "${PROJECT_SOURCE_DIR}/assets")

  add_executable(flanker_route_clearance_check tools/route_clearance_check.cpp)
  configure_first_party(flanker_route_clearance_check)
  target_link_libraries(flanker_route_clearance_check PRIVATE flanker_core)
  add_test(NAME route_clearance COMMAND flanker_route_clearance_check "${PROJECT_SOURCE_DIR}/assets")

  add_executable(flanker_mig29_mod_check tests/mig29_mod.cpp)
  configure_first_party(flanker_mig29_mod_check)
  target_link_libraries(flanker_mig29_mod_check PRIVATE flanker_core)
  add_test(NAME mig29_mod COMMAND flanker_mig29_mod_check "${PROJECT_SOURCE_DIR}/assets")
  add_test(NAME mig29_launcher COMMAND flanker --mig-29 --mission air1.mis --list-follow)
  set_tests_properties(mig29_launcher PROPERTIES PASS_REGULAR_EXPRESSION "Me +MiG-29")

  add_executable(flanker_f15_player_check tests/f15_player.cpp)
  configure_first_party(flanker_f15_player_check)
  target_link_libraries(flanker_f15_player_check PRIVATE flanker_core)
  add_test(NAME f15_player COMMAND flanker_f15_player_check "${PROJECT_SOURCE_DIR}/assets")
  add_test(NAME f15_launcher COMMAND flanker --f-15 --mission general6.mis --list-follow)
  set_tests_properties(f15_launcher PROPERTIES PASS_REGULAR_EXPRESSION "Me +F-15")

  add_executable(flanker_near_projection_check tools/near_projection_check.cpp)
  configure_first_party(flanker_near_projection_check)
  target_link_libraries(flanker_near_projection_check PRIVATE flanker_core)
  add_test(NAME near_projection COMMAND flanker_near_projection_check "${PROJECT_SOURCE_DIR}/assets")

  add_executable(flanker_user_files_check tools/user_files_check.cpp src/platform/user_files.cpp)
  configure_first_party(flanker_user_files_check)
  target_link_libraries(flanker_user_files_check PRIVATE flanker_core)
  add_test(NAME user_files COMMAND flanker_user_files_check)
  add_executable(flanker_editor_ui_check tools/editor_ui_check.cpp src/gui/widgets.cpp src/platform/window.cpp)
  configure_first_party(flanker_editor_ui_check)
  target_link_libraries(flanker_editor_ui_check PRIVATE flanker_core glfw OpenGL::GL)
  add_test(NAME editor_ui COMMAND flanker_editor_ui_check "${PROJECT_SOURCE_DIR}/assets")
  add_executable(flanker_editor_workflow_check tools/editor_workflow_check.cpp src/gui/widgets.cpp src/platform/window.cpp src/platform/mission_editor.cpp src/platform/editor_dialogs.cpp src/platform/editor_workspace.cpp src/platform/settings.cpp src/platform/user_files.cpp)
  configure_first_party(flanker_editor_workflow_check)
  target_link_libraries(flanker_editor_workflow_check PRIVATE flanker_core glfw OpenGL::GL)
  add_test(NAME editor_workflow COMMAND flanker_editor_workflow_check "${PROJECT_SOURCE_DIR}/assets")
  set_tests_properties(editor_workflow PROPERTIES ENVIRONMENT "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-editor-data;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-editor-config;APPDATA=${CMAKE_CURRENT_BINARY_DIR}/test-editor-data")
  add_executable(flanker_input_integration_check tools/input_integration_check.cpp src/platform/window.cpp)
  configure_first_party(flanker_input_integration_check)
  target_link_libraries(flanker_input_integration_check PRIVATE flanker_core glfw OpenGL::GL)
  add_test(NAME flight_input_integration COMMAND flanker_input_integration_check "${PROJECT_SOURCE_DIR}/assets")
  add_test(NAME network_socket COMMAND flanker_network_socket_check)
  set_tests_properties(network_socket PROPERTIES TIMEOUT 30)
  option(FLANKER_TEST_OPENGL "Run display-dependent OpenGL integration checks" OFF)
  if(FLANKER_TEST_OPENGL)
    add_test(NAME opengl_scene COMMAND flanker_opengl_scene_check "${PROJECT_SOURCE_DIR}/assets")
    set_tests_properties(opengl_scene PROPERTIES TIMEOUT 30)
  endif()
  add_test(NAME bundled_resources COMMAND flanker_data_check "${PROJECT_SOURCE_DIR}/assets")
  add_test(NAME bundled_flight COMMAND flanker_run_mission "${PROJECT_SOURCE_DIR}/assets" "${PROJECT_SOURCE_DIR}/assets/mission/t_freef.mis" 160)
  add_test(NAME asset_discovery COMMAND flanker --check-data)
  add_test(NAME launcher_option_order COMMAND flanker --inspect --flight --host --port=10325 --local-port 0 --check-data)
  add_test(NAME launcher_invalid_value COMMAND flanker --frames 12x --check-data)
  set_tests_properties(launcher_invalid_value PROPERTIES WILL_FAIL TRUE)
  set_tests_properties(asset_discovery PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles")
  # Build only the executables exercised by CTest, not the original-code
  # comparison tools whose fixtures live in the analysis repository.
  add_custom_target(flanker_test_binaries DEPENDS
    flanker_video_check flanker_core_tests flanker_user_files_check flanker_editor_ui_check flanker_mig29_mod_check flanker_f15_player_check
    flanker_editor_workflow_check flanker_input_integration_check flanker_view_flow_check flanker_near_projection_check flanker_route_clearance_check
    flanker_network_socket_check flanker_data_check flanker_run_mission flanker_replay_check flanker_dos_demo_check flanker_windows_demo_check flanker_render_dos_demo flanker)
  if(FLANKER_TEST_OPENGL)
    add_dependencies(flanker_test_binaries flanker_opengl_scene_check)
  endif()
endif()

add_executable(flanker_ai_formation_check tools/ai_formation_check.cpp)
configure_first_party(flanker_ai_formation_check)
target_link_libraries(flanker_ai_formation_check PRIVATE flanker_core)

add_executable(flanker_ai_combat_check tools/ai_combat_check.cpp)
configure_first_party(flanker_ai_combat_check)
target_link_libraries(flanker_ai_combat_check PRIVATE flanker_core)

add_executable(flanker_ballistics_check tools/ballistics_check.cpp)
configure_first_party(flanker_ballistics_check)
target_link_libraries(flanker_ballistics_check PRIVATE flanker_core)

add_executable(flanker_ai_ground_attack_check tools/ai_ground_attack_check.cpp)
configure_first_party(flanker_ai_ground_attack_check)
target_link_libraries(flanker_ai_ground_attack_check PRIVATE flanker_core)

add_executable(flanker_ai_defence_check tools/ai_defence_check.cpp)
configure_first_party(flanker_ai_defence_check)
target_link_libraries(flanker_ai_defence_check PRIVATE flanker_core)

add_executable(flanker_ai_sequence_check tools/ai_sequence_check.cpp)
configure_first_party(flanker_ai_sequence_check)
target_link_libraries(flanker_ai_sequence_check PRIVATE flanker_core)

add_executable(flanker_ai_event_check tools/ai_event_check.cpp)
configure_first_party(flanker_ai_event_check)
target_link_libraries(flanker_ai_event_check PRIVATE flanker_core)

add_executable(flanker_mission_spawn_check tools/mission_spawn_check.cpp)
configure_first_party(flanker_mission_spawn_check)
target_link_libraries(flanker_mission_spawn_check PRIVATE flanker_core)

add_executable(flanker_task_check tools/task_check.cpp)
configure_first_party(flanker_task_check)
target_link_libraries(flanker_task_check PRIVATE flanker_core)

add_executable(flanker_player_start_check tools/player_start_check.cpp)
configure_first_party(flanker_player_start_check)
target_link_libraries(flanker_player_start_check PRIVATE flanker_core)

add_executable(flanker_player_systems_check tools/player_systems_check.cpp)
configure_first_party(flanker_player_systems_check)
target_link_libraries(flanker_player_systems_check PRIVATE flanker_core)

add_executable(flanker_player_tick_check tools/player_tick_check.cpp)
configure_first_party(flanker_player_tick_check)
target_link_libraries(flanker_player_tick_check PRIVATE flanker_core)

add_executable(flanker_object_contact_check tools/object_contact_check.cpp)
configure_first_party(flanker_object_contact_check)
target_link_libraries(flanker_object_contact_check PRIVATE flanker_core)

add_executable(flanker_collision_schedule_check tools/collision_schedule_check.cpp)
configure_first_party(flanker_collision_schedule_check)
target_link_libraries(flanker_collision_schedule_check PRIVATE flanker_core)

add_executable(flanker_scenery_check tools/scenery_check.cpp)
configure_first_party(flanker_scenery_check)
target_link_libraries(flanker_scenery_check PRIVATE flanker_core)

add_executable(flanker_bomb_check tools/bomb_check.cpp)
configure_first_party(flanker_bomb_check)
target_link_libraries(flanker_bomb_check PRIVATE flanker_core)

add_executable(flanker_bomb_sequence_check tools/bomb_sequence_check.cpp)
configure_first_party(flanker_bomb_sequence_check)
target_link_libraries(flanker_bomb_sequence_check PRIVATE flanker_core)

add_executable(flanker_ballistic_actor_check tools/ballistic_actor_check.cpp)
configure_first_party(flanker_ballistic_actor_check)
target_link_libraries(flanker_ballistic_actor_check PRIVATE flanker_core)

add_executable(flanker_missile_check tools/missile_check.cpp)
configure_first_party(flanker_missile_check)
target_link_libraries(flanker_missile_check PRIVATE flanker_core)

add_executable(flanker_missile_sequence_check tools/missile_sequence_check.cpp)
configure_first_party(flanker_missile_sequence_check)
target_link_libraries(flanker_missile_sequence_check PRIVATE flanker_core)

add_executable(flanker_damage_check tools/damage_check.cpp)
configure_first_party(flanker_damage_check)
target_link_libraries(flanker_damage_check PRIVATE flanker_core)

add_executable(flanker_explosion_check tools/explosion_check.cpp)
configure_first_party(flanker_explosion_check)
target_link_libraries(flanker_explosion_check PRIVATE flanker_core)

add_executable(flanker_effect_check tools/effect_check.cpp)
configure_first_party(flanker_effect_check)
target_link_libraries(flanker_effect_check PRIVATE flanker_core)

add_executable(flanker_trail_actor_check tools/trail_actor_check.cpp)
configure_first_party(flanker_trail_actor_check)
target_link_libraries(flanker_trail_actor_check PRIVATE flanker_core)

add_executable(flanker_destruction_check tools/destruction_check.cpp)
configure_first_party(flanker_destruction_check)
target_link_libraries(flanker_destruction_check PRIVATE flanker_core)

add_executable(flanker_plume_check tools/plume_check.cpp)
configure_first_party(flanker_plume_check)
target_link_libraries(flanker_plume_check PRIVATE flanker_core)

add_executable(flanker_player_sensor_check tools/player_sensor_check.cpp)
configure_first_party(flanker_player_sensor_check)
target_link_libraries(flanker_player_sensor_check PRIVATE flanker_core)

add_executable(flanker_weapon_deployment_check tools/weapon_deployment_check.cpp)
configure_first_party(flanker_weapon_deployment_check)
target_link_libraries(flanker_weapon_deployment_check PRIVATE flanker_core)

add_executable(flanker_ground_sensor_check tools/ground_sensor_check.cpp)
configure_first_party(flanker_ground_sensor_check)
target_link_libraries(flanker_ground_sensor_check PRIVATE flanker_core)

add_executable(flanker_weapon_aim_check tools/weapon_aim_check.cpp)
configure_first_party(flanker_weapon_aim_check)
target_link_libraries(flanker_weapon_aim_check PRIVATE flanker_core)

add_executable(flanker_sensor_tick_check tools/sensor_tick_check.cpp)
configure_first_party(flanker_sensor_tick_check)
target_link_libraries(flanker_sensor_tick_check PRIVATE flanker_core)

add_executable(flanker_ejection_check tools/ejection_check.cpp)
configure_first_party(flanker_ejection_check)
target_link_libraries(flanker_ejection_check PRIVATE flanker_core)

add_executable(flanker_scene_animation_check tools/scene_animation_check.cpp)
configure_first_party(flanker_scene_animation_check)
target_link_libraries(flanker_scene_animation_check PRIVATE flanker_core)

add_executable(flanker_render_mission tools/render_mission.cpp)
configure_first_party(flanker_render_mission)
target_link_libraries(flanker_render_mission PRIVATE flanker_core)

add_executable(flanker_keyboard_check tools/keyboard_check.cpp)
configure_first_party(flanker_keyboard_check)
target_link_libraries(flanker_keyboard_check PRIVATE flanker_core)

add_executable(flanker_audio_check tools/audio_check.cpp)
configure_first_party(flanker_audio_check)
target_link_libraries(flanker_audio_check PRIVATE flanker_core)

add_executable(flanker_audio_device_check tools/audio_device_check.cpp src/platform/audio_output.cpp)
configure_first_party(flanker_audio_device_check)
target_link_libraries(flanker_audio_device_check PRIVATE flanker_core flanker_audio_device)

add_executable(flanker_cockpit_view_check tools/cockpit_view_check.cpp)
configure_first_party(flanker_cockpit_view_check)
target_link_libraries(flanker_cockpit_view_check PRIVATE flanker_core)

add_executable(flanker_tactical_map_check tools/tactical_map_check.cpp)
configure_first_party(flanker_tactical_map_check)
target_link_libraries(flanker_tactical_map_check PRIVATE flanker_core)

add_executable(flanker_mirror_check tools/mirror_check.cpp)
configure_first_party(flanker_mirror_check)
target_link_libraries(flanker_mirror_check PRIVATE flanker_core)

add_executable(flanker_debrief_check tools/debrief_check.cpp)
configure_first_party(flanker_debrief_check)
target_link_libraries(flanker_debrief_check PRIVATE flanker_core)

add_executable(flanker_recording_check tools/recording_check.cpp)
configure_first_party(flanker_recording_check)
target_link_libraries(flanker_recording_check PRIVATE flanker_core)

add_executable(flanker_replay_check tools/replay_check.cpp)
configure_first_party(flanker_replay_check)
target_link_libraries(flanker_replay_check PRIVATE flanker_core)
if(BUILD_TESTING)
  add_executable(flanker_dos_demo_check tools/dos_demo_check.cpp)
  configure_first_party(flanker_dos_demo_check)
  target_link_libraries(flanker_dos_demo_check PRIVATE flanker_core)
  add_test(NAME dos_demo COMMAND flanker_dos_demo_check "${PROJECT_SOURCE_DIR}/assets")
  add_executable(flanker_windows_demo_check tools/windows_demo_check.cpp)
  configure_first_party(flanker_windows_demo_check)
  target_link_libraries(flanker_windows_demo_check PRIVATE flanker_core)
  add_test(NAME windows_demo COMMAND flanker_windows_demo_check "${PROJECT_SOURCE_DIR}/assets")
  add_test(NAME conflicting_demos COMMAND flanker --demo-win --demo-dos --check-data)
  set_tests_properties(conflicting_demos PROPERTIES WILL_FAIL TRUE)
  add_test(NAME demo_capture_distance COMMAND flanker_render_dos_demo "${PROJECT_SOURCE_DIR}/assets" --print-settings)
  add_test(NAME demo_capture_options COMMAND flanker_render_dos_demo --damage-fragment-multiplier=1 "${PROJECT_SOURCE_DIR}/assets" --print-settings --damage-fragment-multiplier 8)
  set_tests_properties(demo_capture_options PROPERTIES PASS_REGULAR_EXPRESSION "8x damage fragments")
  set_tests_properties(demo_capture_distance PROPERTIES PASS_REGULAR_EXPRESSION "^Flat software, 12x detail distance, mirrors on, scenery detail 3")
  add_test(NAME supplied_recording COMMAND flanker_replay_check "${PROJECT_SOURCE_DIR}/assets" "${PROJECT_SOURCE_DIR}/assets/mission/aeros_s.trk")
  add_test(NAME supplied_smoke_recording COMMAND flanker_replay_check "${PROJECT_SOURCE_DIR}/assets" "${PROJECT_SOURCE_DIR}/assets/mission/bonus/missions/flying/stuntx.trk")
  add_test(NAME supplied_delayed_recording COMMAND flanker_replay_check "${PROJECT_SOURCE_DIR}/assets" "${PROJECT_SOURCE_DIR}/assets/mission/bonus/missions/campaign/emailcam/sm_vs_mb/mb1-1400.trk" 1200)
endif()

add_executable(flanker_joystick_check tools/joystick_check.cpp)
configure_first_party(flanker_joystick_check)
target_link_libraries(flanker_joystick_check PRIVATE flanker_core)

add_executable(flanker_scenery_history_check tools/scenery_history_check.cpp)
configure_first_party(flanker_scenery_history_check)
target_link_libraries(flanker_scenery_history_check PRIVATE flanker_core)

add_executable(flanker_mission_rules_check tools/mission_rules_check.cpp)
configure_first_party(flanker_mission_rules_check)
target_link_libraries(flanker_mission_rules_check PRIVATE flanker_core)

add_executable(flanker_mission_tasks_check tools/mission_tasks_check.cpp)
configure_first_party(flanker_mission_tasks_check)
target_link_libraries(flanker_mission_tasks_check PRIVATE flanker_core)

add_executable(flanker_mission_save_check tools/mission_save_check.cpp)
configure_first_party(flanker_mission_save_check)
target_link_libraries(flanker_mission_save_check PRIVATE flanker_core)

add_executable(flanker_save_roundtrip_check tools/save_roundtrip_check.cpp)
configure_first_party(flanker_save_roundtrip_check)
target_link_libraries(flanker_save_roundtrip_check PRIVATE flanker_core)

add_executable(flanker_recovery_flight_check tools/recovery_flight_check.cpp)
target_link_libraries(flanker_recovery_flight_check PRIVATE flanker_core)
configure_first_party(flanker_recovery_flight_check)
add_executable(flanker_recovery_check tools/recovery_check.cpp)
configure_first_party(flanker_recovery_check)
target_link_libraries(flanker_recovery_check PRIVATE flanker_core)

add_executable(flanker_mission_initialise_trace tools/mission_initialise_trace.cpp)
configure_first_party(flanker_mission_initialise_trace)
target_link_libraries(flanker_mission_initialise_trace PRIVATE flanker_core)

add_executable(flanker_mission_preparation_check tools/mission_preparation_check.cpp)
configure_first_party(flanker_mission_preparation_check)
target_link_libraries(flanker_mission_preparation_check PRIVATE flanker_core)

add_executable(flanker_special_view_check tools/special_view_check.cpp)
configure_first_party(flanker_special_view_check)
target_link_libraries(flanker_special_view_check PRIVATE flanker_core)

add_executable(flanker_mission_clock_check tools/mission_clock_check.cpp)
configure_first_party(flanker_mission_clock_check)
target_link_libraries(flanker_mission_clock_check PRIVATE flanker_core)

add_executable(flanker_view_flow_check tools/view_flow_check.cpp)
configure_first_party(flanker_view_flow_check)
target_link_libraries(flanker_view_flow_check PRIVATE flanker_core)

add_executable(flanker_editor_route_check tools/editor_route_check.cpp)
configure_first_party(flanker_editor_route_check)
target_link_libraries(flanker_editor_route_check PRIVATE flanker_core)

add_executable(flanker_editor_permissions_check tools/editor_permissions_check.cpp)
configure_first_party(flanker_editor_permissions_check)
target_link_libraries(flanker_editor_permissions_check PRIVATE flanker_core)

add_executable(flanker_editor_defaults_check tools/editor_defaults_check.cpp)
configure_first_party(flanker_editor_defaults_check)
target_link_libraries(flanker_editor_defaults_check PRIVATE flanker_core)

add_executable(flanker_terrain_partition_check tools/terrain_partition_check.cpp)
configure_first_party(flanker_terrain_partition_check)
target_link_libraries(flanker_terrain_partition_check PRIVATE flanker_core)

add_executable(flanker_cockpit_frame_trace tools/cockpit_frame_trace.cpp)
configure_first_party(flanker_cockpit_frame_trace)
target_link_libraries(flanker_cockpit_frame_trace PRIVATE flanker_core)

add_executable(flanker_presentation_check tools/presentation_check.cpp)
configure_first_party(flanker_presentation_check)
target_link_libraries(flanker_presentation_check PRIVATE flanker_core)

add_executable(flanker_material_check tools/material_check.cpp)
configure_first_party(flanker_material_check)
target_link_libraries(flanker_material_check PRIVATE flanker_core)

add_executable(flanker_datagram_check tools/datagram_check.cpp)
configure_first_party(flanker_datagram_check)
target_link_libraries(flanker_datagram_check PRIVATE flanker_core)

add_executable(flanker_reliability_check tools/reliability_check.cpp)
configure_first_party(flanker_reliability_check)
target_link_libraries(flanker_reliability_check PRIVATE flanker_core)

add_executable(flanker_network_actor_check tools/network_actor_check.cpp)
configure_first_party(flanker_network_actor_check)
target_link_libraries(flanker_network_actor_check PRIVATE flanker_core)

add_executable(flanker_remote_aircraft_check tools/remote_aircraft_check.cpp)
configure_first_party(flanker_remote_aircraft_check)
target_link_libraries(flanker_remote_aircraft_check PRIVATE flanker_core)

add_executable(flanker_session_protocol_check tools/session_protocol_check.cpp)
configure_first_party(flanker_session_protocol_check)
target_link_libraries(flanker_session_protocol_check PRIVATE flanker_core)

add_executable(flanker_transport_check tools/transport_check.cpp)
configure_first_party(flanker_transport_check)
target_link_libraries(flanker_transport_check PRIVATE flanker_core)

add_executable(flanker_actor_replication_check tools/actor_replication_check.cpp)
configure_first_party(flanker_actor_replication_check)
target_link_libraries(flanker_actor_replication_check PRIVATE flanker_core)

add_executable(flanker_session_commands_check tools/session_commands_check.cpp)
configure_first_party(flanker_session_commands_check)
target_link_libraries(flanker_session_commands_check PRIVATE flanker_core)

add_executable(flanker_session_flow_check tools/session_flow_check.cpp)
configure_first_party(flanker_session_flow_check)
target_link_libraries(flanker_session_flow_check PRIVATE flanker_core)

add_executable(flanker_world_network_check tools/world_network_check.cpp)
configure_first_party(flanker_world_network_check)
target_link_libraries(flanker_world_network_check PRIVATE flanker_core)

add_executable(flanker_network_mission_check tools/network_mission_check.cpp)
configure_first_party(flanker_network_mission_check)
target_link_libraries(flanker_network_mission_check PRIVATE flanker_core)

add_executable(flanker_alternate_render_check tools/alternate_render_check.cpp)
configure_first_party(flanker_alternate_render_check)
target_link_libraries(flanker_alternate_render_check PRIVATE flanker_core)

add_executable(flanker_opengl_submission_check tools/opengl_submission_check.cpp)
configure_first_party(flanker_opengl_submission_check)
target_link_libraries(flanker_opengl_submission_check PRIVATE flanker_core)

add_executable(flanker_opengl_scene_check tools/opengl_scene_check.cpp src/platform/opengl_scene.cpp src/platform/window.cpp)
configure_first_party(flanker_opengl_scene_check)
target_link_libraries(flanker_opengl_scene_check PRIVATE flanker_core glfw OpenGL::GL)

add_executable(flanker_opengl_marks_check tools/opengl_marks_check.cpp)
configure_first_party(flanker_opengl_marks_check)
target_link_libraries(flanker_opengl_marks_check PRIVATE flanker_core)

include(cmake/install.cmake)

if(BUILD_TESTING)
  add_test(NAME flight_view_flow COMMAND flanker_view_flow_check "${PROJECT_SOURCE_DIR}/assets" "${PROJECT_SOURCE_DIR}/assets/mission/t_freef.mis")
endif()
