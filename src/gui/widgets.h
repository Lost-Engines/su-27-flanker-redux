#pragma once
#include <functional>
#include "platform/window.h"
#include "gui/resources.h"
#include "resources/font.h"

namespace flanker::gui {
inline uint8_t constexpr face{240}, white{241}, shadow{242}, black{243}, navy{244}, dark{245}, light{246};
auto palette(std::array<rgb, 256> source)->std::array<rgb, 256>;
struct input {
  int x{-1};
  int y{-1};
  bool clicked{false};
  bool down{false};
  bool right{false};
  bool ctrl{false};
  bool shift{false};
  bool alt{false};
  double wheel{0.0};
  double time{0.0};
  std::vector<int> keys;
  std::vector<unsigned int> characters;
  std::string paste;
  std::function<void(std::string const &)> copy;
  auto pressed(int key) const->bool;
  static auto read(window const &source)->input;
};
class painter {
public:
  explicit painter(framebuffer &target);
  framebuffer &target;
  void fill(rectangle r, uint8_t colour);
  void line(int x, int y, int x2, int y2, uint8_t colour);
  void edge(rectangle r, bool sunken = false);
  void button(rectangle r, std::string const &text, bool enabled = true, bool pressed = false, bool focus = false);
  void text(int x, int y, std::string const &value, uint8_t colour = black, int max_width = 640);
  void raw_text(int x, int y, std::string_view value, uint8_t colour, int max_width = 640);
  void paragraph(rectangle r, std::string const &value, uint8_t colour = black, int scroll = 0);
  void image(artwork const &a, int x, int y, int source_x = 0, int width = 0);
  void stencil(artwork const &a, int x, int y, int source_x, int width, bool enabled);
  void frame(rectangle r, std::string const &title);
  void close_button(rectangle r);
  void arrow(rectangle r, int direction, bool enabled = true);
  static auto width(std::string const &text)->int;
  static auto raw_width(std::string_view text)->int;
};
struct control {
  control_definition definition;
  std::string value;
  std::vector<std::string> items;
  int selection{0};
  int scroll{0};
  bool checked{false};
  bool mixed{false};
  bool enabled{true};
  bool visible{true};
  bool modified{false};
};
struct dialog_event {
  int activated{0};
  int changed{0};
};
class dialog {
public:
  dialog(resources const &assets, int id);
  dialog(dialog_definition definition);
  int id{0};
  dialog_definition definition;
  rectangle area;
  std::vector<control> controls;
  int focus{-1};
  std::string notice;
  auto get(int control_id)->control &;
  auto get(int control_id) const->control const &;
  auto rect(control const &c) const->rectangle;
  auto update(input const &event)->dialog_event;
  void draw(painter &paint) const;
  void move(int x, int y);
  void set_focus(int control_id);
private:
  resources const *assets{nullptr};
  int dropdown{-1};
  int caret{0};
  int anchor{0};
  double last_click{-1};
  int last_control{-1};
  std::optional<std::array<int, 2>> dragging;
  struct scroll_drag {
    int control;
    int offset;
  };
  std::optional<scroll_drag> scrolling;
  void focus_control(int index);
  auto activate(int index)->dialog_event;
};
class menu_bar {
public:
  explicit menu_bar(resources const &assets);
  std::vector<menu_item> items;
  std::function<bool(int)> enabled{[](int){return true;}};
  std::function<bool(int)> checked{[](int){return false;}};
  auto update(input const &event)->int;
  void draw(painter &paint) const;
  auto active() const->bool;
  void close();
private:
  int top{-1};
  int row{-1};
  int subrow{-1};
  auto top_rect(int index) const->rectangle;
  auto popup_rect() const->rectangle;
  auto submenu_rect() const->rectangle;
};
} // namespace flanker::gui
