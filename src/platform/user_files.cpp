#include "user_files.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <fstream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif // NOMINMAX
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif // WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif // _WIN32

namespace flanker {
std::filesystem::path user_data_directory() {
#ifdef _WIN32
  if(auto const *p = std::getenv("APPDATA"); p && *p) {
    return std::filesystem::path{p} / "Lost Engines" / "flanker-redux";
  }
#else
  if(auto const *p = std::getenv("XDG_DATA_HOME"); p && *p) {
    return std::filesystem::path{p} / "flanker-redux";
  }
  if(auto const *p = std::getenv("HOME"); p && *p) {
    return std::filesystem::path{p} / ".local" / "share" / "flanker-redux";
  }
#endif // _WIN32
  throw format_error{"no user data directory is available"};
}
std::filesystem::path user_config_directory() {
#ifdef _WIN32
  return user_data_directory();
#else
  if(auto const *p = std::getenv("XDG_CONFIG_HOME"); p && *p) {
    return std::filesystem::path{p} / "flanker-redux";
  }
  if(auto const *p = std::getenv("HOME"); p && *p) {
    return std::filesystem::path{p} / ".config" / "flanker-redux";
  }
  throw format_error{"no user configuration directory is available"};
#endif // _WIN32
}
void write_new_file(std::filesystem::path const &path, std::span<uint8_t const> const contents) {
#ifdef _WIN32
  // MinGW's wide-path filebuf cannot open ios::noreplace. CREATE_NEW retains
  // exclusive creation and supports Unicode paths without a check/open race.
  HANDLE file{CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
  if(file == INVALID_HANDLE_VALUE) {
    throw std::filesystem::filesystem_error{"Cannot create file", path, {static_cast<int>(GetLastError()), std::system_category()}};
  }
  try {
    size_t at{0};
    while(at < contents.size()) {
      DWORD written{};
      DWORD const count{static_cast<DWORD>(std::min<size_t>(contents.size() - at, 1U << 30))};
      if(!WriteFile(file, contents.data() + at, count, &written, nullptr)) {
        throw std::filesystem::filesystem_error{"Cannot write file", path, {static_cast<int>(GetLastError()), std::system_category()}};
      }
      if(!written) {
        throw std::filesystem::filesystem_error{"Cannot write file", path, std::make_error_code(std::errc::io_error)};
      }
      at += written;
    }
    if(!CloseHandle(file)) {
      throw std::filesystem::filesystem_error{"Cannot close file", path, {static_cast<int>(GetLastError()), std::system_category()}};
    }
    file = INVALID_HANDLE_VALUE;
  } catch(...) {
    if(file != INVALID_HANDLE_VALUE) {
      CloseHandle(file);
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    throw;
  }
#else
  errno = 0;
  std::ofstream file{path, std::ios::binary | std::ios::out | std::ios::noreplace};
  if(!file) {
    throw std::filesystem::filesystem_error{"Cannot create file", path, {errno ? errno : EIO, std::generic_category()}};
  }
  file.write(reinterpret_cast<char const *>(contents.data()), static_cast<std::streamsize>(contents.size()));
  file.close();
  if(!file) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    throw std::filesystem::filesystem_error{"Cannot write file", path, std::make_error_code(std::errc::io_error)};
  }
#endif // _WIN32
}
void save_file(std::filesystem::path const &path, std::span<uint8_t const> const contents) {
  if(!path.parent_path().empty()) {
    std::filesystem::create_directories(path.parent_path());
  }
  auto temporary{path};
  temporary += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
  write_new_file(temporary, contents);
  try {
#ifdef _WIN32
    // Windows rename does not replace an existing destination. Keep the old
    // save in place until the completed temporary file can replace it.
    if(!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
      throw std::filesystem::filesystem_error{"Cannot replace file", temporary, path, {static_cast<int>(GetLastError()), std::system_category()}};
    }
#else
    std::filesystem::rename(temporary, path);
#endif // _WIN32
  } catch(...) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    throw;
  }
}
std::filesystem::path save_user_file(std::string const &group, std::string const &prefix, std::string const &extension, std::span<uint8_t const> const contents) {
  auto const directory{user_data_directory() / group};
  std::filesystem::create_directories(directory);
  auto const stamp{std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count()};
  auto const path{directory / (prefix + "-" + std::to_string(stamp) + extension)};
  write_new_file(path, contents);
  return path;
}
} // namespace flanker
