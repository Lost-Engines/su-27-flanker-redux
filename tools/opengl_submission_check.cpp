#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "io/binary.h"
#include "render/opengl_commands.h"

int main(int argc, char const *const *argv) {
  using flanker::binary_reader;
  using flanker::binary_view;
  using flanker::draw_command;
  using flanker::format_error;
  using flanker::point2s;
  using flanker::prepare_opengl_polygon;
  using flanker::read_file;
  size_t count{0};
  try {
    if(argc != 2) {
      throw std::invalid_argument{"usage: flanker_opengl_submission_check FIXTURE"};
    }
    auto const bytes{read_file(argv[1])};
    binary_reader r{binary_view{bytes}};
    auto const magic{r.take(4)};
    bool const radial_fixture{std::string{magic.begin(), magic.end()} == "GLP2"};
    if(!radial_fixture && std::string{magic.begin(), magic.end()} != "GLP1") {
      throw format_error{"not a GLP1/GLP2 fixture"};
    }
    while(r.remaining()) {
      auto const n{r.read<uint32_t>()};
      auto const m{r.read<uint32_t>()};
      binary_reader in{binary_view{r.take(n)}};
      binary_reader expected{binary_view{r.take(m)}};
      auto const width{in.read<uint16_t>()};
      auto const height{in.read<uint16_t>()};
      point2s const origin{in.read<int16_t>(), in.read<int16_t>()};
      draw_command c;
      c.mode = in.read<uint8_t>();
      c.colour = in.read<uint8_t>();
      bool const smooth{in.read<uint8_t>() != 0};
      c.radial = in.read<uint8_t>() != 0;
      auto const vertices{in.read<uint16_t>()};
      auto const bits{in.take(8)};
      std::copy(bits.begin(), bits.end(), c.pattern.begin());
      for(size_t j{0}; j < vertices; ++j) {
        c.points.push_back({in.read<int16_t>(), in.read<int16_t>()});
      }
      if(smooth) {
        auto const shades{in.take(vertices)};
        c.shades.assign(shades.begin(), shades.end());
      }
      in.done();
      auto const out{prepare_opengl_polygon(c, width, height, origin)};
      bool ok{out.has_value() == bool{expected.read<uint8_t>() != 0}};
      if(out) {
        ok &= out->smooth == bool{expected.read<uint8_t>() != 0};
        ok &= out->blend == bool{expected.read<uint8_t>() != 0};
        ok &= out->stipple == bool{expected.read<uint8_t>() != 0};
        if(radial_fixture) {
          ok &= out->radial == (expected.read<uint8_t>() != 0);
        }
        ok &= out->points.size() == expected.read<uint16_t>();
        if(out->stipple) {
          auto const mask{expected.take(128)};
          ok &= std::ranges::equal(mask, out->mask);
        }
        for(size_t j{0}; j < out->points.size(); ++j) {
          std::array<int32_t, 2> const p{expected.read<int32_t>(), expected.read<int32_t>()};
          auto const rgba{expected.take(4)};
          auto const shade{out->colours[j]};
          std::array<uint8_t, 4> const colour{shade, static_cast<uint8_t>(shade * 3 + 7), static_cast<uint8_t>(shade * 5 + 19), out->alphas.empty() ? out->alpha : out->alphas[j]};
          ok &= p == out->points[j] && std::ranges::equal(rgba, colour);
        }
      }
      if(!ok) {
        throw format_error{"OpenGL submission differs"};
      }
      expected.done();
      ++count;
    }
    std::cout << count << " original OpenGL polygon submissions matched\n";
  } catch(std::exception const &e) {
    std::cerr << "case " << count << ": " << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
