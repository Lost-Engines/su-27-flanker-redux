#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include "math/attitude.h"
#include "math/fixed.h"
#include "flight/input.h"
#include "io/binary.h"
#include "io/crc16.h"
#include "network/datagram.h"
#include "network/reliability.h"
#include "network/session_protocol.h"
#include "network/transport.h"
#include "render/clip.h"
#include "render/geometry.h"
#include "render/lighting.h"
#include "render/raster.h"
#include "resources/data_tables.h"
#include "resources/detail/terrain_partition.h"
#include "resources/font.h"
#include "resources/image.h"
#include "resources/mission.h"
#include "resources/shape.h"
#include "resources/terrain.h"

namespace {

void check(bool const condition, std::string const &message) {
  if(!condition) {
    throw std::runtime_error{message};
  }
}

template<typename function_type>
void rejects(function_type const &function, std::string const &message) {
  try {
    function();
  } catch(flanker::format_error const &) {
    return;
  }
  throw std::runtime_error{"accepted invalid " + message};
}

void put(flanker::bytes &data, size_t const offset, uint64_t const value, size_t const size = 2) {
  for(size_t i{0}; i < size; ++i) {
    data.at(offset + i) = static_cast<uint8_t>(value >> (8 * i));
  }
}

void network_tests() {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::bytes;
  flanker::network::datagram message{1, flanker::network::packet_kind::data, 1023, 0, bytes(500, 42)};
  auto encoded{flanker::network::encode_datagram(message)};
  check(encoded.size() == 512 && flanker::network::decode_datagram(encoded).has_value(), "maximum network payload");
  for(size_t size{0}; size < encoded.size(); ++size) {
    check(!flanker::network::decode_datagram(std::span{encoded}.first(size)), "truncated datagram");
  }
  for(size_t i{12}; i < encoded.size(); ++i) {
    encoded[i] ^= 1;
    check(!flanker::network::decode_datagram(encoded), "corrupt datagram payload");
    encoded[i] ^= 1;
  }
  encoded.push_back(0);
  check(!flanker::network::decode_datagram(encoded), "oversized datagram");
  message.payload.push_back(0);
  rejects([&]{flanker::network::encode_datagram(message);}, "oversized outgoing datagram");
  bytes invalid_marker{0xff, 0xff, 0xd1, 0xd3, 0x32, 0x37, 0, 0};
  rejects([&]{
    binary_reader reader{binary_view{invalid_marker}};
    flanker::network::find_session_marker(reader);
  }, "oversized marker length");
  for(size_t length{0}; length <= 6; ++length) {
    binary_reader reader{binary_view{std::span{invalid_marker}.first(length)}};
    check(!flanker::network::find_session_marker(reader) && reader.position() == 0, "short marker scan");
  }
  rejects([&]{flanker::network::session_message(0, 0, bytes(489));}, "oversized session message");
  flanker::network::session_outbox outbox;
  std::vector<flanker::network::session_packet> sent;
  outbox.send = [&](auto const &packet){sent.push_back(packet);};
  outbox.append(true, 0, 1, bytes(300));
  outbox.append(true, 1, 2, bytes(300));
  outbox.flush();
  check(sent.size() == 2 && sent[0].payload.size() == 312 && sent[1].payload.size() == 312, "large messages flush before overflow");
  flanker::network::transport host;
  flanker::network::transport client;
  host.host = true;
  client.local_slot = 1;
  host.local_address[4] = 1;
  client.local_address[4] = 2;
  std::vector<bytes> host_output;
  std::vector<bytes> client_output;
  for(auto *endpoint : {&host, &client}) {
    endpoint->milliseconds = []{return 1000U;};
    endpoint->add(host.local_address);
    endpoint->add(client.local_address);
  }
  host.emit = [&](auto const &, auto data){host_output.emplace_back(data.begin(), data.end());};
  client.emit = [&](auto const &, auto data){client_output.emplace_back(data.begin(), data.end());};
  host.send({0, flanker::network::packet_kind::data, 0, 0, {1, 2, 3}}, 1, true);
  check(host_output.size() == 1 && host.peers[1].pending.packets.size() == 1, "reliable peer send");
  auto delivered{client.receive(host.local_address, host_output.front())};
  check(delivered && delivered->payload == bytes({1, 2, 3}) && client_output.size() == 1, "peer delivery and acknowledgement");
  host.receive(client.local_address, client_output.front());
  check(host.peers[1].pending.packets.empty() && host.peers[1].queued.empty(), "acknowledged packet released");
  check(!client.receive(host.local_address, host_output.front()) && client_output.size() == 2, "duplicate acknowledged without redelivery");
  client.receive(host.local_address, flanker::network::encode_datagram({0, flanker::network::packet_kind::leave, 0, 0, {255, 255, 255, 255}}));
  check(!client.stopped && client.peers[0].active && client.peers[1].active, "invalid leave index ignored");
  for(size_t size{0}; size < 320; ++size) {
    client.receive(host.local_address, flanker::network::encode_datagram({0, flanker::network::packet_kind::peers, 0, 0, bytes(size)}));
  }
  check(!client.stopped && client.peers[0].active && client.peers[1].active, "truncated peer lists ignored");
  check(!client.receive(host.local_address, flanker::network::encode_datagram({1, flanker::network::packet_kind::data, 65535, 0, {1}})), "invalid peer sequence bounded");
  flanker::network::duplicate_window window;
  check(window.observe(1) && !window.observe(1), "network duplicate suppression");
  check(window.observe(513) && window.observe(1), "native opposite-half duplicate expiry");
  auto const before{window.words};
  check(!window.observe(65535) && window.words == before, "bounded duplicate window");
  flanker::network::pending_packets pending;
  pending.add(1, 0);
  pending.add(2, 0);
  pending.add(3, 0);
  check(!pending.acknowledge(2) && pending.acknowledge(3) && pending.acknowledge(2), "native non-head acknowledgement quirk");
  check(pending.retry(1000).sequences.empty() && pending.retry(1001).sequences.size() == 1, "native retry boundary");
  pending.packets.front() = {1, 0xfffffff0U, 50};
  auto retry{pending.retry(985)};
  check(retry.sequences.size() == 1 && !retry.failed_sequence, "retry clock wrap");
  retry = pending.retry(1986);
  check(retry.sequences.empty() && retry.failed_sequence == 1, "retry exhaustion");
  auto acknowledgement{flanker::network::encode_datagram({0, flanker::network::packet_kind::acknowledgement, 1023, 0, {}})};
  acknowledgement[6] = 19;
  acknowledgement[7] = 37;
  auto const decoded{flanker::network::decode_datagram(acknowledgement)};
  check(decoded && decoded->kind == flanker::network::packet_kind::acknowledgement && decoded->sequence == 1023 && decoded->payload.empty(), "original header-only checksum bypass");
}

void rendering_tests() {
  // A late unsafe vertex must restart the whole fast batch before clipping.
  flanker::view_context view;
  view.scales = {16384, 16384, 16384};
  view.centre = {1920, 1080};
  for(int16_t const depth : {-10, 0, 1, 2}) {
    std::array<flanker::vector3s, 3> const points{{{-10, -10, 100}, {10, 10, 100}, {200, 0, depth}}};
    auto ordinary{flanker::prepare({}, view, 0)};
    auto fast{ordinary};
    auto const expected{flanker::project_vertices(ordinary, points)};
    flanker::fast_projection(fast, view);
    auto const actual{flanker::project_vertices(fast, points)};
    check(!fast.fast && actual == expected, "unsafe fast projection restarts in clip space");
    auto const clipped{flanker::clip_project(actual, view.centre, true)};
    check(!clipped.empty(), "near-camera polygon retains its visible section");
    for(auto const &point : clipped) {
      check(std::abs(int{point[0]}) <= view.centre[0] && std::abs(int{point[1]}) <= view.centre[1], "near-camera polygon stays inside viewport");
    }
  }
  auto safe{flanker::prepare({}, view, 0)};
  flanker::fast_projection(safe, view);
  std::array<flanker::vector3s, 1> const distant{{{10, -10, 100}}};
  auto const projected{flanker::project_vertices(safe, distant)};
  check(safe.fast && projected == std::vector<flanker::clip_point>{{192, -108, 0, 0}}, "safe fast projection keeps native arithmetic");
  // This mirror-view ribbon is wholly to the right. Its last vertex used to wrap to the left.
  auto ribbon{flanker::prepare({}, view, 0)};
  ribbon.projected_position = {12000, -6020, 9984};
  std::array<flanker::vector3s, 4> const offsets{{{20690, -37, 0}, {20680, -31, 0}, {20767, 6, 12}, {20778, 0, 11}}};
  auto const offscreen{flanker::project_vertices(ribbon, offsets)};
  check(offscreen.back()[0] == 32778 && std::ranges::all_of(offscreen, [](auto const &p){ return p[3] == 2; })
        && flanker::clip_project(offscreen, view.centre, true).empty(), "long smoke ribbon stays outside the mirror");
  std::array<flanker::clip_point, 2> const crossing{{{-40000, -4000, 10000, 1}, {40000, 4000, 10000, 2}}};
  std::vector<flanker::point2s> const visible{{-320, -24}, {320, 24}};
  check(flanker::clip_project(crossing, {320, 240}, false) == visible, "wide edge clips at both viewport boundaries");
  /// Golden near-plane cases include the final bridge after the last source vertex.
  std::array<flanker::clip_point, 3> const first{{{0, 0, -5, 31}, {10, 0, 20, 0}, {0, 10, 20, 0}}};
  std::vector<flanker::point2s> const first_expected{{0, 240}, {320, 240}, {320, 0}, {160, 0}, {0, 120}};
  check(flanker::clip_project(first, {320, 240}, true) == first_expected, "near-plane bridge");
  std::array<flanker::clip_point, 3> const last{{{-10, 0, 20, 0}, {10, 0, 20, 0}, {0, 0, -5, 31}}};
  std::vector<flanker::point2s> const last_expected{{-320, 0}, {-160, 0}, {160, 0}, {320, 0}, {320, 0}, {-320, 0}};
  check(flanker::clip_project(last, {320, 240}, true) == last_expected, "final near-plane bridge terminates");
  flanker::framebuffer frame{32, 32};
  frame.origin = {0, 0};
  frame.clear(0);
  flanker::draw_command rectangle;
  rectangle.points = {{10, 10}, {20, 10}, {20, 20}, {10, 20}};
  rectangle.colour = 7;
  frame.polygon(rectangle);
  size_t count{0};
  for(auto const pixel : frame.pixels) {
    count += pixel == 7;
  }
  check(count == 121, "inclusive polygon edge coverage");
  frame.line({-20, 5}, {100, 5}, 9);
  for(size_t x{0}; x < 32; ++x) {
    check(frame.pixels[5 * 32 + x] == 9, "clipped horizontal line");
  }
  check(flanker::narrow16(65535) == -1 && flanker::narrow32(0xffffffffLL) == -1, "explicit signed wrapping");
  check(flanker::shift_left(-1, 31) == -2147483648, "defined unsigned shift");
  check(flanker::divide(-9, 4) == -2, "truncating division");
}

void pattern_span_tests() {
  using flanker::bytes;
  using flanker::draw_command;
  using flanker::framebuffer;
  using flanker::narrow16;
  using flanker::shadow_layer;
  // Captured from the previous scalar rasteriser. Odd strides, clipping,
  // concave edges and receiver/occluder/shadow order exercise more than colour.
  std::array<std::array<uint64_t, 3>, 8> constexpr expected{{
    {3817295200057226897ULL, 14796107467124873060ULL, 9034690848098885311ULL},
    {3569778098050974024ULL, 14796107467124873060ULL, 9034690848098885311ULL},
    {4343193508484433981ULL, 14796107467124873060ULL, 9034690848098885311ULL},
    {6613619412791400545ULL, 14796107467124873060ULL, 9034690848098885311ULL},
    {5723293283051411016ULL, 13814012696543380128ULL, 2200380667740799000ULL},
    {8561493778393349921ULL, 846378234552502182ULL, 12498117797781866530ULL},
    {3082701852504253724ULL, 11258875270493952299ULL, 7454190183083377211ULL},
    {11209020350333227078ULL, 15773871807986534510ULL, 10317786844218448814ULL}
  }};
  auto const hash{[](bytes const &data){
    uint64_t h{14695981039346656037ULL};
    for(auto b : data) {
      h = (h ^ b) * 1099511628211ULL;
    }
    return h;
  }};
  uint32_t seed{12345};
  size_t sample{0};
  auto const next{[&]{
    seed = seed * 1664525U + 1013904223U;
    return seed;
  }};
  for(int width : {31, 64}) {
    for(int mode : {1, 4}) {
      for(bool masked : {false, true}) {
        framebuffer frame{width, width * 3 / 4};
        frame.origin = {0, 0};
        frame.clear(5);
        frame.coverage.resize(frame.pixels.size(), 0);
        frame.colour_coverage.resize(frame.pixels.size(), 1);
        frame.colour_pixels.resize(frame.pixels.size(), 0x12345678);
        std::vector<draw_command> commands;
        for(int i{0}; i < 12; ++i) {
          draw_command c;
          c.mode = static_cast<uint8_t>(mode);
          c.colour = static_cast<uint8_t>(next());
          c.background = 5;
          for(auto &b : c.pattern) {
            b = static_cast<uint8_t>(next() >> 24);
          }
          int const vertices{3 + int(next() % 6)};
          for(int j{0}; j < vertices; ++j) {
            c.points.push_back({narrow16(int(next() % unsigned(width + 40)) - 20), narrow16(int(next() % unsigned(frame.height + 40)) - 20)});
          }
          if(masked) {
            c.shadow = static_cast<shadow_layer>(1 + i % 3);
          }
          commands.push_back(std::move(c));
        }
        frame.draw(commands);
        check(std::array{hash(frame.pixels), hash(frame.coverage), hash(frame.colour_coverage)} == expected[sample++], "pattern span changed colour, coverage or shadow masking");
      }
    }
  }
}

void flight_tests() {
  flanker::flight::controls controls;
  controls.held = 4;
  for(size_t i{0}; i < 10; ++i) {
    controls.update();
  }
  check(controls.pitch == 245 && controls.pitch_step == 63, "keyboard pitch acceleration over ten ticks");
  controls.held = 0;
  controls.roll = 2000;
  controls.rudder = -1000;
  controls.trim_roll = 32;
  controls.update();
  check(controls.pitch == 245 && controls.roll == 32 && controls.rudder == 0 && controls.pitch_step == 8, "pitch holds while roll and rudder return to trim");
  check(flanker::flight::joystick_response({0, 100, 1000, 1000}, 100) == 0, "joystick dead zone");
  check(flanker::flight::joystick_response({0, 100, 1000, 1000}, 600) == 1024, "quadratic joystick response");
  check(flanker::flight::joystick_response({0, 100, 1000, 1000}, -1200) == -4096, "joystick negative saturation");
  check(flanker::normalise14({0, 0, 0}).first == flanker::vector3s{16384, 0, 0}, "zero direction fallback");
  check(flanker::cross14({16384, 0, 0}, {0, 16384, 0}) == flanker::vector3s{0, 0, 16384}, "Q14 cross product orientation");
  flanker::basis3i const precise{{{131072, 0, 0}, {0, 131072, 0}, {0, 0, 131072}}};
  check(flanker::correct_basis17(precise) == precise, "Q17 unit basis remains stationary");
}

void terrain_font_tests() {
  flanker::bytes const empty{0, 0, 0, 0};
  auto const tile{flanker::decode_terrain(empty, "000fff.map")};
  check(!tile.detailed && !tile.geometry, "empty coarse tile");
  rejects([&]{flanker::decode_terrain(empty, "000fff0.map");}, "missing detailed cells");
  rejects([&]{flanker::decode_terrain(empty, "bad.map");}, "malformed map filename");
  check(flanker::cell_filename(-1, -1, 0) == "ffffff.map", "wrapped coarse coordinates");
  check(flanker::cell_filename(-1, -1, 2) == "fffffff.map", "wrapped detailed coordinates");
  check(flanker::cell_origin(-16, -16) == std::array<int32_t, 2>{-1835008, -1835008}, "signed map origin");
  // A fan from vertex 2 would fill the notch in this L-shaped hillside.
  std::array<flanker::vector3s, 6> const hill{{{0, 0, 3}, {4, 0, 1}, {4, 1, 2}, {1, 1, 5}, {1, 4, 3}, {0, 4, 2}}};
  std::array<uint16_t, 6> const outline{2, 3, 4, 5, 0, 1};
  auto const triangles{flanker::triangulate_terrain_face(hill, outline)};
  check(triangles.size() == 12, "concave hillside triangle count");
  int twice_area{0};
  for(size_t i{0}; i < triangles.size(); i += 3) {
    auto const &a{hill.at(triangles[i])};
    auto const &b{hill.at(triangles[i + 1])};
    auto const &c{hill.at(triangles[i + 2])};
    twice_area += std::abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]));
  }
  check(twice_area == 14, "hillside triangles cover the authored footprint");

  flanker::bytes font_data(2054, 0);
  put(font_data, 0, 1);
  put(font_data, 2, 6);
  put(font_data, 4, 8);
  font_data[6 + 'A' * 8] = 0x84;
  flanker::bitmap_font const font{font_data};
  flanker::framebuffer frame{16, 16};
  frame.clear(0);
  font.draw(frame, 1, 1, "A", 7);
  check(frame.pixels[17] == 7 && frame.pixels[22] == 7 && frame.pixels[23] == 0, "font cell width and MSB-first pixels");
  font_data.pop_back();
  rejects([&]{
    flanker::bitmap_font invalid{font_data};
  }, "truncated font");
}

