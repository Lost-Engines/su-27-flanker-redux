#include "window.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace flanker {

std::optional<uint8_t> flight_key_code(int const key) {
  if(key >= GLFW_KEY_1 && key <= GLFW_KEY_9) {
    return static_cast<uint8_t>(key - GLFW_KEY_1 + 2);
  }
  if(key >= GLFW_KEY_F1 && key <= GLFW_KEY_F10) {
    return static_cast<uint8_t>(key - GLFW_KEY_F1 + 0x3b);
  }
  std::array<uint8_t, 26> constexpr letters{0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c};
  if(key >= GLFW_KEY_A && key <= GLFW_KEY_Z) {
    return letters[static_cast<size_t>(key - GLFW_KEY_A)];
  }
  switch(key) {
  case GLFW_KEY_ESCAPE:
    return 1;
  case GLFW_KEY_0:
    return 0x0b;
  case GLFW_KEY_MINUS:
    return 0x0c;
  case GLFW_KEY_EQUAL:
    return 0x0d;
  case GLFW_KEY_BACKSPACE:
    return 0x0e;
  case GLFW_KEY_TAB:
    return 0x0f;
  case GLFW_KEY_LEFT_BRACKET:
    return 0x1a;
  case GLFW_KEY_RIGHT_BRACKET:
    return 0x1b;
  case GLFW_KEY_ENTER:
    return 0x1c;
  case GLFW_KEY_LEFT_CONTROL:
    return 0x1d;
  case GLFW_KEY_SEMICOLON:
    return 0x27;
  case GLFW_KEY_APOSTROPHE:
    return 0x28;
  case GLFW_KEY_GRAVE_ACCENT:
    return 0x29;
  case GLFW_KEY_LEFT_SHIFT:
    return 0x2a;
  case GLFW_KEY_BACKSLASH:
    return 0x2b;
  case GLFW_KEY_COMMA:
    return 0x33;
  case GLFW_KEY_PERIOD:
    return 0x34;
  case GLFW_KEY_SLASH:
    return 0x35;
  case GLFW_KEY_RIGHT_SHIFT:
    return 0x36;
  case GLFW_KEY_KP_MULTIPLY:
    return 0x37;
  case GLFW_KEY_LEFT_ALT:
    return 0x38;
  case GLFW_KEY_SPACE:
    return 0x39;
  case GLFW_KEY_CAPS_LOCK:
    return 0x3a;
  case GLFW_KEY_NUM_LOCK:
    return 0x45;
  case GLFW_KEY_SCROLL_LOCK:
    return 0x46;
  case GLFW_KEY_KP_7:
    return 0x47;
  case GLFW_KEY_KP_8:
    return 0x48;
  case GLFW_KEY_KP_9:
    return 0x49;
  case GLFW_KEY_KP_SUBTRACT:
    return 0x4a;
  case GLFW_KEY_KP_4:
    return 0x4b;
  case GLFW_KEY_KP_5:
    return 0x4c;
  case GLFW_KEY_KP_6:
    return 0x4d;
  case GLFW_KEY_KP_ADD:
    return 0x4e;
  case GLFW_KEY_KP_1:
    return 0x4f;
  case GLFW_KEY_KP_2:
    return 0x50;
  case GLFW_KEY_KP_3:
    return 0x51;
  case GLFW_KEY_KP_0:
    return 0x52;
  case GLFW_KEY_KP_DECIMAL:
    return 0x53;
  case GLFW_KEY_F11:
    return 0x57;
  case GLFW_KEY_F12:
    return 0x58;
  case GLFW_KEY_KP_ENTER:
    return 0x66;
  case GLFW_KEY_HOME:
    return 0x67;
  case GLFW_KEY_UP:
    return 0x68;
  case GLFW_KEY_PAGE_UP:
    return 0x69;
  case GLFW_KEY_RIGHT_CONTROL:
    return 0x6a;
  case GLFW_KEY_LEFT:
    return 0x6b;
  case GLFW_KEY_RIGHT:
    return 0x6d;
  case GLFW_KEY_END:
    return 0x6f;
  case GLFW_KEY_DOWN:
    return 0x70;
  case GLFW_KEY_PAGE_DOWN:
    return 0x71;
  case GLFW_KEY_INSERT:
    return 0x72;
  case GLFW_KEY_DELETE:
    return 0x73;
  case GLFW_KEY_KP_DIVIDE:
    return 0x74;
  case GLFW_KEY_RIGHT_ALT:
    return 0x75;
  default:
    return {};
  }
}

