#pragma once
#include <map>
#include <string>
#include <vector>
#include "io/binary.h"

namespace flanker::gui {
struct rectangle {
  int x{0};
  int y{0};
  int width{0};
  int height{0};
  auto contains(int px, int py) const->bool {
    return px >= x && py >= y && px < x + width && py < y + height;
  }
};
struct control_definition {
  uint32_t style{0};
  rectangle bounds;
  int id{0};
  std::string type;
  std::string text;
};
struct dialog_definition {
  uint32_t style{0};
  rectangle bounds;
  std::string title;
  std::vector<control_definition> controls;
};
struct menu_item {
  uint32_t flags{0};
  int command{0};
  std::string title;
  std::vector<menu_item> children;
};
struct accelerator {
  int flags{0};
  int key{0};
  int command{0};
};
struct artwork {
  int width{0};
  int height{0};
  bytes pixels;
};
class resources {
public:
  explicit resources(std::span<uint8_t const> source);
  std::map<int, dialog_definition> dialogs;
  std::map<std::string, artwork> bitmaps;
  std::map<std::string, std::map<int, std::vector<std::string>>> lists;
  std::map<int, std::string> strings;
  std::vector<menu_item> menu;
  std::vector<accelerator> shortcuts;
};
} // namespace flanker::gui