void binary_tests() {
  flanker::bytes const data{0, 128, 255, 255, 255, 127};
  flanker::binary_view const view{data};
  check(view.read<int16_t>(0) == -32768, "signed 16-bit decode");
  check(view.read<int32_t>(2) == 2147483647, "signed 32-bit decode");
  rejects([&]{view.range(std::numeric_limits<size_t>::max(), 2);}, "wrapped offset");
  rejects([&]{view.range(1, std::numeric_limits<size_t>::max());}, "wrapped length");
  rejects([&]{view.read<uint32_t>(4);}, "truncated scalar");
  rejects([&]{view.terminated_string(1);}, "unterminated string");
}

void table_tests() {
  std::string const text{"123456789"};
  check(flanker::crc16({reinterpret_cast<uint8_t const *>(text.data()), text.size()}) == 0x31c3, "CCITT check vector");
  flanker::bytes raw{'S', 'C', 'E', '1', '5', 'T', '0', '1'};
  raw.resize(27);
  put(raw, 8, 1, 4);
  put(raw, 12, 0x462000, 4);
  put(raw, 16, 8, 4);
  put(raw, 20, 3, 4);
  raw[24] = 1;
  raw[25] = 2;
  raw[26] = 3;
  flanker::data_tables const table{raw};
  check(table.read(0x462000, 8) == flanker::bytes({1, 2, 3, 0, 0, 0, 0, 0}), "initialised tables and zero-filled state");
  check(table.read(0x462002, 3) == flanker::bytes({3, 0, 0}), "read across stored/zero-filled boundary");
  rejects([&]{table.read(0x461fff, 1);}, "unmapped table address");
  rejects([&]{table.read(0x462007, 2);}, "cross-section read");
  rejects([&]{table.read(0x462000, std::numeric_limits<size_t>::max());}, "overflowing read length");
  for(size_t i{0}; i < raw.size(); ++i) {
    rejects([&]{
      flanker::data_tables truncated{flanker::bytes(raw.begin(), raw.begin() + static_cast<ptrdiff_t>(i))};
    }, "truncated table file");
  }
  auto invalid{raw};
  invalid.push_back(1);
  rejects([&]{
    flanker::data_tables table{invalid};
  }, "trailing table data");
  invalid = raw;
  put(invalid, 16, 2, 4);
  rejects([&]{
    flanker::data_tables table{invalid};
  }, "stored bytes beyond table extent");
  invalid = raw;
  put(invalid, 12, 0xfffffffc, 4);
  rejects([&]{
    flanker::data_tables table{invalid};
  }, "wrapped table address");
  invalid = raw;
  invalid.insert(invalid.end(), raw.begin() + 12, raw.end());
  put(invalid, 8, 2, 4);
  rejects([&]{
    flanker::data_tables table{invalid};
  }, "overlapping table sections");
}