glfw_runtime::glfw_runtime() {
  glfwSetErrorCallback([](int const code, char const *const message){
    std::cerr << "GLFW " << code << ": " << message << '\n';
  });
  if(!glfwInit()) {
    throw std::runtime_error{"cannot initialise a desktop display"};
  }
}

glfw_runtime::~glfw_runtime() {
  glfwTerminate();
}

window::window(int const scale, std::optional<point2s> const fixed_size, bool const fullscreen) {
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  auto *const primary{glfwGetPrimaryMonitor()};
  int work_x{}, work_y{}, work_width{1280}, work_height{960};
  if(primary) {
    glfwGetMonitorWorkarea(primary, &work_x, &work_y, &work_width, &work_height);
  }
  int const available_width{primary ? std::max(320, work_width - 64) : work_width};
  int const available_height{primary ? std::max(320, work_height - 96) : work_height};
  auto const initial{fixed_size.value_or(point2s{640, 480})};
  int width{scale > 0 ? initial[0] * scale : fixed_size ? initial[0] : available_width};
  int height{scale > 0 ? initial[1] * scale : fixed_size ? initial[1] : available_height};
  if(scale == 0 && fixed_size) {
    double const fit{std::min({1., double(available_width) / width, double(available_height) / height})};
    width = static_cast<int>(width * fit);
    height = static_cast<int>(height * fit);
  }
  auto const *mode{fullscreen && primary ? glfwGetVideoMode(primary) : nullptr};
  if(mode) {
    windowed.x = work_x + std::max(0, (work_width - width) / 2);
    windowed.y = work_y + std::max(0, (work_height - height) / 2);
    windowed.width = width;
    windowed.height = height;
    glfwWindowHint(GLFW_REFRESH_RATE, mode->refreshRate);
    width = mode->width;
    height = mode->height;
  }
  handle.reset(glfwCreateWindow(width, height, "Su-27 Flanker Redux", mode ? primary : nullptr, nullptr));
  if(!handle) {
    throw std::runtime_error{"cannot create the Flanker window"};
  }
  glfwSetWindowSizeLimits(handle.get(), 320, 320, GLFW_DONT_CARE, GLFW_DONT_CARE);
  glfwSetWindowUserPointer(handle.get(), this);
  glfwSetKeyCallback(handle.get(), [](GLFWwindow *const target, int const key, int, int const action, int const mods){
    // Compositors usually handle this, but some pass Alt+F4 to the client.
    if(key == GLFW_KEY_F4 && (mods & GLFW_MOD_ALT)) {
      if(action == GLFW_PRESS) {
        glfwSetWindowShouldClose(target, GLFW_TRUE);
      }
      return;
    }
    auto &self{*static_cast<window *>(glfwGetWindowUserPointer(target))};
    if(key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
      auto &consumed{self.fullscreen_keys[key == GLFW_KEY_KP_ENTER]};
      if(action == GLFW_PRESS && (mods & GLFW_MOD_ALT)) {
        consumed = true;
        self.toggle_requested = !self.toggle_requested;
      }
      if(consumed) {
        if(action == GLFW_RELEASE) {
          consumed = false;
        }
        return;
      }
    }
    if(key >= 0 && key <= GLFW_KEY_LAST) {
      self.keys.push_back({key, action});
      if(action == GLFW_PRESS) {
        self.presses[static_cast<size_t>(key)] = true;
      }
    }
  });
  glfwSetCharCallback(handle.get(), [](GLFWwindow *const target, unsigned int const codepoint){
    static_cast<window *>(glfwGetWindowUserPointer(target))->characters.push_back(codepoint);
  });
  glfwSetMouseButtonCallback(handle.get(), [](GLFWwindow *const target, int const button, int const action, int){
    if(button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS) {
      static_cast<window *>(glfwGetWindowUserPointer(target))->clicked = true;
    }
  });
  glfwSetScrollCallback(handle.get(), [](GLFWwindow *const target, double, double const y){
    static_cast<window *>(glfwGetWindowUserPointer(target))->wheel_delta += y;
  });
  glfwSetCursorPosCallback(handle.get(), [](GLFWwindow *const target, double const x, double const y){
    auto &self{*static_cast<window *>(glfwGetWindowUserPointer(target))};
    if(self.captured && self.previous_cursor_valid) {
      self.mouse_delta[0] += x - self.previous_cursor[0];
      self.mouse_delta[1] += y - self.previous_cursor[1];
    }
    self.previous_cursor = {x, y};
    self.previous_cursor_valid = true;
  });
  glfwSetWindowFocusCallback(handle.get(), [](GLFWwindow *const target, int const focused){
    if(!focused) {
      auto &self{*static_cast<window *>(glfwGetWindowUserPointer(target))};
      self.capture(false);
      self.focus_lost = true;
    }
  });
  glfwMakeContextCurrent(handle.get());
  glfwSwapInterval(1);
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  // OpenGL 1.2 token omitted by the Windows system GL 1.1 header.
  GLint constexpr clamp_to_edge{0x812f};
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, clamp_to_edge);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, clamp_to_edge);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 640, 480, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  if(glGetError() != GL_NO_ERROR) {
    throw std::runtime_error{"cannot allocate the display texture"};
  }
  glDisable(GL_DITHER);
  glEnable(GL_TEXTURE_2D);
  glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
  glfwShowWindow(handle.get());
}

