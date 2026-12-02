#include "mission.h"
#include <algorithm>
#include <utility>

namespace flanker {
namespace {
// The original mod was selected by its executable. Redux saves the choice
// in an empty, length-prefixed 'MG' record so a flight reopens with its aircraft.
constexpr uint16_t mig29_mod_record{0x474d};
}

mission load_dos_demo(std::filesystem::path const &directory) {
  return load_demo(directory, demo_edition::dos);
}

mission load_demo(std::filesystem::path const &directory, demo_edition const edition) {
  if(edition == demo_edition::none) {
    throw format_error{"a showcase edition is required"};
  }
  bool const windows{edition == demo_edition::windows};
  // Both releases shipped the same DEMO.MIS and MAP.LBB.
  auto result{decode_mission(read_file(directory / "demo_dos/mission.mis"))};
  result.format = "FM10";
  result.showcase = edition;
  result.flight_model = windows ? flight::model::windows_demo : flight::model::dos_demo;
  result.title = windows ? "October 1995 Windows demo" : "September 1995 DOS demo";
  result.briefing = "The original demo showcase: takeoff, aerobatics, combat and landing. Esc opens the playback menu.";
  constexpr uint32_t noon{12 * 60 * 60 * 16};
  if(windows) {
    // SU27.EXE starts its 16 Hz clock at 12:00. FM10 stores it at header + 2.
    for(unsigned i{0}; i < 4; ++i) {
      result.header[2 + i] = static_cast<uint8_t>(noon >> (i * 8));
    }
  }
  result.header[10] = 1;
  result.header[13] = 3;
  result.header[38] = 3; // The demo's built-in l3 option multiplies durability by eight.
  bool player{false};
  for(auto &aircraft : result.aircraft) {
    if(windows) {
      // October compares the authored clock to noon. All seven flights in
      // DEMO.MIS are already due when its scheduler first runs.
      aircraft.start_tick -= std::min(aircraft.start_tick, noon);
    }
    aircraft.skills.fill(windows ? 2 : 1); // FM10 stores 3 - skill; the demos request t1 and t2.
    if(!player && aircraft.side == 1 && aircraft.type == 0) {
      aircraft.skills[0] = 4; // Mark the first aircraft in the player flight.
      player = true;
    }
  }
  std::erase_if(result.records, [](mission_record const &record){return record.kind == 4;});
  for(auto &record : result.records) {
    if(record.kind == 2) {
      record.payload.resize(21, 0); // Surface units also spawn before t2.
    }
  }
  result.recording = {13, 0};
  auto const inputs{read_file(directory / (windows ? "demo_win/inputs.bin" : "demo_dos/inputs.bin"))};
  result.recording.insert(result.recording.end(), inputs.begin(), inputs.end());
  return result;
}

mission decode_mission(std::span<uint8_t const> const data) {
  /// Keep every record and the replay tail, including fields not used by flight yet.
  binary_view const file{data, "mission"};
  binary_reader reader{file};
  mission result;
  auto const magic{[&]{
    auto const value{reader.take(4)};
    return std::string{value.begin(), value.end()};
  }};
  result.format = magic();
  if(result.format == ".mit") {
    result.recording_source = reader.counted_string();
    result.format = magic();
  }
  if(result.format == "F=12") {
    auto const slot{reader.read<uint32_t>()};
    file.require(slot < 16, "invalid network recording slot");
    result.network_slot = static_cast<uint8_t>(slot);
    result.format = magic();
  }
  bool const legacy{result.format == ".mis"};
  file.require(legacy || result.format == "FM10" || result.format == "FM11" || result.format == "FM12" || result.format == "FM15", "unsupported format");
  if(!legacy) {
    auto const header{reader.take(reader.read<uint16_t>())};
    file.require(header.size() == result.header.size(), "incorrect header size");
    std::copy(header.begin(), header.end(), result.header.begin());
    result.title = reader.counted_string();
    result.briefing = reader.counted_string();
  } else {
    result.title = "Demo mission";
  }
  for(;;) {
    auto const length{reader.read<uint16_t>()};
    if(length == 0) {
      break;
    }
    auto const raw{reader.take(length)};
    binary_reader record{binary_view{raw, "mission record"}};
    auto const kind{record.read<uint16_t>()};
    if(kind == mig29_mod_record) {
      record.done();
      result.mig29_mod = true;
      continue;
    }
    result.records.push_back({kind, bytes{raw.begin() + 2, raw.end()}});
    if(kind == 1) {
      aircraft_definition aircraft;
      aircraft.flags = record.read<uint16_t>();
      aircraft.side = record.read<uint8_t>();
      aircraft.type = record.read<uint8_t>();
      aircraft.wing_size_index = record.read<uint8_t>();
      aircraft.sortie = record.read<uint8_t>();
      auto const route_count{record.read<uint8_t>()};
      auto const payload_count{record.read<uint8_t>()};
      file.require(route_count <= 32 && payload_count <= 12, "aircraft route or payload exceeds bounds");
      for(auto &skill : aircraft.skills) {
        skill = legacy ? 1 : record.read<uint8_t>();
      }
      aircraft.fuel = record.read<uint32_t>();
      aircraft.start_tick = record.read<uint32_t>();
      for(size_t i{0}; i < payload_count; ++i) {
        aircraft.payloads.push_back({record.read<uint16_t>(), record.read<uint16_t>()});
      }
      for(size_t i{0}; i < route_count; ++i) {
        waypoint point;
        for(auto &value : point.position) {
          value = record.read<int32_t>();
        }
        point.speed = record.read<int16_t>();
        point.command = record.read<uint16_t>();
        point.argument = record.read<uint16_t>();
        aircraft.route.push_back(point);
      }
      if(result.format == "FM15") {
        aircraft.initial_waypoint = record.read<uint16_t>();
      }
      result.aircraft.push_back(std::move(aircraft));
    } else {
      size_t const size{record.remaining()};
      switch(kind) {
      case 2:
        file.require(size == (legacy ? 18 : 21), "surface unit length");
        break;
      case 4:
        file.require(!legacy || size == 12, "legacy point length");
        break;
      case 8:
        file.require(size == 10, "scheduled failure length");
        break;
      case 10:
        file.require(size == 52, "weather length");
        break;
      case 12:
        file.require(size == 13, "scenery target length");
        break;
      case 21:
        file.require(size == 20, "saved blast record length");
        break;
      case 22:
        file.require(size == 20, "saved crater record length");
        break;
      case 30:
        file.require(size == 11, "player callsign record length");
        file.require(std::ranges::find(result.records.back().payload, uint8_t{0}) != result.records.back().payload.end(), "unterminated player callsign");
        break;
      default:
        break;
      }
      record.take(size);
    }
    record.done();
  }
  auto const tail{reader.take(reader.remaining())};
  file.require(tail.empty() || tail.size() >= 2, "truncated recording tail");
  result.recording.assign(tail.begin(), tail.end());
  return result;
}

bytes encode_mission(mission const &value) {
  if(value.format != "FM10" && value.format != "FM11" && value.format != "FM12" && value.format != "FM15") {
    throw format_error{"unsupported mission output format"};
  }
  bytes out;
  auto const scalar{[](bytes &target, auto number){
    using T = decltype(number);
    auto const bits{static_cast<std::make_unsigned_t<T>>(number)};
    for(size_t j{0}; j < sizeof(T); ++j) {
      target.push_back(static_cast<uint8_t>(bits >> (8 * j)));
    }
  }};
  auto const string{[&](std::string const &text){
    if(text.size() > 65535) {
      throw format_error{"mission string exceeds format limit"};
    }
    scalar(out, static_cast<uint16_t>(text.size()));
    out.insert(out.end(), text.begin(), text.end());
  }};
  if(!value.recording_source.empty()) {
    out = {'.', 'm', 'i', 't'};
    string(value.recording_source);
  }
  if(value.network_slot) {
    if(*value.network_slot >= 16) {
      throw format_error{"invalid network recording slot"};
    }
    out.insert(out.end(), {'F', '=', '1', '2'});
    scalar(out, uint32_t{*value.network_slot});
  }
  out.insert(out.end(), value.format.begin(), value.format.end());
  scalar(out, uint16_t{39});
  out.insert(out.end(), value.header.begin(), value.header.end());
  string(value.title);
  string(value.briefing);
  auto const record{[&](uint16_t kind, bytes const &payload){
    if(payload.size() > 65533) {
      throw format_error{"mission record exceeds format limit"};
    }
    scalar(out, static_cast<uint16_t>(payload.size() + 2));
    scalar(out, kind);
    out.insert(out.end(), payload.begin(), payload.end());
  }};
  auto const aircraft{[&](aircraft_definition const &a){
    if(a.route.size() > 32 || a.payloads.size() > 12) {
      throw format_error{"aircraft exceeds route or payload limits"};
    }
    bytes b;
    scalar(b, a.flags);
    b.insert(b.end(), {a.side, a.type, a.wing_size_index, a.sortie, static_cast<uint8_t>(a.route.size()), static_cast<uint8_t>(a.payloads.size())});
    b.insert(b.end(), a.skills.begin(), a.skills.end());
    scalar(b, a.fuel);
    scalar(b, a.start_tick);
    for(auto const &pair : a.payloads) {
      scalar(b, pair[0]);
      scalar(b, pair[1]);
    }
    for(auto const &w : a.route) {
      for(auto v : w.position) {
        scalar(b, v);
      }
      scalar(b, w.speed);
      scalar(b, w.command);
      scalar(b, w.argument);
    }
    if(value.format == "FM15") {
      scalar(b, a.initial_waypoint);
    }
    record(1, b);
  }};
  size_t index{0};
  for(auto const &r : value.records) {
    if(r.kind == 1) {
      if(index < value.aircraft.size()) {
        aircraft(value.aircraft[index++]);
      }
    } else {
      record(r.kind, r.payload);
    }
  }
  while(index < value.aircraft.size()) {
    aircraft(value.aircraft[index++]);
  }
  if(value.mig29_mod) {
    record(mig29_mod_record, {});
  }
  scalar(out, uint16_t{0});
  out.insert(out.end(), value.recording.begin(), value.recording.end());
  return out;
}

} // namespace flanker
