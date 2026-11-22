#include "resources.h"
#include <functional>

namespace flanker::gui {
resources::resources(std::span<uint8_t const> const source) {
  binary_view const data{source, "SCE editor resources"};
  data.require(data.string(0, 8) == "SCEGUI01", "wrong interface resource version");
  size_t at{8};
  auto number{[&]{ int const n{data.read<int32_t>(at)}; at += 4; return n; }};
  auto count{[&]{ int const n{number()}; data.require(n >= 0 && n <= 65536,"invalid resource count"); return n; }};
  auto text{[&]{ auto const n{count()}; auto s{data.string(at,static_cast<size_t>(n))}; at += static_cast<size_t>(n); return s; }};
  auto bounds{[&]{ return rectangle{number(),number(),number(),number()}; }};
  std::function<std::vector<menu_item>(int)> read_menu{[&](int depth){
    data.require(depth < 8,"menu too deep"); std::vector<menu_item> result;
    int const n{count()};
    for(int i{0}; i < n; ++i) {
      menu_item item; item.flags = static_cast<uint32_t>(number()); item.command = number(); item.title = text(); item.children = read_menu(depth + 1); result.push_back(std::move(item));
    }
    return result;
  }};
  int const entries{count()};
  for(int i{0}; i < entries; ++i) {
    int const kind{number()};
    auto const name{text()};
    if(kind == 5) {
      dialog_definition d;
      d.style = static_cast<uint32_t>(number());
      d.bounds = bounds();
      d.title = text();
      int const n{count()};
      for(int j{0}; j < n; ++j) {
        control_definition c;
        c.style = static_cast<uint32_t>(number());
        c.bounds = bounds();
        c.id = number();
        c.type = text();
        c.text = text();
        d.controls.push_back(std::move(c));
      }
      dialogs.emplace(std::stoi(name), std::move(d));
    } else if(kind == 4) {
      menu = read_menu(0);
    } else if(kind == 9) {
      int const n{count()};
      for(int j{0}; j < n; ++j) {
        shortcuts.push_back({number(), number(), number()});
      }
      dialogs.emplace(std::stoi(name),std::move(d));
    } else if(kind == 4) { menu = read_menu(0); } else if(kind == 9) {
      int const n{count()}; for(int j{0}; j < n; ++j) { shortcuts.push_back({number(),number(),number()}); }
    } else if(kind == 240) {
      auto &values{lists[name]};
      int const n{count()};
      for(int j{0}; j < n; ++j) {
        int const id{number()};
        values[id].push_back(text());
      }
    } else if(kind == 6) {
      int const n{count()};
      for(int j{0}; j < n; ++j) {
        int const id{number()};
        strings[id] = text();
      }
    } else if(kind == 2) {
      artwork a; a.width = count(); a.height = count();
      data.require(a.width > 0 && a.height > 0 && a.width <= 2048 && a.height <= 2048,"invalid bitmap extent");
      size_t const n{static_cast<size_t>(a.width) * static_cast<size_t>(a.height) * 3}; auto const pixels{data.range(at,n)}; at += n;
      a.pixels.assign(pixels.begin(),pixels.end()); bitmaps.emplace(name,std::move(a));
    } else { throw format_error{"unknown editor resource kind"}; }
  }
  data.require(at == source.size(), "trailing interface data");
}
} // namespace flanker::gui