void image_tests() {
  flanker::bytes raw(18, 0);
  put(raw, 0, 0x149);
  put(raw, 2, 2);
  put(raw, 4, 1);
  put(raw, 6, 65535);
  put(raw, 10, 1);
  raw[13] = 200;
  auto const image{flanker::decode_image(raw)};
  check(image.width == 2 && image.origin_x == -1 && image.coverage == flanker::bytes({255, 255}), "raw image and origin");
  check(image.palette[0].red == 200, "full-byte image palette");
  raw.back() = 1;
  rejects([&]{flanker::decode_image(raw);}, "missing palette entry");
  flanker::bytes sparse(31, 0);
  put(sparse, 0, 0x249);
  put(sparse, 2, 3);
  put(sparse, 4, 1);
  put(sparse, 10, 1);
  put(sparse, 16, 24, 4);
  put(sparse, 20, 31, 4);
  put(sparse, 24, 1);
  put(sparse, 26, 1);
  put(sparse, 28, 1);
  auto const decoded{flanker::decode_image(sparse)};
  check(decoded.coverage == flanker::bytes({0, 255, 0}), "sparse transparency");
  for(size_t i{0}; i < sparse.size(); ++i) {
    rejects([&]{flanker::decode_image({sparse.data(), i});}, "truncated sparse image");
  }
}

