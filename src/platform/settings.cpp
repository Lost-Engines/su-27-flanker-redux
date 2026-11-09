#include "settings.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include "platform/mission_editor.h"
#include "platform/user_files.h"

namespace flanker {
namespace {
struct device {
  int index;
  std::string guid;
  std::string name;
};
std::vector<device> devices() {
  std::vector<device> result;
  for(int i{GLFW_JOYSTICK_1}; i <= GLFW_JOYSTICK_LAST; ++i) {
    if(!glfwJoystickPresent(i)) {
      continue;
    }
    auto const *guid{glfwGetJoystickGUID(i)};
    auto const *name{glfwGetJoystickName(i)};
    if(guid && name) {
      result.push_back({i, guid, name});
    }
  }
  return result;
}
int selected_device(game_settings const &s) {
  if(s.device_guid.empty()) {
    return -1;
  }
  auto const list{devices()};
  for(auto const &d : list) {
    if(d.index == s.device_index && d.guid == s.device_guid && d.name == s.device_name) {
      return d.index;
    }
  }
  for(auto const &d : list) {
    if(d.guid == s.device_guid && d.name == s.device_name) {
      return d.index;
    }
  }
  return -1;
}
void validate(game_settings const &s) {
  if(!std::isfinite(s.detail_distance) || s.detail_distance < minimum_detail_distance || s.detail_distance > maximum_detail_distance) { throw format_error{"invalid detail distance"}; }
  if(s.sound < 0 || s.sound > 2 || s.detail < 0 || s.detail > 3 || s.dead_zone < 0 || s.dead_zone > 20 || s.device_index < -1 || s.device_index > GLFW_JOYSTICK_LAST || s.device_guid.size() > 256 || s.device_name.size() > 1024) { throw format_error{"invalid saved settings"}; }
  for(size_t j{0}; j < s.units.size(); ++j) { if(s.units[j] < 0 || s.units[j] > (j ? 1 : 4)) { throw format_error{"invalid editor units"}; } }
  for(int axis : s.axes) { if(axis < -1 || axis >= 64) { throw format_error{"invalid joystick axis"}; } }
  for(auto centre : s.centres) { if(std::abs(int{centre}) > 12000) { throw format_error{"joystick centre outside calibration range"}; } }
}

} // anonymous namespace
flight::joystick_profile game_settings::profile() const {
  flight::joystick_profile p;
  p.rudder = axes[2] >= 0;
  p.throttle = axes[3] >= 0;
  int const dead{dead_zone * 16384 / 100};
  for(size_t i{0}; i < 3; ++i) {
    p.calibration[i] = {centres[i], static_cast<int16_t>(dead), static_cast<int16_t>(std::max(1, 16384 + centres[i] - dead)), static_cast<int16_t>(std::max(1, 16384 - centres[i] - dead))};
  }
  return p;
}
game_settings load_settings() {
  game_settings s;
  auto const path{user_config_directory() / "settings"};
  std::ifstream in{path};
  if(!in) {
    return s;
  }
  try {
    std::string magic,key; int version; if(!(in >> magic >> version) || magic != "FLANKER_OPTIONS" || version != 1) { throw format_error{"unsupported settings file"}; }
    while(in >> key) {
      if(key == "joystick") { in >> s.joystick; }
      else if(key == "mirrors") { in >> s.mirrors; }
      else if(key == "smooth") { in >> s.smooth; }
      else if(key == "sound") { in >> s.sound; }
      else if(key == "detail") { in >> s.detail; }
      else if(key == "detail_distance") { in >> s.detail_distance; }
      else if(key == "device") { in >> s.device_index >> std::quoted(s.device_guid) >> std::quoted(s.device_name); }
      else if(key == "units") { for(auto &x : s.units) { in >> x; } }
      else if(key == "side_colours") { for(auto &x : s.side_colours) { unsigned v{}; in >> v; if(v > 239) { throw format_error{"invalid editor colour"}; } x = static_cast<uint8_t>(v); } }
      else if(key == "axes") { for(auto &x : s.axes) { in >> x; } }
      else if(key == "invert") { for(size_t j{0}; j < s.invert.size(); ++j) { bool v{false}; in >> v; s.invert[j] = v; } }
      else if(key == "centres") { for(auto &x : s.centres) { in >> x; } }
      else if(key == "dead_zone") { in >> s.dead_zone; }
      else if(key == "buttons") { for(auto &x : s.buttons) { in >> x; } }
      else { throw format_error{"unknown saved setting: " + key}; }
      if(!in) { throw format_error{"truncated or invalid settings"}; }
    }
    while(in >> key) {
      if(key == "joystick") {
        in >> s.joystick;
      } else if(key == "mirrors") {
        in >> s.mirrors;
      } else if(key == "smooth") {
        in >> s.smooth;
      } else if(key == "sound") {
        in >> s.sound;
      } else if(key == "detail") {
        in >> s.detail;
      } else if(key == "device") {
        in >> s.device_index >> std::quoted(s.device_guid) >> std::quoted(s.device_name);
      } else if(key == "units") {
        for(auto &x : s.units) {
          in >> x;
        }
      } else if(key == "side_colours") {
        for(auto &x : s.side_colours) {
          unsigned v{0};
          in >> v;
          if(v > 239) {
            throw format_error{"invalid editor colour"};
          }
          x = static_cast<uint8_t>(v);
        }
      } else if(key == "axes") {
        for(auto &x : s.axes) {
          in >> x;
        }
      } else if(key == "invert") {
        for(size_t j{0}; j < s.invert.size(); ++j) {
          bool v{false};
          in >> v;
          s.invert[j] = v;
        }
      } else if(key == "centres") {
        for(auto &x : s.centres) {
          in >> x;
        }
      } else if(key == "dead_zone") {
        in >> s.dead_zone;
      } else if(key == "buttons") {
        for(auto &x : s.buttons) {
          in >> x;
        }
      } else {
        throw format_error{"unknown saved setting: " + key};
      }
      if(!in) {
        throw format_error{"truncated or invalid settings"};
      }
    }
    validate(s);
    return s;
  } catch(std::exception const &e) {
    std::cerr << "Settings ignored: " << e.what() << '\n';
    return {};
  }
}
void save_settings(game_settings const &s) {
  validate(s);
  auto const directory{user_config_directory()};
  std::filesystem::create_directories(directory);
  std::ostringstream out;
  out << "FLANKER_OPTIONS 1\njoystick " << s.joystick << "\nmirrors " << s.mirrors << "\nsmooth " << s.smooth << "\nsound " << s.sound << "\ndetail " << s.detail << "\ndevice " << s.device_index << ' ' << std::quoted(s.device_guid) << ' ' << std::quoted(s.device_name) << "\naxes";
  for(auto x : s.axes) { out << ' ' << x; } out << "\ninvert";
  for(auto x : s.invert) { out << ' ' << x; } out << "\ncentres";
  for(auto x : s.centres) { out << ' ' << x; } out << "\ndead_zone " << s.dead_zone << "\nbuttons";
  for(auto x : s.buttons) { out << ' ' << x; } out << '\n';
  out << "units"; for(auto x : s.units) { out << ' ' << x; } out << "\nside_colours"; for(auto x : s.side_colours) { out << ' ' << unsigned{x}; } out << '\n';
  out << "detail_distance " << std::setprecision(17) << s.detail_distance << '\n';
  auto const text{out.str()};
  save_file(directory / "settings", {reinterpret_cast<uint8_t const *>(text.data()), text.size()});
}
std::optional<flight::joystick_sample> sample_joystick(game_settings const &s) {
  if(!s.joystick) {
    return {};
  }
  int const device{selected_device(s)};
  if(device < 0) {
    return {};
  }
  int count{0};
  auto const *axes{glfwGetJoystickAxes(device, &count)};
  if(!axes || s.axes[0] < 0 || s.axes[1] < 0 || s.axes[0] >= count || s.axes[1] >= count) {
    return {};
  }
  flight::joystick_sample result;
  for(size_t j{0}; j < s.axes.size(); ++j) {
    auto const index{s.axes[j]};
    if(index < 0) {
      continue;
    }
    if(index >= count || !std::isfinite(axes[index])) {
      return {};
    }
    double const value{std::clamp(static_cast<double>(axes[index]), -1.0, 1.0) * (s.invert[j] ? -16384 : 16384)};
    result.axes[j] = static_cast<int16_t>(std::lround(value));
  }
  auto const *buttons{glfwGetJoystickButtons(device, &count)};
  for(int j{0}; buttons && j < std::min(count, 4); ++j) {
    if(buttons[j] == GLFW_PRESS) {
      result.buttons |= s.buttons[static_cast<size_t>(j)];
    }
  }
  return result;
}
bool calibrate_joystick(game_settings &settings) {
  auto copy{settings};
  copy.joystick = true;
  auto const sample{sample_joystick(copy)};
  if(!sample) {
    return false;
  }
  for(size_t j{0}; j < 3; ++j) {
    if(std::abs(int{sample->axes[j]}) > 12000) {
      return false;
    }
  }
  for(size_t j{0}; j < 3; ++j) {
    settings.centres[j] = sample->axes[j];
  }
  return true;
}
settings_menu::settings_menu(game_data const &data, game_settings const &current)
  : value{current},
    planner{std::make_unique<mission_editor>(data, mission{}, true)} {
  planner->configure(&value);
  planner->command(32841);
}
settings_menu::~settings_menu() = default;
auto settings_menu::palette() const->std::array<rgb, 256> {
  return planner->palette();
}
auto settings_menu::update(window const &input)->action {
  planner->update(input);
  return planner->active_dialog() ? action::none : action::apply;
}
void settings_menu::draw(framebuffer &target) const {
  planner->draw(target);
}
} // namespace flanker
