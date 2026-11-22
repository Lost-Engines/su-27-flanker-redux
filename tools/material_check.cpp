#include <cstdlib>
#include <iostream>
#include "render/geometry.h"
#include "resources/game_data.h"

int main(int argc, char **argv) {
  using flanker::basis3s;
  using flanker::binary_view;
  using flanker::format_error;
  using flanker::game_data;
  using flanker::materials;
  using flanker::read_file;
  using flanker::vector3s;
  using flanker::view_context;
  try {
    if(argc != 3) {
      throw std::invalid_argument{"usage: flanker_material_check ASSETS FIXTURE"};
    }
    game_data const data{argv[1]};
    auto const bytes{read_file(argv[2])};
    binary_view const input{bytes};
    if(bytes.size() < 4 || input.read<uint32_t>(0) != 0x314c434d || (bytes.size() - 4) % 46) {
      throw format_error{"not an MCL1 material fixture"};
    }
    size_t count{0};
    for(size_t offset{4}; offset < bytes.size(); offset += 46) {
      materials colours{data.image};
      colours.remap(data.image, input.read<uint32_t>(offset), 0x464820);
      colours.base = static_cast<uint8_t>(input.read<uint32_t>(offset + 4));
      view_context view;
      view.ambient = input.read<int16_t>(offset + 8);
      view.diffuse = input.read<int16_t>(offset + 10);
      basis3s basis;
      vector3s normal;
      for(size_t i{0}; i < 3; ++i) {
        view.light[i] = input.read<int16_t>(offset + 12 + i * 2);
        normal[i] = input.read<int16_t>(offset + 36 + i * 2);
        for(size_t j{0}; j < 3; ++j) {
          basis[i][j] = input.read<int16_t>(offset + 18 + (i * 3 + j) * 2);
        }
      }
      auto const material{input.read<uint16_t>(offset + 42)};
      if(colours.flat(material, view.ambient) != input.read<uint8_t>(offset + 44) || colours.normal(material, view, basis, normal) != input.read<uint8_t>(offset + 45)) {
        throw format_error{"native material mismatch at case " + std::to_string(count)};
      }
      ++count;
    }
    std::cout << count * 2 << " flat/normal material results matched original code\n";
  } catch(std::exception const &error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