void shape_tests() {
  flanker::bytes data(27, 0);
  data[0] = 0x2e;
  put(data, 3, 100);
  flanker::shape const model{data};
  check(model.nodes.size() == 1 && model.nodes.at(0).radius == 100, "empty shape node");
  put(data, 17, 3);
  rejects([&]{
    flanker::shape invalid{data};
  }, "SSH pointer before base");
}

void colour_layer_tests() {
  using flanker::framebuffer;
  auto const rgba{[](uint8_t r, uint8_t g, uint8_t b){return std::bit_cast<uint32_t>(std::array<uint8_t, 4>{r, g, b, 255});}};
  framebuffer scene{4, 4};
  scene.clear(1);
  scene.scene_palette[1] = {10, 20, 30};
  scene.scene_palette[2] = {80, 90, 100};
  scene.colour_pixels.assign(16, rgba(200, 100, 50));
  scene.colour_coverage.assign(16, 255);
  scene.write(1, 2);
  scene.fill(4, 2, 2);
  auto pixels{scene.rgba(scene.scene_palette)};
  check(pixels[0] == rgba(200, 100, 50) && pixels[1] == rgba(80, 90, 100) && pixels[4] == pixels[1], "indexed overlays replace true-colour pixels");
  framebuffer clipped{2, 2};
  clipped.inherit_backend(scene);
  clipped.copy_span(0, scene, 0, 2);
  clipped.copy_span(2, scene, 4, 2);
  clipped.write(0, 1);
  scene.copy_span(0, clipped, 0, 2);
  check(scene.rgba(scene.scene_palette)[0] == rgba(10, 20, 30) && scene.colour_coverage[1] == 0, "clipped cockpit overlays retain coverage");
  framebuffer mirror{4, 4};
  mirror.copy_span(0, scene, 0, 16);
  mirror.tint_colours(8192, {0, 0, 0});
  pixels = mirror.rgba(scene.scene_palette);
  check(pixels[2] == rgba(100, 50, 25) && pixels[1] == rgba(80, 90, 100), "G effects tint interpolated colours without tinting indexed overlays twice");
  // Compare every input byte against the indexed lighting calculation, including
  // its signed rounding at small glare strengths. Alpha belongs to the source.
  flanker::game_palette palette{};
  framebuffer ramp{256, 1};
  ramp.colour_coverage.assign(ramp.pixels.size(), 255);
  for(size_t i{0}; i < ramp.pixels.size(); ++i) {
    palette[3 * i] = static_cast<uint8_t>(i);
    palette[3 * i + 1] = static_cast<uint8_t>(255 - i);
    palette[3 * i + 2] = static_cast<uint8_t>(i * 73);
    ramp.colour_pixels.push_back(std::bit_cast<uint32_t>(std::array<uint8_t, 4>{
      palette[3 * i], palette[3 * i + 1], palette[3 * i + 2], static_cast<uint8_t>(i)}));
  }
  auto const original{ramp.colour_pixels};
  std::array<int32_t, 3> const tint{255, 113, 0};
  for(int strength : {0, 169, 8192, 16384}) {
    ramp.colour_pixels = original;
    ramp.tint_colours(strength, tint);
    auto const expected{flanker::tint_palette(palette, strength, tint)};
    for(size_t i{0}; i < ramp.pixels.size(); ++i) {
      auto const pixel{std::bit_cast<std::array<uint8_t, 4>>(ramp.colour_pixels[i])};
      check(pixel == std::array<uint8_t, 4>{expected[3 * i], expected[3 * i + 1], expected[3 * i + 2], static_cast<uint8_t>(i)}, "true-colour tint differs from the palette or changes alpha");
    }
  }
  framebuffer map{4, 4};
  map.clear(2);
  mirror.copy_span(0, map, 0, 16);
  check(mirror.rgba(scene.scene_palette) == map.rgba(scene.scene_palette), "tactical map replaces previous true-colour world");
  scene.clear(1);
  check(scene.colour_coverage.empty() && scene.colour_pixels.empty(), "next frame clears old scene colours");
  rejects([&]{scene.copy_span(15, map, 0, 2);}, "framebuffer span overflow");
}

