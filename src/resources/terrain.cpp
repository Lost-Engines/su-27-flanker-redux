#include "terrain.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include "math/fixed.h"
#include "detail/terrain_partition.h"

namespace flanker {
namespace {

std::optional<terrain_node> read_node(binary_reader &reader, size_t const origin, bool alternate, size_t const depth = 0) {
  if(depth > 128) {
    throw format_error{"excessive terrain nesting"};
  }
  size_t const offset{origin + reader.position()};
  auto const length{reader.read<uint16_t>()};
  if(length == 0) {
    return std::nullopt;
  }
  auto const raw{reader.take(length)};
  binary_view const data{raw, "terrain record"};
  binary_reader payload{data};
  terrain_node node;
  node.offset = offset;
  node.stored_size = size_t{length} + 2;
  node.kind = payload.read<uint16_t>();
  switch(node.kind) {
  case 0x2003:
    {
    auto const count{payload.read<uint16_t>()};
    auto const stored{payload.read<uint16_t>()};
    size_t actual{0};
    for(size_t i{0}; i < count; ++i) {
      auto child{read_node(payload, offset + 2, alternate, depth + 1)};
      data.require(child.has_value(), "empty child geometry");
      actual += child->stored_size - 2;
      node.children.push_back(std::move(*child));
    }
    data.require(actual == stored, "incorrect group payload size");
    if(alternate) {
      std::vector<terrain_node> converted;
      for(auto &child : node.children) {
        if(child.kind != 0x2005) {
          converted.push_back(std::move(child));
          continue;
        }
        std::vector<point2s> points;
        for(auto p : child.vertices) {
          points.push_back({p[0], p[1]});
        }
        for(auto const &part : partition_flat_terrain(points)) {
          auto piece{child};
          piece.vertices.clear();
          for(auto i : part) {
            piece.vertices.push_back(child.vertices[i]);
          }
          converted.push_back(std::move(piece));
        }
      }
      node.children = std::move(converted);
    }
    break;
  }
  case 0x2004:
    {
    auto const count{payload.read<uint16_t>()};
    for(size_t i{0}; i < count; ++i) {
      scenery_placement placement;
      for(auto &component : placement.position) {
        component = payload.read<int16_t>();
      }
      placement.model = payload.read<uint16_t>();
      placement.angle = payload.read<uint16_t>();
      node.placements.push_back(placement);
    }
    break;
  }
  case 0x2005:
    {
    node.material = payload.read<int16_t>();
    node.radius = payload.read<uint16_t>();
    node.cutoff = payload.read<int16_t>();
    auto const count{payload.read<int16_t>()};
    data.require(count >= 0, "negative flat vertex count");
    for(int i{0}; i < count; ++i) {
      node.vertices.push_back({payload.read<int16_t>(), payload.read<int16_t>(), 0});
    }
    break;
  }
  case 0x200e:
    {
    node.colour = payload.read<uint8_t>();
    auto const count{payload.read<uint16_t>()};
    for(size_t i{0}; i < count; ++i) {
      node.vertices.push_back({payload.read<int16_t>(), payload.read<int16_t>(), 0});
    }
    break;
  }
  case 0x2006:
    {
    data.require(payload.read<uint16_t>() == length - 2, "incorrect mesh payload size");
    node.radius = payload.read<uint16_t>();
    for(auto &value : node.bounds) {
      value = payload.read<int16_t>();
    }
    for(auto &value : node.centre) {
      value = payload.read<int16_t>();
    }
    node.edge_radius = payload.read<uint16_t>();
    for(auto &value : node.vertex_counts) {
      value = payload.read<uint16_t>();
    }
    for(auto &value : node.face_counts) {
      value = payload.read<uint16_t>();
    }
    data.require(std::is_sorted(node.vertex_counts.begin(), node.vertex_counts.end()) && std::is_sorted(node.face_counts.begin(), node.face_counts.end()), "unordered mesh detail counts");
    auto const vertex_offset{payload.read<uint16_t>()};
    std::vector<uint16_t> face_offsets;
    for(size_t i{0}; i < node.face_counts[2]; ++i) {
      face_offsets.push_back(payload.read<uint16_t>());
    }
    bytes covered(raw.size(), 0);
    std::fill_n(covered.data(), payload.position(), 1);
    auto const claim{[&](size_t const at, size_t const count){
      data.require(at >= 2, "mesh pointer before payload");
      data.range(at, count);
      std::fill_n(covered.data() + at, count, 1);
    }};
    for(size_t i{0}; i < node.vertex_counts[2]; ++i) {
      size_t const at{vertex_offset + i * 6};
      claim(at, 6);
      node.vertices.push_back({data.read<int16_t>(at), data.read<int16_t>(at + 2), data.read<int16_t>(at + 4)});
    }
    for(size_t const at : face_offsets) {
      claim(at, 8);
      terrain_face face;
      face.normal = {data.read<int16_t>(at), data.read<int16_t>(at + 2), data.read<int16_t>(at + 4)};
      auto const count{data.read<int16_t>(at + 6)};
      data.require(count >= 0, "negative mesh face count");
      claim(at + 8, static_cast<size_t>(count) * 2);
      for(size_t i{0}; i < static_cast<size_t>(count); ++i) {
        auto const index{data.read<uint16_t>(at + 8 + i * 2)};
        data.require(index < node.vertices.size(), "mesh vertex index outside table");
        face.indices.push_back(index);
      }
      if(alternate && face.indices.size() > 3) {
        face.triangle_indices = triangulate_terrain_face(node.vertices, face.indices);
      }
      node.faces.push_back(std::move(face));
    }
    for(size_t i{0}; i < covered.size(); ++i) {
      if(covered[i] == 0) {
        data.require(i == covered.size() - 2 && covered.back() == 0, "unaccounted mesh bytes");
        node.trailing_word = data.read<uint16_t>(i);
        break;
      }
    }
    payload.take(payload.remaining());
    break;
  }
  default:
    throw format_error{"unsupported terrain node kind " + std::to_string(node.kind)};
  }
  payload.done();
  return node;
}

} // anonymous namespace

terrain_tile decode_terrain(std::span<uint8_t const> const data, std::string const &name, bool const alternate) {
  binary_view const file{data, name};
  binary_reader reader{file};
  terrain_tile tile;
  tile.flags = reader.read<uint16_t>();
  size_t const stem_length{std::filesystem::path{name}.stem().string().size()};
  file.require(stem_length == 6 || stem_length == 7, "invalid map filename");
  tile.detailed = stem_length == 7;
  if(!tile.detailed && (tile.flags & 1)) {
    for(size_t i{0}; i < 273; ++i) {
      tile.height_bounds.push_back(reader.read<int16_t>());
    }
  }
  tile.geometry = read_node(reader, 0, alternate);
  if(tile.detailed) {
    for(auto &cell : tile.cells) {
      cell.geometry = read_node(reader, 0, alternate);
      cell.placements = read_node(reader, 0, alternate);
    }
  }
  reader.done();
  return tile;
}

std::string cell_filename(int32_t const east, int32_t const north, int const level) {
  std::array<char, 16> name;
  if(level != 0) {
    std::snprintf(name.data(), name.size(), "%03x%03x%x.map", (static_cast<unsigned>(east) & 65535) >> 4, (static_cast<unsigned>(north) & 65535) >> 4, ((static_cast<unsigned>(east) & 12) >> 2) | (static_cast<unsigned>(north) & 12));
  } else {
    std::snprintf(name.data(), name.size(), "%03x%03x.map", (static_cast<unsigned>(east) & 65535) >> 4, (static_cast<unsigned>(north) & 65535) >> 4);
  }
  return name.data();
}

std::array<int32_t, 2> cell_origin(int32_t const east, int32_t const north, int const level) {
  int32_t const mask{level == 0 ? 0xfff0 : level == 2 ? 0xfffc : 0xffff};
  int32_t const half{level == 0 ? 0x100000 : level == 2 ? 0x40000 : 0x10000};
  return {narrow32(int64_t{narrow16(east & mask)} * 0x20000 + half), narrow32(int64_t{narrow16(north & mask)} * 0x20000 + half)};
}

} // namespace flanker
