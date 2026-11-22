#include "debrief_menu.h"
#include <algorithm>
#include <format>
#include "platform/user_files.h"

namespace flanker {
debrief_menu::debrief_menu(game_data const &data, debrief_log const &log)
  : dialog{data.editor_ui, 116},
    log{log} {
  auto const &editor{data.editor_image};
  for(size_t j{0}; j < categories.size(); ++j) {
    // The editor indexes these fields separately in its packed 27-byte table.
    uint32_t const offset{static_cast<uint32_t>(j) * 27};
    categories[j] = editor.read(0x453a3a + offset, 1)[0];
    auto const field{editor.read(0x453a46 + offset, 4)};
    auto const found{data.registry.find(static_cast<uint16_t>(j))};
    names[j] = found != data.registry.end() ? found->second : "OBJECT";
    if(auto const address = binary_view{field}.read<uint32_t>(0)) {
      auto const text{editor.read(address, 128)};
      auto const label{binary_view{text}.terminated_string(0)};
      if(!label.empty()) {
        names[j] = label;
      }
    }
  }
  dialog.get(1093).value = log.title;
  dialog.get(1092).value = std::array<std::string, 5>{"Non-classified", "Training", "Pilot", "Squadron Leader", "General"}.at(std::min<size_t>(4, log.header[11]));
  dialog.get(1094).selection = 2;
  dialog.get(32741).enabled = false;
  refresh();
}
auto debrief_menu::name(debrief_event const &e) const->std::string {
  return e.model >= 0 && static_cast<size_t>(e.model) < names.size() ? names[static_cast<size_t>(e.model)] : "";
}
void debrief_menu::refresh() {
  results = associate_debrief(log.events, categories, log.header[10], filter);
  auto &list{dialog.get(1090)};
  list.items.assign(results.rows.size(), "");
  list.scroll = list.selection = 0;
  std::array<int, 4> constexpr columns{0, 2, 3, 1};
  for(size_t j{0}; j < columns.size(); ++j) {
    auto const group{static_cast<size_t>(columns[j]) * 2};
    dialog.get(1021 + static_cast<int>(j)).value = std::to_string(results.totals[group]);
    dialog.get(1025 + static_cast<int>(j)).value = std::to_string(results.totals[group + 1]);
  }
}
auto debrief_menu::update(window const &input)->bool {
  auto const e{dialog.update(gui::input::read(input))};
  if(e.activated == 1031 || e.activated == 1 || e.activated == 2) {
    return true;
  }
  if(e.changed == 1089 || e.changed == 1094 || e.changed == 1095) {
    filter.side = std::array<int, 6>{5, 1, 2, 3, 4, 0}.at(static_cast<size_t>(dialog.get(1089).selection));
    filter.initiator = dialog.get(1094).selection;
    filter.status = dialog.get(1095).selection;
    refresh();
  }
  if(e.activated == 1054) {
    try {
      auto const path{save_user_file("debriefs", "debrief", ".mis", encode_debrief(log))};
      dialog.notice = "Saved " + path.filename().string();
    }
    catch(std::exception const &error) {
      dialog.notice = error.what();
    }
  }
  return false;
}
void debrief_menu::draw(framebuffer &target) const {
  gui::painter p{target};
  dialog.draw(p);
  auto const &list{dialog.get(1090)};
  auto const r{dialog.rect(list)};
  std::array<int, 9> constexpr left{6, 50, 85, 122, 151, 187, 224, 311, 357};
  std::array<std::string_view, 5> constexpr sides{"Unknown", "Russia", "Ukraine", "USA", "Turkey"};
  for(int i{0}; i < (r.height - 4) / 12 && i + list.scroll < static_cast<int>(results.rows.size()); ++i) {
    auto const &row{results.rows[static_cast<size_t>(i + list.scroll)]};
    auto const &owner{log.events[row.owner]};
    auto const *weapon{row.weapon ? &log.events[*row.weapon] : nullptr};
    auto const *victim{row.target ? &log.events[*row.target] : nullptr};
    uint32_t const tick{victim ? victim->tick : weapon ? weapon->tick : owner.tick};
    std::array<std::string, 9> const fields{std::format("{}/{:02}:{:02}", tick / 1382400 + 1, tick / 57600 % 24, tick / 960 % 60), name(owner), std::string{sides[std::min<size_t>(4, owner.side)]}, weapon ? "Fire" : "", weapon ? name(*weapon) : "", !victim ? "Missed" : victim->flags & 32 ? "Destroyed" : "Hit", victim ? name(*victim) : "", victim ? std::string{sides[std::min<size_t>(4, victim->side)]} : "", victim ? std::to_string(victim->actor_class) : ""};
    for(size_t col{0}; col < fields.size(); ++col) {
      int const x{dialog.area.x + 4 + (left[col] * 6 + 2) / 4};
      int const width{col + 1 < fields.size() ? (left[col + 1] - left[col]) * 6 / 4 - 3 : 58};
      p.text(x, r.y + 4 + i * 12, fields[col], i + list.scroll == list.selection ? gui::white : gui::black, width);
    }
  }
}
} // namespace flanker