void scaling_tests() {
  using flanker::framebuffer;
  using flanker::indexed_image;
  using flanker::rgb;
  // Previous rasteriser output: fractional scaling, transparent index zero,
  // true-colour layers and bitmaps clipped on both sides of an odd-sized view.
  std::array<uint64_t, 12> constexpr expected{{
    11896161230457590576ULL, 16859882474855209746ULL, 8354510409192405510ULL,
    3797917567103172035ULL, 8493512683087974413ULL, 11268141198787915863ULL,
    2855155940656041727ULL, 2507910741348280502ULL, 6550230898143449146ULL,
    12089154904846146627ULL, 17037806946034276294ULL, 2389464469256582442ULL,
  }};
  std::array<rgb, 256> palette;
  for(size_t i{0}; i < 256; ++i) {
    palette[i] = {static_cast<uint8_t>(i), static_cast<uint8_t>(255 - i), static_cast<uint8_t>(i ^ 85)};
  }
  size_t sample{0};
  std::vector<uint32_t> presentation(300, 0);
  for(double scale : {.6, 1., 1.75, 4.5}) {
    for(int kind{0}; kind < 3; ++kind) {
      framebuffer source{7, 5};
      framebuffer target{15, 11};
      for(size_t i{0}; i < source.pixels.size(); ++i) {
        source.pixels[i] = static_cast<uint8_t>(i * 13);
      }
      for(size_t i{0}; i < target.pixels.size(); ++i) {
        target.pixels[i] = static_cast<uint8_t>(i * 17);
      }
      if(kind) {
        source.coverage.resize(source.pixels.size());
        for(size_t i{0}; i < source.pixels.size(); ++i) {
          source.coverage[i] = i % 3 != 1;
        }
      }
      if(kind == 2) {
        source.colour_coverage.resize(source.pixels.size());
        source.colour_pixels.resize(source.pixels.size());
        for(size_t i{0}; i < source.pixels.size(); ++i) {
          source.colour_coverage[i] = i % 2;
          source.colour_pixels[i] = 0xff55aa00 + static_cast<uint32_t>(i);
        }
      }
      target.coverage.resize(target.pixels.size());
      target.colour_coverage.resize(target.pixels.size(), 1);
      target.colour_pixels.resize(target.pixels.size(), 0xff123456);
      target.composite(source, scale);
      indexed_image image;
      image.width = 7;
      image.height = 4;
      image.origin_x = 2;
      image.origin_y = -1;
      image.pixels.resize(28);
      image.coverage.resize(28);
      for(size_t i{0}; i < 28; ++i) {
        image.pixels[i] = static_cast<uint8_t>(i * 7);
        image.coverage[i] = i % 4 != 2;
      }
      target.image(image, {-7, -5});
      target.image(image, {6, 3});
      uint64_t hash{14695981039346656037ULL};
      auto const add{[&](uint8_t b){hash = (hash ^ b) * 1099511628211ULL;}};
      for(auto const *v : {&target.pixels, &target.coverage, &target.colour_coverage}) {
        for(auto b : *v) {
          add(b);
        }
      }
      target.rgba(palette, presentation);
      check(presentation.size() == target.pixels.size(), "presentation buffer did not resize");
      for(auto pixel : presentation) {
        for(auto b : std::bit_cast<std::array<uint8_t, 4>>(pixel)) {
          add(b);
        }
      }
      check(hash == expected[sample++], "scaled cockpit image or colour layers changed");
    }
  }
  framebuffer flat{3, 2};
  flat.clear(7);
  flat.rgba(palette, presentation);
  check(presentation.size() == 6 && presentation[0] == std::bit_cast<uint32_t>(std::array<uint8_t, 4>{7, 248, 82, 255}), "reused presentation buffer retained old colours");
}

