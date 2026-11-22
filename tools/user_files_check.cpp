#include <chrono>
#include <iostream>
#include "platform/user_files.h"

namespace {
void require(bool const value, char const *const message) {
  if(!value) {
    throw std::runtime_error{message};
  }
}
struct scratch_directory {
  std::filesystem::path path{std::filesystem::temp_directory_path() / ("flanker-files-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))};
  scratch_directory() {
    if(!std::filesystem::create_directory(path)) {
      throw std::runtime_error{"test directory already exists"};
    }
  }
  ~scratch_directory() {
    std::error_code ignored;
    std::filesystem::remove_all(path, ignored);
  }
};
}
auto main()->int {
  try {
    scratch_directory scratch;
    auto const path{scratch.path / std::filesystem::path{u8"saved mission \u00e9.mis"}};
    flanker::bytes const first{0, 13, 10, 26, 255, 128, 65};
    flanker::bytes const second{2, 0, 17};
    flanker::write_new_file(path, first);
    require(flanker::read_file(path) == first, "new save changed binary contents");
    bool rejected{false};
    try {
      flanker::write_new_file(path, second);
    } catch(std::filesystem::filesystem_error const &) {
      rejected = true;
    }
    require(rejected && flanker::read_file(path) == first, "exclusive creation overwrote an existing save");
    flanker::save_file(path, second);
    require(flanker::read_file(path) == second, "replacing an existing save failed");
    flanker::save_file(path, {});
    require(std::filesystem::file_size(path) == 0, "empty replacement retained old bytes");
    auto const fresh{scratch.path / "new folder" / "new.mis"};
    flanker::save_file(fresh, first);
    require(flanker::read_file(fresh) == first, "saving to a new folder failed");
    auto const blocked{scratch.path / "directory.mis"};
    std::filesystem::create_directory(blocked);
    flanker::write_new_file(blocked / "existing.mis", first);
    rejected = false;
    try {
      flanker::save_file(blocked, second);
    } catch(std::filesystem::filesystem_error const &) {
      rejected = true;
    }
    require(rejected && flanker::read_file(blocked / "existing.mis") == first, "failed replacement damaged the destination");
    for(auto const &entry : std::filesystem::recursive_directory_iterator{scratch.path}) {
      require(entry.path().filename().string().find(".tmp-") == std::string::npos, "failed replacement left a temporary file");
    }
    std::cout << "File creation, collision protection, replacement and failure cleanup passed, including Unicode paths and binary data\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
