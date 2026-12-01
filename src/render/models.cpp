#include "models.h"
#include <algorithm>
#include <format>
#include <numeric>
#include <stdexcept>
#include <utility>
#include "math/attitude.h"
#include "render/clip.h"
#include "simulation/detail/presentation.h"

namespace flanker {
namespace {

struct parameter_error : format_error {
  using format_error::format_error;
};

// Random SSH transforms choose one target per 16 Hz mission tick. The key
// identifies the object, attachment path and instruction across every view.
int animated_random(uint32_t key, uint32_t substep, uint16_t limit, bool rotation) {
  auto const sample{[=](uint32_t tick) {
    uint32_t bits{key + tick * 0x9e3779b9U};
    // MurmurHash3's 32-bit finalizer decorrelates neighbouring ticks and joints.
    bits = (bits ^ (bits >> 16)) * 0x85ebca6bU;
    bits = (bits ^ (bits >> 13)) * 0xc2b2ae35U;
    return static_cast<int>((uint64_t{bits ^ (bits >> 16)} * limit) >> 32);
  }};
  uint32_t const tick{substep / 8};
  int const start{sample(tick)};
  int delta{sample(tick + 1) - start};
  if(rotation && limit == 16384) delta = ((delta + 8192) & 16383) - 8192;
  return start + delta * static_cast<int>(substep % 8) / 8;
}

int16_t parameter(std::span<int16_t const> const values, size_t const index) {
  if(index >= values.size()) {
    throw parameter_error{std::format("read parameter {} from a window of {} words", index, values.size())};
  }
  return values[index];
}

std::optional<int32_t> curve_value(shape_curve const &curve, std::span<int16_t const> const parameters, std::span<int16_t const> const globals) {
  auto const value{parameter((curve.parameter & 0x8000) ? globals : parameters, curve.parameter & 63)};
  auto const &pairs{curve.points};
  if(pairs.size() == 1) {
    return divide(narrow32(int64_t{value} * pairs[0][1]), pairs[0][0]);
  }
  if(pairs.empty() || value < pairs.front()[0] || value > pairs.back()[0]) {
    return std::nullopt;
  }
  for(auto const &pair : pairs) {
    if(pair[0] == value) {
      return pair[1];
    }
  }
  for(size_t i{1}; i < pairs.size(); ++i) {
    auto const &a{pairs[i - 1]};
    auto const &b{pairs[i]};
    if(a[0] < value && value < b[0]) {
      return a[1] + divide(narrow32(int64_t{value - a[0]} * (b[1] - a[1])), b[0] - a[0]);
    }
  }
  return std::nullopt;
}

std::vector<point2s> coordinates(shape_surface const &surface, std::span<clip_point const> const projected, bool const fast, point2s const centre, bool const omit_sentinel = false) {
  std::vector<clip_point> points;
  points.reserve(surface.indices.size());
  for(auto const index : std::span{surface.indices}.first(surface.indices.size() - (omit_sentinel ? 1 : 0))) {
    if(index >= projected.size()) {
      throw format_error{"surface references a vertex outside the selected LOD"};
    }
    points.push_back(projected[index]);
  }
  if(fast && points.size() > 1) {
    std::vector<point2s> result;
    result.reserve(points.size());
    for(auto const &p : points) {
      result.push_back({narrow16(p[0]), narrow16(p[1])});
    }
    return result;
  }
  return clip_project(points, centre, surface.kind != 0);
}

} // anonymous namespace

model_renderer::model_renderer(game_data const &data, view_context view)
  : view{std::move(view)},
    data{data},
    colours{data.image} {
}

void model_renderer::draw_preview(std::string const &name, model_transform const &transform, uint32_t const tick) {
  simulation::detail::animate_parameters(globals, tick);
  std::vector<int16_t> parameters;
  if(name == "tu95" || name == "tu95c" || name == "tu142") {
    // Use the moving propeller rows in the inspector. Flight supplies its own aircraft state.
    parameters = data.models.at(name).nodes.at(0).parameters;
    parameters.at(0) |= 16;
  }
  draw(name, transform, parameters, 0, true);
}

void model_renderer::reset() {
  commands.clear();
  flags = 0;
  background = 0;
  random = random_sequence{1};
}

uint16_t model_renderer::resolve(uint16_t const material, std::span<int16_t const> const parameters) const {
  if(material & 0x8000) {
    return static_cast<uint16_t>(parameter((material & 0x4000) ? std::span<int16_t const>{globals} : parameters, material & 0x3fff));
  }
  return material;
}

void model_renderer::command(drawing_kind const kind, std::vector<point2s> points, uint8_t const colour, uint8_t const mode, uint32_t const pattern_address, bool const closed) {
  draw_command item;
  item.kind = kind;
  item.points = std::move(points);
  item.colour = colour;
  item.mode = mode;
  item.background = background;
  item.closed = closed;
  if(pattern_address != 0) {
    auto const pattern{data.image.read(pattern_address, kind == drawing_kind::sprite ? 16 : 8)};
    std::copy(pattern.begin(), pattern.end(), item.pattern.begin());
  }
  commands.push_back(std::move(item));
}

void model_renderer::child(std::string const &name, model_transform const &transform, std::span<int16_t const> parameters, shape_node const &node, size_t const surface_index, size_t const depth, uint32_t const instance) {
  auto const &surface{node.surfaces[surface_index]};
  uint32_t const path{instance * 16777619U ^ static_cast<uint32_t>(surface_index + 1)};
  if(surface.reference == 0) {
    return;
  }
  auto const saved{flags};
  auto transformed{transform};
  auto const condition{surface.condition};
  if(condition != 0) {
    int32_t value{parameter((condition & 0x8000) ? std::span<int16_t const>{globals} : parameters, (condition & 0x70) >> 4)};
    if(!(condition & 0x80)) {
      value = ~value;
    }
    unsigned const bit{static_cast<unsigned>((condition & 15) - 1) & 31};
    if(static_cast<uint32_t>(value) & (1U << bit)) {
      flags = saved & ~3;
      return;
    }
  }
  vector3i offset;
  for(size_t i{0}; i < 3; ++i) {
    offset[i] = shift_left(surface.translation[i], static_cast<unsigned>(node.coordinate_shift));
  }
  translate(transformed.basis, transformed.position, offset);
  int32_t value{0};
  for(size_t index{0}; index < surface.commands.size(); ++index) {
    auto const &command{surface.commands[index]};
    uint16_t const argument{command.argument};
    unsigned const op{command.word & 31U};
    switch(command.word & 0x700) {
    case 0:
      value = argument;
      break;
    case 0x100:
      value = parameter((argument & 0x8000) ? std::span<int16_t const>{globals} : parameters, argument & 63);
      break;
    case 0x200:
      {
      auto const resolved{curve_value(*command.curve, parameters, globals)};
      if(!resolved) {
        flags = saved & ~3;
        return;
      }
      value = *resolved;
      break;
    }
    case 0x300:
      if(animation_substep) {
        value = animated_random(path * 16777619U ^ static_cast<uint32_t>(index), *animation_substep, argument, op == 10 || op == 18 || op == 26);
      } else {
        value = random.next(argument);
      }
      break;
    case 0x400:
      if((argument & 63U) > parameters.size()) {
        throw parameter_error{std::format("surface {} advances the parameter window by {} words with {} remaining",
          surface_index, argument & 63U, parameters.size())};
      }
      parameters = parameters.subspan(argument & 63);
      break;
    default:
      break;
    }
    if(command.word & 0x8000) {
      value = narrow32(-int64_t{value});
    }
    switch(op) {
    case 10:
    case 18:
    case 26:
      rotate(transformed.basis, (op - 10) / 8, value, data.trigonometry);
      break;
    case 11:
    case 19:
    case 27:
      rotate(transformed.basis, (op - 11) / 8, 4096, data.trigonometry);
      break;
    case 12:
    case 20:
    case 28:
      rotate(transformed.basis, (op - 12) / 8, -4096, data.trigonometry);
      break;
    case 9:
    case 17:
    case 25:
      {
      vector3i delta{};
      delta[(op - 9) / 8] = shift_left(value, static_cast<unsigned>(node.coordinate_shift));
      translate(transformed.basis, transformed.position, delta);
      break;
    }
    case 5:
    case 13:
    case 21:
    case 29:
      for(size_t axis{0}; axis < 3; ++axis) {
        if(op == 5 || axis == (op - 13) / 8) {
          for(auto &component : transformed.basis[axis]) {
            component = narrow16(narrow32(int64_t{component} * value) >> 14);
          }
        }
      }
      break;
    case 0:
    case 6:
      break;
    default:
      flags = saved & ~3;
      return;
    }
    unsigned mirror{(command.word >> 5) & 7U};
    if(op == 6 && !(flags & 16)) {
      mirror = 0;
    }
    for(size_t axis{0}; axis < 3; ++axis) {
      if(mirror & (1U << axis)) {
        flags ^= 16;
        for(auto &component : transformed.basis[axis]) {
          component = narrow16(-component);
        }
      }
    }
  }
  if(surface.kind == 16) {
    draw(name, transformed, parameters, surface.reference - 4, false, depth + 1, path);
  } else {
    auto const reference{surface.kind == 17 ? surface.reference : static_cast<uint16_t>(parameter(parameters, surface.reference & 255))};
    if(reference > 0 && reference < 363 && data.registry.contains(reference)) {
      draw(data.registry.at(reference), transformed, surface.kind == 17 ? parameters : std::span<int16_t const>{}, 0, true, depth + 1, path);
    }
  }
  flags = saved & ~3;
}

void model_renderer::shadow(std::string const &name, model_transform const &transform, std::span<int16_t const> const parameters, shape_node const &node, size_t const depth, uint32_t const instance) {
  auto const saved{flags};
  auto const &shadow{*node.shadow};
  model_transform projected_context;
  for(size_t column{0}; column < 3; ++column) {
    for(size_t i{0}; i < 3; ++i) {
      int64_t sum{0};
      for(size_t j{0}; j < 3; ++j) {
        sum += int32_t{view.shadow_basis[j][i]} * transform.basis[column][j];
      }
      projected_context.basis[column][i] = narrow16(narrow32(sum) >> 14);
    }
  }
  for(size_t i{0}; i < 3; ++i) {
    int64_t sum{0};
    for(size_t j{0}; j < 3; ++j) {
      sum += int64_t{view.shadow_basis[j][i]} * transform.position[j];
    }
    projected_context.position[i] = narrow32((sum >> 14) + view.shadow_position[i]);
  }
  projected_context.projection_mode = -1;
  auto prepared{prepare(projected_context, view, node.coordinate_shift)};
  auto const projected{project_vertices(prepared, std::span{node.vertices}.first(std::min(size_t{shadow.vertices}, node.vertices.size())))};
  for(auto const index : shadow.surfaces) {
    auto const &surface{node.surfaces.at(index)};
    if(surface.kind == 2 || surface.kind == 3 || surface.kind == 4) {
      auto xy{coordinates(surface, projected, false, view.centre)};
      if(!xy.empty()) {
        command(drawing_kind::fill, std::move(xy), colours.base, view.smooth ? 6 : 2, 0x465ee8);
        commands.back().shadow = shadow_layer::shadow;
      }
    } else if(surface.kind >= 16 && surface.kind <= 18) {
      flags |= 2;
      child(name, projected_context, parameters, node, index, depth, instance);
      flags = saved;
    }
  }
}

void model_renderer::draw(std::string const &name, model_transform transform, std::span<int16_t const> parameters, size_t const node_offset, bool const force, size_t const depth, uint32_t const instance) try {
  if(depth > 48) {
    throw format_error{"shape reference recursion"};
  }
  auto const &node{data.models.at(name).nodes.at(node_offset)};
  auto const saved{flags};
  std::array<int16_t, 256> local_parameters;
  if(depth == 0 || parameters.data() == nullptr) {
    // A fresh pose can be shorter than its model's animation inputs. For example,
    // bpk supplies 55 words and reads angles 58 and 59. Unwritten inputs are neutral.
    if(parameters.empty()) {
      parameters = node.parameters;
    }
    if(parameters.size() < local_parameters.size()) {
      auto const end{std::ranges::copy(parameters, local_parameters.begin()).out};
      std::fill(end, local_parameters.end(), int16_t{0});
      parameters = local_parameters;
    }
  }
  if(flags == 1) {
    light_distance = node.radius >> 1;
  }
  if(node.shadow && (flags & 3) && view.shadows) {
    if(distance_key <= node.shadow->threshold) {
      shadow(name, transform, parameters, node, depth, instance);
    }
    if(flags & 2) {
      return;
    }
  }
  auto prepared{prepare(transform, view, node.coordinate_shift)};
  if(transform.projection_mode == 0) {
    auto const cutoff{narrow16(((node.radius >> 1) + node.radius) >> ((node.coordinate_shift + view.detail_shift) & 31))};
    if(static_cast<uint32_t>(cutoff) < static_cast<uint32_t>(model_distance(prepared, {0, 0, 0}, view.detail_shift))) {
      fast_projection(prepared, view);
    }
  }
  uint8_t detail_flags{6};
  size_t surface_count{node.surfaces.size()};
  size_t vertex_count{node.vertices.size()};
  if(!node.lod.empty()) {
    auto const lod_distance{screen_lod_distance(view, transform.position, distance_key)};
    shape_lod const *selected{nullptr};
    bool visible{force};
    for(auto const &level : node.lod) {
      visible = visible || distance_key < level.threshold;
      if(lod_distance < level.threshold) {
        selected = &level;
      }
    }
    if(selected == nullptr) {
      if(!visible) {
        return;
      }
      selected = &node.lod.front();
    }
    detail_flags = selected->flags;
    surface_count = selected->surfaces;
    vertex_count = selected->vertices;
  }
  if(vertex_count > node.vertices.size() || surface_count > node.surfaces.size()) {
    throw format_error{"LOD count exceeds model tables"};
  }
  auto const projected{project_vertices(prepared, std::span{node.vertices}.first(vertex_count))};
  std::vector<bool> ground(vertex_count, false);
  if(view.shadows) {
    double height{view.ground_plane[3]};
    std::array<double, 3> slope{};
    for(size_t j{0}; j < 3; ++j) {
      height += view.ground_plane[j] * transform.position[j];
      for(size_t k{0}; k < 3; ++k) {
        slope[k] += view.ground_plane[j] * transform.basis[k][j] / 16384;
      }
    }
    for(size_t i{0}; i < vertex_count; ++i) {
      double h{height};
      for(size_t j{0}; j < 3; ++j) {
        h += slope[j] * node.vertices[i][j] * double(uint32_t{1} << (node.coordinate_shift & 31));
      }
      ground[i] = std::abs(h) <= 8;                                            // A quarter metre allows authored decals and transform rounding.
    }
  }
  std::vector<uint16_t> sequential(surface_count);
  std::iota(sequential.begin(), sequential.end(), uint16_t{0});
  std::span<uint16_t const> order{sequential};
  if(!node.ordering.empty()) {
    int16_t best{0};
    order = {};
    for(auto const &entry : node.ordering) {
      int64_t sum{0};
      for(size_t i{0}; i < 3; ++i) {
        sum += int32_t{prepared.to_camera[i]} * entry.normal[i];
      }
      int16_t const score{narrow16(narrow32(sum) >> 14)};
      if(score > best) {
        best = score;
        order = entry.surfaces;
      }
    }
    if(order.empty()) {
      return;
    }
  }
  flags &= ~1;
  std::array<uint8_t, 256> shade_buffer{};
  std::array<bool, 256> shade_written{};
  for(auto const index : order) {
    if(index >= surface_count) {
      continue;
    }
    auto const &surface{node.surfaces[index]};
    if(surface.kind >= 16 && surface.kind <= 18) {
      child(name, transform, parameters, node, index, depth, instance);
      continue;
    }
    auto const first_command{commands.size()};
    if(surface.kind == 0 || surface.kind == 1) {
      if(!(detail_flags & 2)) {
        continue;
      }
      auto xy{coordinates(surface, projected, prepared.fast, view.centre)};
      if(!xy.empty()) {
        command(drawing_kind::line, std::move(xy), colours.flat(resolve(surface.colour, parameters), view.ambient), 0, 0, surface.kind == 1);
      }
    } else if(surface.kind == 2 || surface.kind == 4) {
      if(surface.kind == 4 && !(detail_flags & 1)) {
        continue;
      }
      if(surface.indices.empty() || (view.smooth && surface.indices.size() < 3)) {
        continue;
      }
      auto const sign{narrow16(facing(prepared, node.vertices.at(surface.indices.front()), surface.normal))};
      auto material{sign < 0 ? surface.back_colour : surface.colour};
      if(material == 65535) {
        continue;
      }
      material = resolve(material, parameters);
      uint8_t colour{0};
      if((material & 0x4000) && (detail_flags & 4)) {
        auto normal{surface.normal};
        if(sign < 0) {
          for(auto &value : normal) {
            value = narrow16(-value);
          }
        }
        colour = colours.normal(material, view, transform.basis, normal);
      } else {
        colour = colours.flat(material, view.ambient);
      }
      bool const vertex_shading{view.smooth && surface.vertex_normals};
      auto xy{coordinates(surface, projected, prepared.fast, view.centre, vertex_shading)};
      if(!xy.empty()) {
        bool varied{false};
        if(vertex_shading && (material & 0x4000) && (detail_flags & 4)) {
          auto const count{surface.indices.size() - 1};
          if(count > shade_buffer.size() || xy.size() > shade_buffer.size()) {
            throw format_error{"excessive vertex shade count"};
          }
          for(size_t i{0}; i < count; ++i) {
            auto normal{normalise14(node.vertices.at(static_cast<size_t>(surface.indices[i]) + 1)).first};
            if(sign < 0) {
              for(auto &v : normal) {
                v = narrow16(-v);
              }
            }
            colour = colours.normal(material, view, transform.basis, normal);
            shade_buffer[i] = colour;
            shade_written[i] = true;
            varied |= colour != shade_buffer[0];
          }
        }
        command(drawing_kind::fill, std::move(xy), colour, varied ? 6 : 0);
        if(varied) {
          auto &out{commands.back().shades};
          out.resize(commands.back().points.size());
          // The native clipped shape reuses authored shades and can read beyond
          // them. Retain previously assigned slots; define unwritten ones using
          // the final authored colour instead of uninitialised stack memory.
          for(size_t i{0}; i < out.size(); ++i) {
            out[i] = shade_written[i] ? shade_buffer[i] : colour;
          }
        }
      }
    } else if(surface.kind == 3) {
      auto const xy{coordinates(surface, projected, prepared.fast, view.centre)};
      if(xy.empty()) {
        continue;
      }
      auto const material{resolve(surface.colour, parameters)};
      bool const mesh{material != 65535 && surface.pattern_colour == 65535 && surface.edge_colour != 65535};
      if(material != 65535) {
        auto const colour{colours.flat(material, view.ambient)};
        uint8_t mode{0};
        if(surface.pattern_colour == 65535) {
          mode = 2;
        } else {
          auto const back{resolve(surface.pattern_colour, parameters)};
          if(back != material) {
            mode = 1;
            background = colours.flat(back, view.ambient);
          }
        }
        command(drawing_kind::fill, xy, colour, mode, 0x465ea8 + uint32_t{surface.pattern} * 8);
        commands.back().mesh = mesh;
      }
      if(surface.edge_colour != 65535 && (detail_flags & 2)) {
        command(drawing_kind::line, xy, colours.flat(resolve(surface.edge_colour, parameters), view.ambient), 0, 0, true);
        commands.back().mesh = mesh;
      }
    } else if(surface.kind == 6 && (globals[0] & 1)) {
      auto xy{coordinates(surface, projected, prepared.fast, view.centre)};
      if(xy.empty()) {
        continue;
      }
      auto const material{(surface.colour & 0x8000) ? resolve(surface.colour, parameters) : surface.colour | 16};
      auto const colour{colours.mapping[static_cast<size_t>(material & 31)]};
      if(light_distance < distance_key) {
        command(drawing_kind::point, std::move(xy), colour);
      } else {
        uint32_t const address{distance_key > (light_distance >> 1) ? 0x465828U : distance_key > (light_distance >> 2) ? 0x465848U : 0x465868U};
        command(drawing_kind::sprite, std::move(xy), colour, 0, address);
      }
    }
    if(view.shadows) {
      auto indices{std::span{surface.indices}};
      if(view.smooth && surface.vertex_normals && !indices.empty()) {
        indices = indices.first(indices.size() - 1);
      }
      bool const receiver{!indices.empty() && std::ranges::all_of(indices, [&](auto i){return i < ground.size() && ground[i];})};
      for(size_t i{first_command}; i < commands.size(); ++i) {
        commands[i].shadow = receiver ? shadow_layer::receiver : shadow_layer::occluder;
      }
    }
  }
  flags = saved;
} catch(parameter_error const &error) {
  auto const &node{data.models.at(name).nodes.at(node_offset)};
  throw format_error{std::format("{}.ssh, part '{}' at {:#x}: {}", name, node.name, node_offset, error.what())};
}

} // namespace flanker
