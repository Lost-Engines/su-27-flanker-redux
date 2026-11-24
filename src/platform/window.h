#pragma once
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include <GLFW/glfw3.h>
#include "render/types.h"
#include "resources/image.h"

namespace flanker {

class glfw_runtime {
public:
  glfw_runtime();
  ~glfw_runtime();
  glfw_runtime(glfw_runtime const&) = delete;
  glfw_runtime &operator=(glfw_runtime const&) = delete;
};

std::optional<uint8_t> flight_key_code(int key);

struct key_event {
  int key;
  int action;
};

class window {
public:
  explicit window(int scale = 0, std::optional<point2s> fixed_size = {}, bool fullscreen = false);
  ~window();
  window(window const&) = delete;
  window &operator=(window const&) = delete;
  bool poll();
  void present(std::span<uint32_t const> pixels, point2s size = {640, 480});
  point2s resolution() const;
  void title(std::string const &text);
  void capture(bool enabled);
  bool held(int key) const;
  bool pressed(int key) const;
  std::optional<std::array<int, 2>> pointer() const;
  bool clicked{false};
  std::array<double, 2> mouse_delta{};
  double wheel_delta{0};
  std::vector<key_event> keys;
  std::vector<unsigned int> characters;
  bool focus_lost{false};
  GLFWwindow *get() const;

private:
  glfw_runtime runtime;
  std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> handle{nullptr, glfwDestroyWindow};
  GLuint texture{0};
  point2s texture_size{640, 480};
  std::array<bool, GLFW_KEY_LAST + 1> presses{};
  std::array<int, 4> viewport(point2s source = {640, 480}) const;
  void toggle_fullscreen();
  struct {
    int x{}, y{}, width{}, height{};
    bool maximized{};
  } windowed;
  std::array<bool, 2> fullscreen_keys{};
  bool toggle_requested{false};
  bool captured{false};
  bool previous_cursor_valid{false};
  std::array<double, 2> previous_cursor{};
};

} // namespace flanker
