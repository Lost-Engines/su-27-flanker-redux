#include "shape.h"
#include <algorithm>
#include <utility>

namespace flanker {
namespace {

std::optional<size_t> pointer(binary_view const &file, size_t const offset) {
  auto const value{file.read<uint16_t>(offset)};
  if(value == 0) {
    return std::nullopt;
  }
  file.require(value >= 4, "invalid SSH pointer");
  return value - 4;
}

std::vector<uint16_t> words(binary_view const &file, size_t const offset, size_t const count) {
  file.range(offset, count * 2);
  std::vector<uint16_t> result;
  result.reserve(count);
  for(size_t i{0}; i < count; ++i) {
    result.push_back(file.read<uint16_t>(offset + i * 2));
  }
  return result;
}

vector3s vector_at(binary_view const &file, size_t const offset) {
  return {file.read<int16_t>(offset), file.read<int16_t>(offset + 2), file.read<int16_t>(offset + 4)};
}

} // anonymous namespace

shape::shape(std::span<uint8_t const> const data, std::string const &name) {
  read_node(binary_view{data, name}, 0, 0);
}

void shape::read_node(binary_view const &file, size_t const offset, size_t const depth) {
  /// Embedded nodes share the original file's pointer base, including cyclic links.
  if(nodes.contains(offset)) {
    return;
  }
  file.require(depth <= 128, "excessive SSH nesting");
  file.require(file.read<uint8_t>(offset) == 0x2e, "invalid SSH node");
  auto &node{nodes[offset]};
  if(auto const label{pointer(file, offset + 1)}) {
    node.name = file.terminated_string(*label);
  }
  node.radius = file.read<uint16_t>(offset + 3);
  node.field_05 = file.read<uint16_t>(offset + 5);
  node.flags = file.read<uint16_t>(offset + 7);
  node.coordinate_shift = file.read<int16_t>(offset + 9);
  node.scale = file.read<float>(offset + 11);
  if(auto const table{pointer(file, offset + 17)}) {
    auto const count{file.read<uint16_t>(*table)};
    file.range(*table + 2, size_t{count} * 6);
    for(size_t i{0}; i < count; ++i) {
      node.vertices.push_back(vector_at(file, *table + 2 + i * 6));
    }
  }
  if(auto const table{pointer(file, offset + 15)}) {
    auto const count{file.read<uint16_t>(*table)};
    for(size_t i{0}; i < count; ++i) {
      size_t const at{*table + 2 + i * 7};
      node.lod.push_back({file.read<uint16_t>(at), file.read<uint8_t>(at + 2), file.read<uint16_t>(at + 3), file.read<uint16_t>(at + 5)});
    }
  }
  if(auto const table{pointer(file, offset + 25)}) {
    for(auto const value : words(file, *table + 2, file.read<uint16_t>(*table))) {
      node.parameters.push_back(std::bit_cast<int16_t>(value));
    }
  }
  if(auto const table{pointer(file, offset + 21)}) {
    auto const count{file.read<uint16_t>(*table)};
    for(size_t i{0}; i < count; ++i) {
      size_t const at{*table + 2 + i * 8};
      auto const indices{pointer(file, at + 6)};
      file.require(indices.has_value(), "null ordering table");
      node.ordering.push_back({vector_at(file, at), words(file, *indices + 2, file.read<uint16_t>(*indices))});
    }
  }
  if(auto const table{pointer(file, offset + 23)}) {
    node.shadow = shape_shadow{file.read<uint16_t>(*table), file.read<uint16_t>(*table + 4), words(file, *table + 6, file.read<uint16_t>(*table + 2))};
  }
  if(auto const table{pointer(file, offset + 19)}) {
    for(auto const raw : words(file, *table + 2, file.read<uint16_t>(*table))) {
      file.require(raw >= 4, "invalid surface pointer");
      size_t const at{size_t{raw} - 4};
      shape_surface surface;
      surface.kind = file.read<uint8_t>(at);
      if(surface.kind <= 4 || surface.kind == 6) {
        auto const count{file.read<uint16_t>(at + 1)};
        if(count != 0) {
          auto const indices{pointer(file, at + 3)};
          file.require(indices.has_value(), "null vertex indices");
          surface.indices = words(file, *indices, count);
        }
        surface.colour = file.read<uint16_t>(at + 5);
        if(surface.kind == 2 || surface.kind == 4) {
          surface.back_colour = file.read<uint16_t>(at + 7);
          surface.normal = vector_at(file, at + 9);
          surface.vertex_normals = count > 1 && surface.indices[count - 1] == surface.indices[count - 2];
        } else if(surface.kind == 3) {
          surface.pattern_colour = file.read<uint16_t>(at + 7);
          surface.edge_colour = file.read<uint16_t>(at + 9);
          surface.pattern = file.read<uint16_t>(at + 11);
        } else {
          surface.reserved = file.read<uint16_t>(at + 7);
        }
        if(std::ranges::any_of(surface.indices, [&](auto const index){ return index >= node.vertices.size(); })) {
          warnings.push_back("surface vertex index exceeds node vertex count");
        }
      } else if(surface.kind >= 16 && surface.kind <= 18) {
        surface.reference = file.read<uint16_t>(at + 1);
        surface.condition = file.read<uint16_t>(at + 3);
        surface.translation = vector_at(file, at + 5);
        auto const count{file.read<uint16_t>(at + 11)};
        for(size_t i{0}; i < count; ++i) {
          shape_command command;
          command.word = file.read<uint16_t>(at + 13 + i * 4);
          command.argument = file.read<uint16_t>(at + 15 + i * 4);
          if((command.word & 0x700) == 0x200) {
            file.require(command.argument >= 4, "invalid curve pointer");
            size_t const curve{size_t{command.argument} - 4};
            command.curve = shape_curve{file.read<uint16_t>(curve), {}};
            auto const pairs{file.read<uint16_t>(curve + 2)};
            for(size_t pair{0}; pair < pairs; ++pair) {
              command.curve->points.push_back({file.read<int16_t>(curve + 4 + pair * 4), file.read<int16_t>(curve + 6 + pair * 4)});
            }
          }
          surface.commands.push_back(std::move(command));
        }
        if(surface.kind == 16 && surface.reference != 0) {
          file.require(surface.reference >= 4, "invalid embedded node pointer");
          read_node(file, size_t{surface.reference} - 4, depth + 1);
        }
      } else {
        warnings.push_back("unsupported surface kind " + std::to_string(surface.kind));
      }
      node.surfaces.push_back(std::move(surface));
    }
  }
  for(auto const &level : node.lod) {
    if(level.vertices > node.vertices.size() || level.surfaces > node.surfaces.size()) {
      warnings.push_back("LOD exceeds node table counts");
    }
  }
  for(auto const &order : node.ordering) {
    if(std::ranges::any_of(order.surfaces, [&](auto const index){ return index >= node.surfaces.size(); })) {
      warnings.push_back("ordering exceeds node surface count");
    }
  }
}

} // namespace flanker
