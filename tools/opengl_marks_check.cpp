#include <cstdlib>
#include <iostream>
#include "io/binary.h"
#include "render/opengl_commands.h"
int main(int argc, char const *const *argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::draw_command;
  using flanker::drawing_kind;
  using flanker::format_error;
  using flanker::point2s;
  using flanker::prepare_opengl_marks;
  using flanker::read_file;
  size_t count{0};
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_opengl_marks_check FIXTURE"};
    }
    auto const raw{read_file(argv[1])};
    binary_reader r{binary_view{raw}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "GLM1") {
      throw format_error{"not a GLM1 fixture"};
    }
    while(r.remaining()) {
      auto const width{r.read<uint16_t>()};
      auto const height{r.read<uint16_t>()};
      point2s const origin{r.read<int16_t>(), r.read<int16_t>()};
      auto const kind{r.read<uint8_t>()};
      draw_command c;
      c.kind = kind == 0 ? drawing_kind::line : kind == 1 ? drawing_kind::point : drawing_kind::sprite;
      c.colour = r.read<uint8_t>();
      c.closed = r.read<uint8_t>() != 0;
      auto const n{r.read<uint8_t>()};
      for(size_t j{0}; j < n; ++j) {
        c.points.push_back({r.read<int16_t>(), r.read<int16_t>()});
      }
      auto const output{prepare_opengl_marks(c, width, height, origin)};
      bool ok{output.has_value() == (r.read<uint8_t>() != 0)};
      if(output) {
        ok &= output->line == (r.read<uint8_t>() == 3);
        ok &= output->point_size == r.read<uint8_t>();
        ok &= output->points.size() == r.read<uint16_t>();
        for(auto p : output->points) {
          std::array<int32_t, 2> const expected{r.read<int32_t>(), r.read<int32_t>()};
          auto const colour{r.read<uint8_t>()};
          ok &= p == expected && c.colour == colour;
        }
      }
      if(!ok) {
        throw format_error{"OpenGL marks differ"};
      }
      ++count;
    }
    std::cout << count << " original OpenGL line/point/marker submissions matched\n";
  } catch(std::exception const &e) {
    std::cerr << "case " << count << ": " << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
