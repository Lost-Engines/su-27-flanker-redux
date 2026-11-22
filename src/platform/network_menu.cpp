#include "network_menu.h"
#include <charconv>

namespace flanker {
network_menu::network_menu(game_data const &data) : dialog{data.editor_ui, 194} {
  dialog.get(1108).checked = true;
  dialog.get(1106).checked = true;
  dialog.get(1105).enabled = false;
  dialog.get(1089).enabled = false;
  dialog.get(1003).value = "Pilot";
  dialog.get(1002).value = "127.0.0.1";
}
auto network_menu::value() const->peer_options {
  peer_options result;
  result.host = host;
  auto address{dialog.get(1002).value};
  if(auto const colon{address.rfind(':')}; colon != std::string::npos) {
    auto const port{address.substr(colon + 1)};
    unsigned number{0};
    auto const parsed{std::from_chars(port.data(), port.data() + port.size(), number)};
    if(parsed.ec != std::errc{} || parsed.ptr != port.data() + port.size() || number == 0 || number > 65535) {
      throw format_error{"Enter an address with a valid port"};
    }
    result.port = static_cast<uint16_t>(number);
    address.resize(colon);
  }
  result.server = address;
  result.local_port = result.host ? result.port : 0;
  return result;
}
auto network_menu::update(window const &source)->action {
  auto const event{dialog.update(gui::input::read(source))};
  if(event.changed == 1108 || event.changed == 1109) {
    host = event.changed == 1108;
    dialog.get(1108).checked = host;
    dialog.get(1109).checked = !host;
  }
  if(event.activated == 2) {
    return action::cancel;
  }
  if(event.activated == 1 || event.activated == 4) {
    return action::connect;
  }
  if(event.activated == 3) {
    try {
      static_cast<void>(value());
      notice = "Settings applied";
    } catch(std::exception const &e) {
      notice = e.what();
    }
  }
  return action::none;
}
void network_menu::draw(framebuffer &target) const {
  gui::painter p{target};
  dialog.draw(p);
  if(!notice.empty()) {
    p.text(dialog.area.x + 8, dialog.area.y + dialog.area.height - 15, notice, gui::black, dialog.area.width - 16);
  }
}
} // namespace flanker
