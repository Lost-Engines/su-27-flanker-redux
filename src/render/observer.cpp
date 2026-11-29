#include "flight_view.h"
#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace flanker {
namespace {
// Function keys that cycle through objects in the external views.
constexpr std::array<unsigned, 6> object_views{2, 4, 5, 6, 7, 8};

uint32_t view_controller(simulation::detail::world_state const &world, unsigned function_key) {
  return world.get<uint32_t>(0x46588c + (0x3a + function_key) * 4);
}
} // anonymous namespace

follow_selector parse_follow_selector(std::string_view text) {
  follow_selector result;
  if(text.size() >= 3 && (text[0] == 'F' || text[0] == 'f') && text[2] == ':') {
    result.function_key = static_cast<unsigned>(text[1] - '0');
    if(!std::ranges::contains(object_views, result.function_key)) {
      throw std::invalid_argument{"--follow supports the object views F2, F4, F5, F6, F7 and F8"};
    }
    text.remove_prefix(3);
  }
  auto const [end, error]{std::from_chars(text.data(), text.data() + text.size(), result.number)};
  if(error != std::errc{} || end != text.data() + text.size() || !result.number) {
    throw std::invalid_argument{"--follow expects a positive object number or a view and number such as F6:3"};
  }
  return result;
}

std::vector<camera_subject> flight_view::opening_subjects(simulation::mission_runtime const &mission, unsigned const function_key) const {
  auto const &e{mission.world()};
  std::vector<camera_subject> result;
  auto const controller{function_key ? view_controller(e, function_key) : 0};
  auto const opening{e.get<uint32_t>(0x51ae7c)};
  size_t first{0};
  auto cursor{e.get<uint32_t>(0x482450)};
  while(auto const actor = e.next_actor(cursor, 0x8010)) {
    // Entering a view starts at the observer's subject. Pressing the current
    // view key advances past it. Both wrap through the same active actor list.
    if(function_key && actor == opening) first = result.size();
    auto const flags{e.get<uint32_t>(actor + 0x87)};
    if(function_key && !cameras.accepts_subject(controller, flags)) continue;
    unsigned key{function_key};
    if(!key) {
      key = 2;
      // Weapon views also accept the launching aircraft so they can hand off
      // to its store. Keep ordinary aircraft in their own chase view.
      auto const airborne_view{flags & 0x100 ? 7U : 6U};
      for(auto const preferred : {8U, 4U, airborne_view}) {
        if(cameras.accepts_subject(view_controller(e, preferred), flags)) {
          key = preferred;
          break;
        }
      }
    }
    auto const model{e.get<uint16_t>(actor + 0x7f)};
    std::string name{model < catalogue.objects.size() ? catalogue.objects[model].name : ""};
    if(name.empty()) {
      auto const entry{data.registry.find(model)};
      name = entry != data.registry.end() ? entry->second : "Unknown";
    }
    auto const side{actor == subject_address ? "Me" : e.get<uint8_t>(actor + 18) == e.get<uint8_t>(0x4643fc) ? "Friend" : "Enemy"};
    result.push_back({e.get<int16_t>(actor + 16), key, std::move(name), side});
    if(function_key && actor == opening && controller == e.get<uint32_t>(0x465970)) first = result.size();
  }
  std::rotate(result.begin(), result.begin() + static_cast<std::ptrdiff_t>(first), result.end());
  return result;
}

void flight_view::follow(simulation::mission_runtime &mission, camera_subject const &subject) {
  opening_follow = {view_controller(mission.world(), subject.function_key), subject.id};
  auto const scan{0x3a + subject.function_key};
  mission.key(scan);
  mission.key(scan | 0x80);
}
} // namespace flanker