window::~window() {
  glDeleteTextures(1, &texture);
}

bool window::poll() {
  presses.fill(false);
  keys.clear();
  characters.clear();
  focus_lost = false;
  clicked = false;
  mouse_delta = {0, 0};
  wheel_delta = 0;
  glfwPollEvents();
  if(toggle_requested) {
    toggle_requested = false;
    toggle_fullscreen();
  }
  return !glfwWindowShouldClose(handle.get());
}

void window::toggle_fullscreen() {
  auto *const host{handle.get()};
  if(glfwGetWindowMonitor(host)) {
    glfwSetWindowMonitor(host, nullptr, windowed.x, windowed.y, windowed.width, windowed.height, GLFW_DONT_CARE);
    if(windowed.maximized) {
      glfwMaximizeWindow(host);
    }
    return;
  }

  glfwGetWindowSize(host, &windowed.width, &windowed.height);
  windowed.maximized = glfwGetWindowAttrib(host, GLFW_MAXIMIZED) == GLFW_TRUE;
  auto *monitor{glfwGetPrimaryMonitor()};
  // Wayland leaves window placement to the compositor.
  if(glfwGetPlatform() != GLFW_PLATFORM_WAYLAND) {
    glfwGetWindowPos(host, &windowed.x, &windowed.y);
    int count{};
    auto **monitors{glfwGetMonitors(&count)};
    int64_t best_area{};
    for(int i{}; i < count; ++i) {
      auto const *mode{glfwGetVideoMode(monitors[i])};
      if(!mode) {
        continue;
      }
      int x{}, y{};
      glfwGetMonitorPos(monitors[i], &x, &y);
      int const width{std::min(windowed.x + windowed.width, x + mode->width) - std::max(windowed.x, x)};
      int const height{std::min(windowed.y + windowed.height, y + mode->height) - std::max(windowed.y, y)};
      int64_t const area{int64_t{std::max(0, width)} * std::max(0, height)};
      if(area > best_area) {
        monitor = monitors[i];
        best_area = area;
      }
    }
  }
  if(auto const *mode{monitor ? glfwGetVideoMode(monitor) : nullptr}) {
    glfwSetWindowMonitor(host, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
  }
}

void window::present(std::span<uint32_t const> const pixels, point2s const size) {
  if(size[0] < 1 || size[1] < 1 || pixels.size() != static_cast<size_t>(size[0]) * static_cast<size_t>(size[1])) {
    throw std::invalid_argument{"display image dimensions do not match"};
  }
  int width{0};
  int height{0};
  glfwGetFramebufferSize(handle.get(), &width, &height);
  if(width <= 0 || height <= 0) {
    return;
  }
  auto const area{viewport(size)};
  glViewport(0, 0, width, height);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glViewport(area[0], area[1], area[2], area[3]);
  glBindTexture(GL_TEXTURE_2D, texture);
  if(size != texture_size) {
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size[0], size[1], 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    if(glGetError() != GL_NO_ERROR) {
      throw std::runtime_error{"cannot allocate display texture"};
    }
    texture_size = size;
  }
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size[0], size[1], GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
  glBegin(GL_TRIANGLE_STRIP);
  glTexCoord2f(0, 0);
  glVertex2f(-1, 1);
  glTexCoord2f(0, 1);
  glVertex2f(-1, -1);
  glTexCoord2f(1, 0);
  glVertex2f(1, 1);
  glTexCoord2f(1, 1);
  glVertex2f(1, -1);
  glEnd();
  // Submit the frame before EGL hands its buffer to the Wayland compositor.
  // NVIDIA can otherwise present black despite a correct framebuffer. A flush
  // is sufficient; waiting for GPU completion here would stall every frame.
  glFlush();
  glfwSwapBuffers(handle.get());
}

point2s window::resolution() const {
  int width{0};
  int height{0};
  glfwGetFramebufferSize(handle.get(), &width, &height);
  if(width <= 0 || height <= 0) {
    return texture_size;
  }
  if(width > 8192 || height > 8192) {
    throw std::runtime_error{"window framebuffer exceeds 8192 pixels per dimension"};
  }
  return {static_cast<int16_t>(width), static_cast<int16_t>(height)};
}

std::array<int, 4> window::viewport(point2s const source) const {
  int width{0};
  int height{0};
  glfwGetFramebufferSize(handle.get(), &width, &height);
  double const fit{std::min(double(width) / source[0], double(height) / source[1])};
  int const w{std::max(1, static_cast<int>(source[0] * fit))};
  int const h{std::max(1, static_cast<int>(source[1] * fit))};
  return {(width - w) / 2, (height - h) / 2, w, h};
}

std::optional<std::array<int, 2>> window::pointer() const {
  if(captured) {
    return {};
  }
  int width{0};
  int height{0};
  int pixels_x{0};
  int pixels_y{0};
  glfwGetWindowSize(handle.get(), &width, &height);
  glfwGetFramebufferSize(handle.get(), &pixels_x, &pixels_y);
  if(width <= 0 || height <= 0 || pixels_x <= 0 || pixels_y <= 0) {
    return {};
  }
  double x{0};
  double y{0};
  glfwGetCursorPos(handle.get(), &x, &y);
  auto const area{viewport(texture_size)};
  x = (x * pixels_x / width - area[0]) * texture_size[0] / area[2];
  y = (y * pixels_y / height - (pixels_y - area[1] - area[3])) * texture_size[1] / area[3];
  double const fit{std::min(texture_size[0] / 640., texture_size[1] / 480.)};
  x = (x - (texture_size[0] - 640 * fit) / 2) / fit;
  y = (y - (texture_size[1] - 480 * fit) / 2) / fit;
  if(x < 0 || y < 0 || x >= 640 || y >= 480) {
    return {};
  }
  return std::array<int, 2>{static_cast<int>(x), static_cast<int>(y)};
}

void window::title(std::string const &text) {
  glfwSetWindowTitle(handle.get(), text.c_str());
}

void window::capture(bool const enabled) {
  if(captured != enabled) {
    captured = enabled;
    previous_cursor_valid = false;
    glfwSetInputMode(handle.get(), GLFW_CURSOR, enabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
  }
}

bool window::held(int const key) const {
  if((key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) && fullscreen_keys[key == GLFW_KEY_KP_ENTER]) {
    return false;
  }
  return glfwGetKey(handle.get(), key) == GLFW_PRESS;
}

bool window::pressed(int const key) const {
  return key >= 0 && key <= GLFW_KEY_LAST && presses[static_cast<size_t>(key)];
}

GLFWwindow *window::get() const {
  return handle.get();
}

} // namespace flanker
