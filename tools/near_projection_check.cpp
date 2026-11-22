#include <cstdlib>
#include <iostream>
#include "render/world.h"

int main(int argc, char **argv) {
  using flanker::framebuffer;
  using flanker::game_data;
  using flanker::model_renderer;
  using flanker::model_transform;
  using flanker::narrow16;
  using flanker::point2s;
  using flanker::rotate;
  using flanker::set_projection;
  using flanker::view_context;
  if(argc != 2) {
    throw std::invalid_argument{"usage: flanker_near_projection_check ASSETS"};
  }
  game_data data{argv[1]};
  size_t cases{0};
  size_t raster_cases{0};
  for(auto const name : {"otbojnik", "otbojni1", "su25", "zabor", "zabor1"}) {
    int const radius{std::max(32, int{data.models.at(name).nodes.at(0).radius})};
    for(auto const size : {point2s{640, 480}, point2s{3840, 2160}}) {
      // Native 90-degree projection, plus narrower 60- and 30-degree views.
      for(auto const frustum : {point2s{10000, 10000}, point2s{10000, 17320}, point2s{5000, 18660}}) {
        view_context view;
        set_projection(view, size, {frustum[0], narrow16(frustum[0] * size[1] / size[0]), frustum[1]});
        for(int x : {-radius * 2, -radius, -radius / 2, 0, radius / 2, radius, radius * 2}) {
          for(int z : {-radius, -radius / 2, -16, 0, 16, radius / 2, radius, radius * 2}) {
            for(int angle : {0, 1024, 2048, 4096}) {
              model_transform transform;
              transform.basis = {{{16384, 0, 0}, {0, -16384, 0}, {0, 0, 16384}}};
              rotate(transform.basis, 1, angle, data.trigonometry);
              transform.position = {x, -64, z};
              transform.projection_mode = 0;
              model_renderer renderer{data, view};
              renderer.globals[0] = 1;
              try {
                renderer.draw(name, transform, {}, 0, true);
                // Exercise raster clipping as well as command generation at the
                // near plane, without allocating a 4K framebuffer for every pose.
                if(x == 0 && z == 16 && angle == 0) {
                  framebuffer frame{size[0], size[1]};
                  frame.clear(255);
                  frame.draw(renderer.commands);
                  ++raster_cases;
                }
              }
              catch(std::exception const &error) {
                std::cerr << name << " at (" << x << ",-64," << z << "), yaw " << angle << ", viewport " << size[0] << 'x' << size[1] << ", frustum " << frustum[0] << '/' << frustum[1] << ": " << error.what() << '\n';
                return EXIT_FAILURE;
              }
              ++cases;
            }
          }
        }
      }
    }
  }
  std::cout << cases << " close fence, blast-deflector and aircraft projections and " << raster_cases << " near-plane raster draws passed\n";
}