void mission_tests() {
  flanker::bytes data(51, 0);
  data[0] = 'F';
  data[1] = 'M';
  data[2] = '1';
  data[3] = '0';
  put(data, 4, 39);
  auto const mission{flanker::decode_mission(data)};
  check(mission.format == "FM10" && mission.aircraft.empty(), "empty mission");
  for(size_t i{0}; i < data.size(); ++i) {
    rejects([&]{flanker::decode_mission({data.data(), i});}, "truncated mission");
  }
  data.push_back(13);
  data.push_back(0);
  check(flanker::decode_mission(data).recording == flanker::bytes({13, 0}), "recording retained separately");
  auto named{mission};
  named.records.push_back({30, flanker::bytes(11, 'A')});
  rejects([&]{flanker::decode_mission(flanker::encode_mission(named));}, "unterminated callsign");
  named.records.back().payload.back() = 0;
  check(flanker::decode_mission(flanker::encode_mission(named)).records.back().payload == named.records.back().payload, "bounded callsign retained");
  named.records.back().payload.pop_back();
  rejects([&]{flanker::decode_mission(flanker::encode_mission(named));}, "truncated callsign");
}

} // anonymous namespace

int main() {
  try {
    network_tests();
    rendering_tests();
    pattern_span_tests();
    colour_layer_tests();
    scaling_tests();
    flight_tests();
    terrain_font_tests();
    binary_tests();
    table_tests();
    image_tests();
    shape_tests();
    mission_tests();
    std::cout << "binary formats: passed\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
