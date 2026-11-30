# Builds and releases

The GitHub workflow runs one job each for Linux x86-64, Windows x86-64 and macOS
Apple Silicon. Each builds and runs the Debug tests, then builds only the Release
game executable for packaging. All use C++26. Linux uses GCC 14; Windows
uses MSYS2 UCRT64; macOS uses Homebrew GCC for C++ and Apple Clang for C and
Objective-C. All game C++ remains on GCC with C++26 enabled. Apple Clang is
confined to the platform dependencies that include Apple's SDK headers; there
is no Apple-Clang C++ fallback or reduced language mode. GLFW follows upstream `master`.
Miniaudio comes from a checksum-verified source archive. Linux and Windows use
their toolchain's Boost.Program_options package. macOS builds that component
from a pinned Boost release with the game's GCC and C++ runtime.

The Debug stage builds the `flanker_test_binaries` target with `-g -Og` for
C++. This keeps debug symbols and assertions enabled and makes the full-length
mission and replay tests practical in CI. The suite runs the format, arithmetic,
network and save-file tests, exercises the mission editor, decodes
the bundled resources, checks automatic resource discovery and runs a short
flight. Analysis comparison tools are not built in CI. Linux also runs the OpenGL compositing test on a temporary virtual display. CI uses
the checked-in assets; it does not download installation media or native
comparison fixtures.
The larger original-code comparison results are recorded in [validation](validation.md).

Runtime packages contain the executable, the curated `assets` directory, README,
licence notices and build/validation notes. The inventory names and hashes each
resource. The archive step checks those hashes and rejects unexpected files in
the stage. Installation media, original executables, user saves and captures are
not packaged. The installed executable validates its bundled data before CI
creates a package. Compiler runtimes and GLFW are linked
statically for these builds; operating-system graphics/audio libraries remain
system dependencies.

Successful code, resource or build-configuration pushes to `master` publish the three Release packages, plus
SHA-256 checksums, under a commit-specific release tag. Packages and test
reports are retained as short-lived workflow artifacts. Debug executables are
not packaged. A slower older build
cannot replace a newer release. Pull requests only build and test. A manual run
can publish the selected master commit after the same checks pass.
Once all three packages and their checksums are published, older published
releases and their downloads are retired. The newest release, drafts and Git
tags are retained, matching Darker C++ and TFX C++. A failed build or upload
leaves the previous release available.

To run the tests locally:

```sh
cmake -S . -B build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_COMPILER=g++ -DCMAKE_CXX_FLAGS_DEBUG="-g -Og" -DBUILD_TESTING=ON
cmake --build build-debug --target flanker_test_binaries --parallel
ctest --test-dir build-debug --output-on-failure --parallel
```

To build a portable Linux release package:

```sh
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER=g++ -DFLANKER_STATIC_RUNTIME=ON \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF
cmake --build build-release --target flanker --parallel
cmake --install build-release --prefix "$PWD/package/su-27-flanker-redux" --component Runtime
package/su-27-flanker-redux/flanker --check-data
cmake -DPACKAGE_ROOT="$PWD/package" -DOUTPUT_DIR="$PWD/dist" \
  -DPLATFORM=linux-x86_64 -P cmake/package.cmake
```

Use a fresh staging directory. GLFW is bundled so
its code and licence travel together. Assets are copied beside the executable
in source builds as well as releases. `FLANKER_TEST_OPENGL=ON`
adds a display-dependent test; it is off by default for headless developer builds.
