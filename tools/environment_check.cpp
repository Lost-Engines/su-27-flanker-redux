#include <algorithm>
#include <cstdlib>
#include <iostream>
#include "render/actors.h"

namespace {
using flanker::actor_drawing;
using flanker::actor_view;
using flanker::binary_reader;
using flanker::binary_view;
using flanker::bytes;
using flanker::cloud_layer;
using flanker::format_error;
using flanker::game_data;
using flanker::model_transform;
using flanker::project_actor;
using flanker::project_sun;
using flanker::read_file;
using flanker::repeat_clouds;
using flanker::vector3i;
using flanker::view_context;
struct writer {
  bytes data;
  template<typename type> void put(type value) {
    for(size_t i{0}; i < sizeof(type); ++i) {
      data.push_back(static_cast<uint8_t>(static_cast<uint64_t>(value) >> (i * 8)));
    }
  }
  void pose(model_transform const &pose) {
    for(auto const &c : pose.basis) {
      for(auto v : c) {
        put(v);
      }
    }
    for(auto v : pose.position) {
      put(v);
    }
  }
  void actor(actor_view const &a) {
    put(a.model);
    pose(a.pose);
  }
};
model_transform pose(binary_view const &b, size_t offset) {
  model_transform p;
  for(auto &c : p.basis) {
    for(auto &v : c) {
      v = b.read<int16_t>(offset);
      offset += 2;
    }
  }
  for(auto &v : p.position) {
    v = b.read<int32_t>(offset);
    offset += 4;
  }
  return p;
}
actor_view actor(binary_reader &r) {
  actor_view a;
  a.model = r.read<uint16_t>();
  a.pose = pose(binary_view{r.take(30)}, 0);
  return a;
}
view_context view(binary_view const &b) {
  view_context v;
  v.flags = b.read<uint16_t>(0x14);
  v.detail_shift = b.read<int16_t>(0x18);
  for(size_t i{0}; i < 3; ++i) {
    v.scales[i] = b.read<int16_t>(0x1a + i * 2);
    v.light[i] = b.read<int16_t>(0xef + i * 2);
    v.camera_position[i] = b.read<int32_t>(0xb3 + i * 4);
  }
  for(size_t i{0}; i < 2; ++i) {
    v.centre[i] = b.read<int16_t>(0x20 + i * 2);
  }
  return v;
}
} // anonymous namespace

int main(int const argc, char const *const *const argv) {
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_environment_check ASSETS FIXTURES"};
    }
    game_data const data{argv[1]};
    auto const file{read_file(argv[2], 256U * 1024U * 1024U)};
    binary_reader r{binary_view{file}};
    auto const magic{r.take(4)};
    if(std::string{magic.begin(), magic.end()} != "ENV1") {
      throw format_error{"not an ENV1 file"};
    }
    std::array<size_t, 4> counts{};
    while(r.remaining()) {
      auto const kind{r.read<uint32_t>()};
      auto const size{r.read<uint32_t>()};
      auto const expected_size{r.read<uint32_t>()};
      binary_reader input{binary_view{r.take(size)}};
      auto const expected{r.take(expected_size)};
      writer w;
      if(kind == 0) {
        binary_view const a{input.take(512)};
        auto const v{view(binary_view{input.take(512)})};
        auto const camera{pose(binary_view{input.take(128)}, 0)};
        actor_view object;
        object.model = a.read<uint16_t>(0x7f);
        object.flags = a.read<uint32_t>(0x87);
        object.pose = pose(a, 0x31);
        game_data::model_metadata metadata;
        metadata.radius = input.read<int16_t>();
        metadata.maximum_distance = input.read<int16_t>();
        auto const valid{input.read<uint32_t>()};
        object.type = input.read<uint32_t>();
        auto const shift{input.read<uint32_t>()};
        auto const palette{input.read<uint32_t>()};
        auto const allocation{input.read<uint8_t>()};
        auto const result{valid && allocation ? project_actor(object, metadata, v, camera, static_cast<uint8_t>(shift), static_cast<uint8_t>(palette)) : std::nullopt};
        w.put<uint32_t>(result ? static_cast<uint32_t>(result->kind) + 1 : 0);
        if(result) {
          w.put(static_cast<int32_t>(result->depth));
          if(result->kind == actor_drawing::model) {
            w.put(result->transform.projection_mode);
            w.put(result->distance);
            w.pose(result->transform);
          } else {
            for(auto v : result->point) {
              w.put(v);
            }
            w.put(result->colour);
          }
        }
      } else if(kind == 1) {
        auto const v{view(binary_view{input.take(512)})};
        auto const clouds{input.read<int32_t>()};
        auto const height{input.read<int32_t>()};
        auto const strength{input.read<int32_t>()};
        auto const image{input.read<int32_t>()};
        auto const allocation{input.read<uint8_t>()};
        auto const result{project_sun(v, clouds != 0, height, strength)};
        w.put(result.glare);
        bool const visible{result.point && image && allocation};
        w.put<uint32_t>(visible);
        if(visible) {
          for(auto v : *result.point) {
            w.put(v);
          }
        }
      } else if(kind == 2) {
        auto const weather{input.read<int32_t>()};
        auto const height{input.read<int32_t>()};
        auto const seed{input.read<uint32_t>()};
        cloud_layer clouds{data};
        clouds.create(weather, height, seed);
        w.put<uint32_t>(clouds.active());
        if(clouds.active()) {
          w.put(clouds.height());
          w.put(clouds.random_state());
          for(auto const &a : clouds.actors()) {
            w.actor(a);
          }
        }
      } else if(kind == 3) {
        vector3i camera;
        for(auto &v : camera) {
          v = input.read<int32_t>();
        }
        std::array<actor_view, 7> objects;
        for(auto &a : objects) {
          a = actor(input);
        }
        repeat_clouds(objects, camera, [&](actor_view const &a){w.actor(a);});
        for(auto const &a : objects) {
          w.actor(a);
        }
      } else {
        throw format_error{"unknown environment operation"};
      }
      input.done();
      if(!std::ranges::equal(w.data, expected)) {
        size_t i{0};
        while(i < w.data.size() && i < expected.size() && w.data[i] == expected[i]) {
          ++i;
        }
        std::cerr << "environment kind " << kind << " case " << counts.at(kind) << " differs at byte " << i << " (" << w.data.size() << '/' << expected.size() << ")\n";
        return EXIT_FAILURE;
      }
      ++counts.at(kind);
    }
    std::cout << counts[0] << " actor, " << counts[1] << " sun, " << counts[2] << " cloud creation, " << counts[3] << " cloud repetition cases matched\n";
  } catch(std::exception const &e) {
    std::cerr << e.what() << '\n';
    return EXIT_FAILURE;
  }
}
