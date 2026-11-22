#include "terrain_queries.h"
#include <algorithm>
#include <cstdlib>
#include "math/attitude.h"

namespace flanker::flight {
namespace {

bool inside(terrain_node const &mesh, terrain_face const &face, int16_t const east, int16_t const north) {
  auto previous{mesh.vertices.at(face.indices.back())};
  for(auto const index : face.indices) {
    auto const current{mesh.vertices.at(index)};
    int32_t const cross{narrow32(int64_t{previous[1] - current[1]} * (east - previous[0]) + int64_t{current[0] - previous[0]} * (north - previous[1]))};
    if(cross < 0) {
      return false;
    }
    /// The original accepts an exact edge immediately, before testing remaining edges.
    if(cross == 0) {
      return true;
    }
    previous = current;
  }
  return true;
}

int16_t bounds_segment(std::array<int16_t, 6> const &bounds, vector3s const &start, vector3s const &end) {
  std::array<uint8_t, 2> codes{};
  for(size_t j{0}; j < 2; ++j) {
    auto const &point{j == 0 ? start : end};
    for(size_t i{0}; i < 3; ++i) {
      if(point[i] > bounds[3 + i]) {
        codes[j] |= 2 << (2 * i);
      } else if(point[i] < bounds[i]) {
        codes[j] |= 1 << (2 * i);
      }
    }
  }
  auto const source{codes[0]};
  auto dest{codes[1]};
  if(source & dest) {
    return -1;
  }
  if(!source) {
    return 0;
  }
  int16_t best{0};
  vector3s delta;
  for(size_t i{0}; i < 3; ++i) {
    delta[i] = narrow16(end[i] - start[i]);
  }
  for(size_t i{0}; i < 3; ++i) {
    if(source & (3 << (2 * i))) {
      int16_t const plane{bounds[(source & (1 << (2 * i)) ? 0 : 3) + i]};
      int16_t const fraction{narrow16(divide(int32_t{narrow16(plane - start[i])} * 16384, delta[i]))};
      if(fraction > best) {
        best = fraction;
        dest = static_cast<uint8_t>(255 ^ (1 << (2 * i)));
      }
    }
  }
  for(size_t i{0}; i < 3; ++i) {
    if(dest & (1 << (2 * i))) {
      int16_t const value{narrow16(start[i] + (delta[i] * best >> 14))};
      if(value < bounds[i] || bounds[3 + i] < value) {
        return -1;
      }
    }
  }
  return best;
}

} // anonymous namespace

terrain_queries::terrain_queries(std::map<std::string, terrain_tile> const &tiles) : tiles{tiles} {
}

std::optional<int16_t> terrain_queries::mesh_height(terrain_node const &mesh, int16_t const east, int16_t const north) {
  auto const &bounds{mesh.bounds};
  if(east < bounds[0] || east > bounds[3] || north < bounds[1] || north > bounds[4]) {
    return {};
  }
  int32_t rejected{-1};
  for(size_t i{mesh.face_counts[1]}; i < mesh.faces.size(); ++i) {
    auto const &face{mesh.faces[i]};
    auto const first{face.indices.at(0)};
    if(first == rejected) {
      continue;
    }
    auto const vertex{mesh.vertices.at(first)};
    int32_t a{std::abs(int{narrow16(vertex[0] - east)})};
    int32_t b{std::abs(int{narrow16(vertex[1] - north)})};
    if(a > b) {
      std::swap(a, b);
    }
    if(b + a / 3 > mesh.edge_radius) {
      rejected = first;
      continue;
    }
    if(inside(mesh, face, east, north)) {
      auto const &normal{face.normal};
      int32_t const slope{narrow32(int64_t{vertex[1] - north} * normal[1] + int64_t{vertex[0] - east} * normal[0])};
      return narrow16(vertex[2] + divide(slope, normal[2]));
    }
  }
  return {};
}

int32_t terrain_queries::height_bound(vector3i const &position, bool const individual_cell) const {
  int32_t const east{position[2] >> 17};
  int32_t const north{position[0] >> 17};
  auto const coarse{tiles.find(cell_filename(east, north, 0))};
  if(coarse == tiles.end() || coarse->second.height_bounds.empty()) {
    return 0;
  }
  size_t const index{static_cast<size_t>(individual_cell ? 17 + ((north & 15) << 4) + (east & 15) : 1 + ((east & 12) >> 2) + (north & 12))};
  return std::clamp(int{coarse->second.height_bounds.at(index)}, 0, 2000) * 32;
}

int32_t terrain_queries::maximum_along_segment(vector3i const &start, vector3i const &end) const {
  std::array<int32_t, 2> const a{start[2], start[0]};
  std::array<int32_t, 2> const b{end[2], end[0]};
  std::array<int32_t, 2> tile{(a[0] >> 17) & 65535, (a[1] >> 17) & 65535};
  std::array<int32_t, 2> last{(b[0] >> 17) & 65535, (b[1] >> 17) & 65535};
  std::array<int32_t, 2> const direction{b[0] < a[0] ? -1 : 1, b[1] < a[1] ? -1 : 1};
  auto boundary{cell_origin(tile[0], tile[1], 4)};
  std::array<int32_t, 2> delta;
  for(size_t i{0}; i < 2; ++i) {
    boundary[i] = narrow32(int64_t{boundary[i]} + direction[i] * 65536);
    delta[i] = narrow32(int64_t{b[i]} - a[i]);
  }
  int32_t highest{0};
  for(size_t step{0}; step < 131072; ++step) {
    auto const coarse{tiles.find(cell_filename(tile[0], tile[1], 0))};
    if(coarse != tiles.end() && !coarse->second.height_bounds.empty()) {
      size_t const index{static_cast<size_t>(17 + ((tile[1] & 15) << 4) + (tile[0] & 15))};
      highest = std::max(highest, int32_t{coarse->second.height_bounds.at(index)});
    }
    if(tile == last) {
      return highest * 32;
    }
    std::array<int16_t, 2> fractions;
    for(size_t i{0}; i < 2; ++i) {
      fractions[i] = tile[i] == last[i] ? 32767 : narrow16(divide(int64_t{narrow32(int64_t{boundary[i]} - a[i])} * 16384, delta[i]));
    }
    size_t const axis{fractions[0] < fractions[1] ? 0U : 1U};
    tile[axis] = (tile[axis] + direction[axis]) & 65535;
    boundary[axis] = narrow32(int64_t{boundary[axis]} + direction[axis] * 131072);
  }
  throw format_error{"terrain maximum crosses the complete coordinate range"};
}

int32_t terrain_queries::height(vector3i const &position) const {
  int32_t const east{position[2] >> 17};
  int32_t const north{position[0] >> 17};
  auto const coarse{tiles.find(cell_filename(east, north, 0))};
  if(coarse == tiles.end() || coarse->second.height_bounds.empty()) {
    return 0;
  }
  size_t const index{static_cast<size_t>(17 + ((north & 15) << 4) + (east & 15))};
  if(coarse->second.height_bounds.at(index) == 0) {
    return 0;
  }
  auto const tile{tiles.find(cell_filename(east, north, 2))};
  if(tile == tiles.end() || !tile->second.geometry) {
    return 0;
  }
  auto const origin{cell_origin(east, north)};
  int16_t const x{narrow16(narrow32(int64_t{position[2]} - origin[0]) >> 5)};
  int16_t const y{narrow16(narrow32(int64_t{position[0]} - origin[1]) >> 5)};
  for(auto const &node : tile->second.geometry->children) {
    if(node.kind == 0x2006) {
      if(auto const result{mesh_height(node, x, y)}) {
        return *result * 32;
      }
    }
  }
  return 0;
}

std::pair<int16_t, std::optional<vector3s>> terrain_queries::mesh_segment(terrain_node const &mesh, vector3s const &start, vector3s const &end, int16_t best) {
  int16_t const entry{bounds_segment(mesh.bounds, start, end)};
  if(entry < 0 || best < entry) {
    return {best, {}};
  }
  vector3s delta;
  for(size_t i{0}; i < 3; ++i) {
    delta[i] = narrow16(end[i] - start[i]);
  }
  auto const direction{normalise14(delta).first};
  int32_t last{-1};
  bool close{false};
  std::optional<vector3s> result;
  for(size_t i{mesh.face_counts[1]}; i < mesh.faces.size(); ++i) {
    auto const &face{mesh.faces[i]};
    auto const first{face.indices.at(0)};
    auto const &vertex{mesh.vertices.at(first)};
    vector3s offset;
    if(first != last) {
      last = first;
      for(size_t j{0}; j < 3; ++j) {
        offset[j] = narrow16(vertex[j] - start[j]);
      }
      auto const perpendicular{cross14(offset, direction)};
      close = approximate_distance({perpendicular[0], perpendicular[1], perpendicular[2]}) <= mesh.edge_radius;
    }
    if(!close) {
      continue;
    }
    for(size_t j{0}; j < 3; ++j) {
      offset[j] = narrow16(start[j] - vertex[j]);
    }
    int16_t const side{narrow16(dot14(offset, face.normal))};
    if(side < 0) {
      continue;
    }
    int16_t const approach{narrow16(-narrow16(dot14(delta, face.normal)))};
    if(side >= approach) {
      continue;
    }
    int16_t const fraction{narrow16(divide(side * 16384, approach))};
    if(fraction > best) {
      continue;
    }
    vector3s point;
    for(size_t j{0}; j < 3; ++j) {
      point[j] = narrow16(start[j] + (delta[j] * fraction >> 14));
    }
    if(inside(mesh, face, point[0], point[1])) {
      best = fraction;
      result = point;
    }
  }
  return {best, result};
}

std::optional<vector3i> terrain_queries::tile_segment(int32_t const east, int32_t const north, vector3i const &start, vector3i const &end) const {
  auto const coarse{tiles.find(cell_filename(east, north, 0))};
  if(coarse == tiles.end() || coarse->second.height_bounds.empty()) {
    return {};
  }
  int32_t const ceiling{coarse->second.height_bounds.at(static_cast<size_t>(1 + ((east & 12) >> 2) + (north & 12))) * 32};
  if(ceiling < start[2] && ceiling < end[2]) {
    return {};
  }
  auto const tile{tiles.find(cell_filename(east, north, 2))};
  if(tile == tiles.end() || !tile->second.geometry) {
    return {};
  }
  auto const origin{cell_origin(east, north)};
  vector3s a;
  vector3s b;
  for(size_t i{0}; i < 2; ++i) {
    a[i] = narrow16(narrow32(int64_t{start[i]} - origin[i]) >> 5);
    b[i] = narrow16(narrow32(int64_t{end[i]} - origin[i]) >> 5);
  }
  a[2] = narrow16(start[2] >> 5);
  b[2] = narrow16(end[2] >> 5);
  int16_t best{32767};
  std::optional<vector3s> position;
  for(auto const &node : tile->second.geometry->children) {
    if(node.kind != 0x2006) {
      continue;
    }
    auto const [candidate, point]{mesh_segment(node, a, b, best)};
    if(point) {
      position = point;
    }
    if(candidate >= 0 && candidate < best) {
      best = candidate;
    }
  }
  if(best > 16384 || !position) {
    return {};
  }
  return vector3i{narrow32(int64_t{(*position)[1]} * 32 + origin[1]), (*position)[2] * 32, narrow32(int64_t{(*position)[0]} * 32 + origin[0])};
}

std::optional<vector3i> terrain_queries::trace_meshes(vector3i const &start, vector3i const &end) const {
  vector3i const a{start[2], start[0], start[1]};
  vector3i const b{end[2], end[0], end[1]};
  std::array<int32_t, 2> tile{(a[0] >> 17) & 0xfffc, (a[1] >> 17) & 0xfffc};
  std::array<int32_t, 2> last{(b[0] >> 17) & 0xfffc, (b[1] >> 17) & 0xfffc};
  std::array<int32_t, 2> direction{b[0] < a[0] ? -1 : 1, b[1] < a[1] ? -1 : 1};
  auto boundary{cell_origin(tile[0], tile[1])};
  for(size_t i{0}; i < 2; ++i) {
    boundary[i] = narrow32(int64_t{boundary[i]} + direction[i] * 0x40000);
  }
  vector3i point{a};
  vector3i delta;
  for(size_t i{0}; i < 3; ++i) {
    delta[i] = narrow32(int64_t{b[i]} - a[i]);
  }
  for(size_t step{0}; step < 65536; ++step) {
    if(tile == last) {
      return tile_segment(tile[0], tile[1], point, b);
    }
    std::array<int16_t, 2> fractions;
    for(size_t i{0}; i < 2; ++i) {
      fractions[i] = tile[i] == last[i] ? 32767 : narrow16(divide(int64_t{narrow32(int64_t{boundary[i]} - a[i])} * 16384, delta[i]));
    }
    size_t const axis{fractions[0] < fractions[1] ? 0U : 1U};
    int32_t const amount{narrow32(int64_t{boundary[axis]} - a[axis])};
    vector3i following;
    for(size_t i{0}; i < 3; ++i) {
      following[i] = narrow32(int64_t{a[i]} + divide(int64_t{amount} * delta[i], delta[axis]));
    }
    following[axis] = boundary[axis];
    if(auto const hit{tile_segment(tile[0], tile[1], point, following)}) {
      return hit;
    }
    tile[axis] = (tile[axis] + direction[axis] * 4) & 65535;
    boundary[axis] = narrow32(int64_t{boundary[axis]} + direction[axis] * 0x80000);
    point = following;
  }
  throw format_error{"terrain segment crosses the complete coordinate range"};
}

bool terrain_queries::visible(vector3i const &start, vector3i const &end) const {
  return !trace_meshes(start, end);
}

terrain_contact terrain_queries::segment(vector3i const &start, vector3i const &end) const {
  if(start[1] < 1) {
    return {0, vector3i{start[0], 0, start[2]}};
  }
  auto point{trace_meshes(start, end)};
  int16_t fraction;
  if(point) {
    vector3i delta;
    vector3i travelled;
    for(size_t i{0}; i < 3; ++i) {
      delta[i] = narrow32(int64_t{end[i]} - start[i]);
      travelled[i] = narrow32(int64_t{start[i]} - (*point)[i]);
    }
    fraction = narrow16(divide(int64_t{approximate_distance(travelled)} * 16384, approximate_distance(delta)));
  } else if(end[1] < 0) {
    int32_t const denominator{narrow32(int64_t{start[1]} - end[1])};
    vector3i result{};
    for(size_t i : {0U, 2U}) {
      result[i] = narrow32(int64_t{start[i]} + divide(int64_t{start[1]} * narrow32(int64_t{end[i]} - start[i]), denominator));
    }
    point = result;
    fraction = narrow16(divide(int64_t{start[1]} * 16384, denominator));
  } else {
    return {};
  }
  return {fraction, fraction >= 0 ? point : std::nullopt};
}

} // namespace flanker::flight
