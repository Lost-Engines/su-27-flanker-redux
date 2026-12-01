#include "world.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <numeric>
#include <utility>
#include "vectorstorm/vector/vector3.h"
#include "render/clip.h"

namespace flanker {

vector3i transform_position(model_transform const &transform, vector3i const &position) {
  auto result{transform.position};
  translate(transform.basis, result, position);
  return result;
}

model_transform camera_transform(view_context &view, vector3i const position, basis3s const basis, vector3s const light) {
  view.camera_position = position;
  view.camera_basis = basis;
  model_transform result;
  for(size_t i{0}; i < 3; ++i) {
    int64_t translation{0};
    int64_t illumination{0};
    for(size_t j{0}; j < 3; ++j) {
      result.basis[j][i] = basis[i][j];
      translation += narrow32(int64_t{position[j]} * basis[i][j] >> 14);
      illumination += int32_t{basis[i][j]} * light[j];
    }
    result.position[i] = narrow32(-translation);
    view.light[i] = narrow16(narrow32(illumination) >> 14);
  }
  // Recover world height from camera coordinates without assuming the rounded
  // fixed-point camera basis is perfectly orthonormal.
  auto const as_double{[](auto const &v) {
    return vector3d{static_cast<double>(v[0]), static_cast<double>(v[1]), static_cast<double>(v[2])};
  }};
  auto const x{as_double(result.basis[0])};
  auto const y{as_double(result.basis[1])};
  auto const z{as_double(result.basis[2])};
  auto const normal{z.cross(x)};
  auto const up{normal / (normal.dot(y) / 16384)};
  view.ground_plane = {up.x, up.y, up.z, -up.dot(as_double(result.position))};
  view.shadows = (view.flags & 1) != 0;
  if(view.shadows) {
    basis3s const flatten{{{16384, 0, 0}, {narrow16(-divide(int32_t{light[0]} * 16384, std::max(int{light[1]}, 9502))), 0, narrow16(-divide(int32_t{light[2]} * 16384, std::max(int{light[1]}, 9502)))}, {0, 0, 16384}}};
    auto const compose{[](basis3s const &a, basis3s const &b){
      basis3s output;
      for(size_t column{0}; column < 3; ++column) {
        for(size_t i{0}; i < 3; ++i) {
          int64_t sum{0};
          for(size_t j{0}; j < 3; ++j) {
            sum += int32_t{a[j][i]} * b[column][j];
          }
          output[column][i] = narrow16(narrow32(sum) >> 14);
        }
      }
      return output;
    }};
    view.shadow_basis = compose(result.basis, compose(flatten, basis));
    auto flattened{vector3i{}};
    translate(flatten, flattened, position);
    view.shadow_position = transform_position(result, flattened);
  }
  result.projection_mode = 0;
  return result;
}

namespace {

std::pair<vector3s, int> classify_sphere(prepared_model const &model, view_context const &view, vector3s const &point, int32_t radius) {
  if(model.normal_shift != 0) {
    radius >>= model.normal_shift & 31;
  }
  vector3s p;
  for(size_t i{0}; i < 3; ++i) {
    int64_t sum{0};
    for(size_t j{0}; j < 3; ++j) {
      sum += int32_t{model.scaled[j][i]} * point[j];
    }
    p[i] = narrow16((narrow32(sum) >> 14) + model.position[i]);
  }
  int32_t const limit{narrow32(p[2] + radius)};
  int32_t const scaled{narrow32(int64_t{view.scales[2]} * radius)};
  if(narrow32(p[2] + limit) < 1 || limit <= p[1] || p[1] <= -limit || limit <= p[0] || p[0] <= -limit) {
    return {p, -1};
  }
  return {p, narrow32((scaled >> 16) + (scaled >> 14) + 1) < p[2] ? 0 : 31};
}

std::vector<point2s> projected_polygon(prepared_model context, view_context const &view, std::span<vector3s const> const points) {
  auto const projected{project_vertices(context, points)};
  if(context.fast) {
    std::vector<point2s> output;
    for(auto const &point : projected) {
      output.push_back({narrow16(point[0]), narrow16(point[1])});
    }
    return output;
  }
  int32_t common{255};
  for(auto const &point : projected) {
    common &= point[3];
  }
  return common != 0 ? std::vector<point2s>{} : clip_project(projected, view.centre, true);
}

class terrain_traversal {
public:
  using draw_function = std::function<void(terrain_node const &, prepared_model const &)>;

  terrain_traversal(game_data const &data, view_context const &view, model_transform const &base, std::array<uint16_t, 7> const &radii, draw_function draw, std::function<void(prepared_model const &)> ground, world_scene const *scene, bool const editor_map)
    : data{data},
      view{view},
      base{base},
      radii{radii},
      emit{std::move(draw)},
      ground{std::move(ground)},
      scene{scene},
      editor_map{editor_map} {
    for(size_t i{0}; i < 2; ++i) {
      // Side-plane support is r * hypot(1, tan(FOV/2)).
      // The original fixed 1.5r bound clips visible tiles at wide FOVs,
      // especially when a tile's centre lies behind a low camera.
      plane_extent[i] = std::max(1.5, std::hypot(1.0, double(view.scales[2]) / view.scales[i]));
    }
    model.basis = {base.basis[2], base.basis[0], base.basis[1]};
    model.projection_mode = 0;
    for(size_t i{0}; i < 3; ++i) {
      east_step[i] = narrow32(int64_t{base.basis[2][i]} * 0x200000 >> 14);
      north_step[i] = narrow32(int64_t{base.basis[0][i]} * 0x200000 >> 14);
      ground_offset[i] = narrow32(base.basis[1][i] * 512 >> 14);
    }
  }

  void run() {
    auto const &position{view.camera_position};
    int32_t const height{position[1]};
    auto const &centre{view.flags & 0x4000 ? view.terrain_focus : position};
    if(view.flags & 0x4000) {
      vector3i delta;
      for(size_t i{0}; i < 3; ++i) {
        delta[i] = narrow32(int64_t{centre[i]} - position[i]);
      }
      focus_distance = approximate_distance(delta) >> 8;
    }
    int const east{(centre[2] >> 17) & ~15};
    int const north{(centre[0] >> 17) & ~15};
    int count{0};
    if(view.flags & 0x8000) {
      if(height > 3200000) {
        count = 16;
      } else if(height > 1280000) {
        count = 8;
      } else if(height > 352000) {
        count = 4;
      } else if(height > 160000) {
        count = 3;
      } else if(height > 32000) {
        count = 2;
      } else {
        count = 1;
      }
      limits = {0xe947, 1500, 1500, 1500, 1500, 0, 0};
    } else if(view.flags & 0x4000) {
      count = height > 160000 ? 2 : 1;
      limits.fill(1500);
    } else {
      int32_t const scale{height >= 9600 ? 16384 : height > 3200 ? divide(int32_t{narrow16(height)} * 16384, 9600) : 5455};
      count = height > 352000 ? 4 : height > 160000 ? 3 : height > 32000 ? 2 : 1;
      limits = {0x57e4, scale * 3000 >> 14, scale * 3000 >> 14, scale * 1500 >> 14, scale * 1500 >> 14, 250, 250};
    }
    for(size_t i{0}; i < limits.size(); ++i) {
      // Levels 5 and 6 only subdivide for the close-up ground marks. Extending
      // those with scenery visibility packs thousands of dots near the horizon.
      double const distance_scale{i < 5 ? view.detail_distance : 1.0};
      limits[i] = static_cast<int32_t>(((limits[i] + (5816 >> i)) & 65535) * distance_scale);
    }
    int const range{16 * static_cast<int>(std::ceil(count * view.detail_distance))};
    // The mission editor has its own wider-range traversal (SU27.EXE
    // 0x44130b), rather than the flight renderer's distance limits.
    if(editor_map) {
      limits[0] = 65535;
      limits[1] = 2560;
    }
    // Walking only populated rows keeps long sightlines affordable, including
    // views which reach past the original sixteen-tile search radius.
    auto const &roots{data.terrain_roots};
    for(auto it{roots.lower_bound({north - range, east - range})}; it != roots.end() && it->first <= north + range; ++it) {
      auto const [row, column]{*it};
      if(column < east - range || column > east + range) {
        continue;
      }
      auto const origin{transform_position(base, {shift_left(row + 8, 17), 0, shift_left(column + 8, 17)})};
      visit(0, narrow16(column), narrow16(row), origin, 1, nullptr);
    }
  }

private:
  int sphere(vector3i const &p, int32_t const radius) const {
    if(p[2] + radius < 1) {
      return -1;
    }
    int64_t const depth{int64_t{view.scales[2]} * p[2]};
    int32_t const extent{(radius >> 1) + radius};
    for(size_t i{0}; i < 2; ++i) {
      auto const bound{plane_extent[i] == 1.5 ? extent : static_cast<int32_t>(std::ceil(radius * plane_extent[i]))};
      auto const limit{depth / view.scales[i] + bound};
      if(limit <= p[i] || p[i] <= -limit) {
        return -1;
      }
    }
    return extent - (radius >> 2) + 1 < p[2] ? 0 : 31;
  }

  int corner_code(vector3i const &p) const {
    vector3i q;
    for(size_t i{0}; i < 3; ++i) {
      q[i] = narrow32(int64_t{p[i]} * view.scales[i] >> 14);
    }
    return (q[2] < 1 ? 16 : 0) | (q[0] + q[2] < 0 ? 1 : 0) | (q[2] - q[0] < 0 ? 2 : 0) | (q[1] + q[2] < 0 ? 4 : 0) | (q[2] - q[1] < 0 ? 8 : 0);
  }

  terrain_tile const *query(int16_t const east, int16_t const north, int const level) const {
    auto const found{data.terrain.find(cell_filename(east, north, level))};
    return found == data.terrain.end() ? nullptr : &found->second;
  }

  void draw(std::optional<terrain_node> const &node, int16_t const shift, int const clipping) {
    if(!node) {
      return;
    }
    draw(&*node, shift, clipping);
  }

  void draw(terrain_node const *node, int16_t const shift, int const clipping) {
    if(!node) {
      return;
    }
    auto context{prepare(model, view, shift)};
    if(!clipping) {
      fast_projection(context, view);
    }
    if(!editor_map && shift == 7 && context.scaled_shift - context.coordinate_shift > 8) {
      return;
    }
    emit(*node, context);
  }

  void visit(size_t const level, int16_t east, int16_t north, vector3i const &position, int clipping, terrain_tile const *tile) {
    model.position = position;
    // 0x440bdb scales distant editor tiles before narrowing to 16 bits.
    // Redux flight views retain their wider coordinates for extended detail.
    int extra_shift{0};
    if(editor_map) {
      uint32_t magnitude{0};
      for(auto const v : position) {
        magnitude = std::max(magnitude, static_cast<uint32_t>(std::abs(int64_t{v})));
      }
      extra_shift = std::max(0, static_cast<int>(std::bit_width(magnitude)) - 23);
    }
    vector3i p;
    for(size_t i{0}; i < 3; ++i) {
      p[i] = position[i] >> (8 + extra_shift);
    }
    if(clipping != 0) {
      clipping = sphere(p, radii[level] >> extra_shift);
      if(clipping < 0) {
        return;
      }
      if(level > 2) {
        vector3i a;
        vector3i b;
        vector3i q;
        for(size_t i{0}; i < 3; ++i) {
          a[i] = east_step[i] >> (level + 8);
          b[i] = north_step[i] >> (level + 8);
          q[i] = (p[i] - a[i] - b[i]) >> 1;
        }
        int code{corner_code(q)};
        for(auto const &step : std::array<vector3i, 3>{b, a, {-b[0], -b[1], -b[2]}}) {
          for(size_t i{0}; i < 3; ++i) {
            q[i] += step[i];
          }
          code &= corner_code(q);
        }
        if(code != 0) {
          return;
        }
      }
    }
    int distance{approximate_distance({p[0], p[1], p[2] - focus_distance})};
    if(editor_map) {
      distance &= 65535;
      if(level < 5) {
        distance >>= 3;
      }
    }
    if(limits[level] < distance) {
      return;
    }
    if(level == 0) {
      if(auto const *coarse{query(east, north, 0)}) {
        for(size_t i{0}; i < 3; ++i) {
          model.position[i] = narrow32(int64_t{position[i]} - ground_offset[i]);
        }
        draw(coarse->geometry, 7, clipping);
        model.position = position;
      }
    } else if(level == 2) {
      tile = query(east, north, 2);
      if(!tile) {
        return;
      }
      for(size_t i{0}; i < 3; ++i) {
        model.position[i] = narrow32(int64_t{position[i]} - narrow16(ground_offset[i] >> 2));
      }
      draw(tile->geometry, 5, clipping);
      model.position = position;
    } else if(level == 4) {
      if(!tile) {
        return;
      }
      auto const &cell{tile->cells[static_cast<size_t>((north & 3) * 4 + (east & 3))]};
      draw(cell.geometry, 3, clipping);
      auto const replacement{scene ? scene->placements.find({static_cast<uint16_t>(east), static_cast<uint16_t>(north)}) : std::map<std::array<uint16_t, 2>, terrain_node>::const_iterator{}};
      if(scene && replacement != scene->placements.end()) {
        draw(&replacement->second, 3, clipping);
      } else {
        draw(cell.placements, 3, clipping);
      }
      if(!(view.flags & 0x200)) {
        return;
      }
    } else if(level == 6) {
      ground(prepare(model, view, 1));
      return;
    }
    size_t const next{level + 1};
    vector3i a;
    vector3i b;
    vector3i q;
    for(size_t i{0}; i < 3; ++i) {
      a[i] = east_step[i] >> next;
      b[i] = north_step[i] >> next;
      q[i] = narrow32(int64_t{position[i]} - ((a[i] + b[i]) >> 1));
    }
    int const step{16 >> next};
    visit(next, east, north, q, clipping, tile);
    for(size_t i{0}; i < 3; ++i) {
      q[i] = narrow32(int64_t{q[i]} + a[i]);
    }
    east = narrow16(east + step);
    visit(next, east, north, q, clipping, tile);
    for(size_t i{0}; i < 3; ++i) {
      q[i] = narrow32(int64_t{q[i]} + b[i]);
    }
    north = narrow16(north + step);
    visit(next, east, north, q, clipping, tile);
    for(size_t i{0}; i < 3; ++i) {
      q[i] = narrow32(int64_t{q[i]} - a[i]);
    }
    east = narrow16(east - step);
    visit(next, east, north, q, clipping, tile);
    model.position = position;
  }

  game_data const &data;
  view_context const &view;
  model_transform const &base;
  std::array<uint16_t, 7> const &radii;
  draw_function emit;
  std::function<void(prepared_model const &)> ground;
  world_scene const *scene;
  model_transform model;
  vector3i east_step{};
  vector3i north_step{};
  vector3i ground_offset{};
  std::array<int32_t, 7> limits{};
  std::array<double, 2> plane_extent{};
  int32_t focus_distance{0};
  bool editor_map;
};

indexed_image load_sun(game_data const &data) {
  if(!data.uses_dos_demo_assets()) {
    return remap_image(data.cockpit_resources.at("sun.img"), data.palette);
  }
  auto const &record{data.demo_cockpit_resources.at("sun.bin")};
  binary_view const bitmap{record, "DOS sun"};
  indexed_image result;
  result.width = bitmap.read<uint16_t>(0);
  result.height = bitmap.read<uint16_t>(2);
  result.origin_x = bitmap.read<int16_t>(4);
  result.origin_y = bitmap.read<int16_t>(6);
  framebuffer disc{result.width, result.height};
  disc.origin = {result.origin_x, result.origin_y};
  disc.coverage.resize(disc.pixels.size());
  disc.bitmap(record, {0, 0}, 14);
  result.pixels = std::move(disc.pixels);
  result.coverage = std::move(disc.coverage);
  return result;
}
} // anonymous namespace

world_renderer::world_renderer(game_data const &data)
  : clouds{data},
    data{data},
    sun_image{load_sun(data)} {
  material_selector(0x47bac8);
  auto const bytes{data.image.read(0x465750, 14)};
  binary_view const table{bytes};
  for(size_t i{0}; i < radii.size(); ++i) {
    radii[i] = table.read<uint16_t>(i * 2);
  }
}

indexed_image const &world_renderer::sun_sprite(view_context const &view) {
  // Keep the angular size of the native 640x480 sprite as resolution or FOV changes.
  double constexpr native_focal{321. * 12288. / 7094.};
  double const scale{double(view.centre[0]) * view.scales[0] / view.scales[2] / native_focal};
  auto const width{static_cast<uint16_t>(std::max(1L, std::lround(sun_image.width * scale)))};
  auto const height{static_cast<uint16_t>(std::max(1L, std::lround(sun_image.height * scale)))};
  if(width == sun_image.width && height == sun_image.height) {
    return sun_image;
  }
  if(width != scaled_sun.width || height != scaled_sun.height) {
    scaled_sun.width = width;
    scaled_sun.height = height;
    scaled_sun.origin_x = narrow16(std::lround(double(sun_image.origin_x) * width / sun_image.width));
    scaled_sun.origin_y = narrow16(std::lround(double(sun_image.origin_y) * height / sun_image.height));
    scaled_sun.pixels.resize(size_t{width} * height);
    scaled_sun.coverage.resize(scaled_sun.pixels.size());
    for(unsigned y{0}; y < height; ++y) {
      for(unsigned x{0}; x < width; ++x) {
        auto const from{(y * sun_image.height / height) * sun_image.width + x * sun_image.width / width};
        scaled_sun.pixels[y * width + x] = sun_image.pixels[from];
        scaled_sun.coverage[y * width + x] = sun_image.coverage[from];
      }
    }
  }
  return scaled_sun;
}

void world_renderer::material_selector(uint32_t const address) {
  if(address == selected_materials) {
    return;
  }
  auto const raw{data.image.read(address, 24)};
  binary_view const selector{raw};
  for(size_t i{0}; i < flat_styles.size(); ++i) {
    auto const bytes{data.image.read(selector.read<uint32_t>(4) + static_cast<uint32_t>(i) * 7, 7)};
    std::copy(bytes.begin(), bytes.end(), flat_styles[i].begin());
  }
  auto const mesh{selector.read<uint32_t>(20)};
  for(size_t i{0}; i < mesh_styles.size(); ++i) {
    mesh_styles[i].fill(0);
    if(mesh) {
      auto const bytes{data.image.read(mesh + static_cast<uint32_t>(i) * 4, 4)};
      std::copy(bytes.begin(), bytes.end(), mesh_styles[i].begin());
    }
  }
  materials palette{data.image};
  palette.remap(data.image, selector.read<uint32_t>(8), selector.read<uint32_t>(12));
  mapping = palette.mapping;
  shade_gains = palette.shade_gains;
  selected_materials = address;
}

void world_renderer::polygon(std::vector<point2s> points, double const depth, uint8_t const mode, uint8_t const colour, uint8_t const background, uint8_t const edge, uint16_t const pattern) {
  queued_item item;
  item.depth = depth;
  if(colour != 255) {
    draw_command fill;
    fill.shadow = shadow_layer::occluder;
    fill.points = points;
    fill.colour = colour;
    fill.background = background;
    fill.mode = mode;
    auto const bytes{data.image.read(0x465ea8 + uint32_t{pattern} * 8, 8)};
    std::copy(bytes.begin(), bytes.end(), fill.pattern.begin());
    item.commands.push_back(std::move(fill));
  }
  if(edge != 255) {
    draw_command line;
    line.kind = drawing_kind::line;
    line.closed = true;
    line.colour = 14;
    line.points = std::move(points);
    item.commands.push_back(std::move(line));
  }
  queue.push_back(std::move(item));
}

void world_renderer::marks(std::vector<point2s> points, double const depth, uint8_t const colour, uint32_t const bitmap) {
  draw_command command;
  command.kind = bitmap ? drawing_kind::sprite : drawing_kind::point;
  command.points = std::move(points);
  command.colour = colour;
  if(bitmap != 0) {
    auto const bytes{data.image.read(bitmap, 16)};
    std::copy(bytes.begin(), bytes.end(), command.pattern.begin());
  }
  queued_item item;
  item.depth = depth;
  item.commands.push_back(std::move(command));
  queue.push_back(std::move(item));
}

void world_renderer::flat(terrain_node const &node, prepared_model const &context, view_context const &view) {
  int const material{node.material};
  if(material == 5) {
    return;
  }
  auto const &style{flat_styles.at(static_cast<size_t>(material))};
  auto const depth{narrow16(style[5] | style[6] << 8)};
  auto const points{std::span{node.vertices}};
  if(material == 1) {
    if(view.flags & 16) {
      marks(projected_polygon(context, view, points.first(points.size() / 2)), depth, 14, 0x465848);
    }
    if(view.flags & 4) {
      return;
    }
  } else if(material != 8 && (view.flags & 4)) {
    return;
  }
  int const detail{0};
  if(node.cutoff < detail) {
    return;
  }
  int const level{detail < (node.cutoff >> 1) ? ((node.cutoff >> 2) < detail ? 1 : 2) : 0};
  if(level == 0) {
    if(style[3] == 255) {
      return;
    }
    auto xy{projected_polygon(context, view, points.first(points.size() / 2))};
    if(!xy.empty()) {
      polygon(std::move(xy), depth, 0, 255, 255, style[3], 0);
    }
  } else {
    auto xy{projected_polygon(context, view, points)};
    if(!xy.empty()) {
      polygon(std::move(xy), depth, style[0], style[1], style[2], 255, style[4]);
    }
  }
}

void world_renderer::mesh(terrain_node const &node, prepared_model context, view_context const &view) {
  if(!(view.flags & 0x1000)) {
    return;
  }
  auto depth{narrow16(model_distance(context, node.centre, view.detail_shift, view.detail_distance))};
  if(depth > 18000) {
    return;
  }
  if(!context.fast && classify_sphere(context, view, node.centre, node.radius).second < 0) {
    return;
  }
  auto const delta{narrow16(depth - node.radius - 4000)};
  size_t style_index{0};
  size_t first{0};
  size_t level{0};
  if(delta < 0 && depth <= 5000) {
    level = 2;
    first = node.face_counts[1];
  } else if(view.flags & 0x2000) {
    level = 1;
    style_index = static_cast<size_t>((delta < 14000 ? divide(delta, 1750) : 7) + 1);
  }
  // OpenGL clips the authored triangles in camera space. The indexed pass
  // still needs their outlines for ground-mark samples and shadow receivers.
  if(view.smooth && context.fast) {
    clipped_projection(context);
  }
  auto const projected{project_vertices(context, std::span{node.vertices}.first(node.vertex_counts[level]))};
  if(!context.fast) {
    int32_t common{255};
    for(auto const &p : projected) {
      common &= p[3];
    }
    if(common != 0) {
      return;
    }
  }
  int low_colour{255};
  int high_colour{0};
  if(view.smooth && level == 2) {
    // The eight fine-face materials repeat. Use the whole mesh's relief and
    // paint range so that losing a face at the viewport edge cannot relight it.
    for(size_t i{first}; i < std::min(first + 8, size_t{node.face_counts[level]}); ++i) {
      int const colour{mesh_styles[9 + (i & 7)][0]};
      if(colour != 255) {
        low_colour = std::min(low_colour, colour);
        high_colour = std::max(high_colour, colour);
      }
    }
  }
  for(size_t index{first}; index < node.face_counts[level]; ++index) {
    auto const &face{node.faces[index]};
    auto const &vertex{node.vertices.at(face.indices.at(0))};
    if(index < node.face_counts[1]) {
      depth = narrow16(depth + 1);
    } else {
      depth = narrow16(model_distance(context, vertex, view.detail_shift, view.detail_distance));
      auto const dot{facing(context, vertex, face.normal)};
      if(dot <= -6) {
        continue;
      }
      depth = narrow16(depth + (dot >> 6));
      style_index = 9 + (index & 7);
    }
    std::vector<clip_point> points;
    points.reserve(face.indices.size());
    int common{31};
    for(auto j : face.indices) {
      points.push_back(projected.at(j));
      common &= points.back()[3];
    }
    if(view.smooth && common != 0) {
      continue;
    }
    std::vector<point2s> xy;
    if(context.fast) {
      for(auto const &p : points) {
        xy.push_back({narrow16(p[0]), narrow16(p[1])});
      }
    } else {
      xy = clip_project(points, view.centre, true);
    }
    if(xy.empty() && !view.smooth) {
      continue;
    }
    auto const &style{mesh_styles.at(style_index)};
    polygon(std::move(xy), depth, view.smooth ? 0 : 1, style[0], style[1], 255, static_cast<uint16_t>(style[2] | style[3] << 8));
    if(!view.smooth || style[0] == 255) {
      continue;
    }
    auto &command{queue.back().commands.front()};
    command.terrain_triangles.reserve(face.triangle_indices.empty() ? face.indices.size() : face.triangle_indices.size());
    int const relief{node.bounds[5] - node.bounds[2]};
    auto const append_vertex{[&](uint16_t i){
      int const height{node.vertices[i][2]};
      uint8_t const colour{level == 2 && height != 0 && relief > 0
        ? static_cast<uint8_t>(low_colour + (height - node.bounds[2]) * (high_colour - low_colour) / relief)
        : command.colour};
      auto const &p{projected[i]};
      command.terrain_triangles.push_back({p[0] * view.centre[0], p[1] * view.centre[1], p[2], colour});
    }};
    if(face.triangle_indices.empty()) {
      for(size_t i{2}; i < face.indices.size(); ++i) {
        append_vertex(face.indices.front());
        append_vertex(face.indices[i - 1]);
        append_vertex(face.indices[i]);
      }
    } else {
      for(auto i : face.triangle_indices) {
        append_vertex(i);
      }
    }
  }
}

void world_renderer::scenery(terrain_node const &node, prepared_model const &context, view_context const &view) {
  for(auto const &placement : node.placements) {
    auto const model{static_cast<uint16_t>(placement.model & 511)};
    if(!data.registry.contains(model)) {
      continue;
    }
    auto const &metadata{data.metadata[model]};
    if(live_scene && ((metadata.flags >> 12) & 3) > live_scene->detail_level) {
      continue;
    }
    if((view.flags & 0x4000) && !(metadata.flags & 0xf7ff)) {
      continue;
    }
    auto depth{narrow16(model_distance(context, placement.position, view.detail_shift, view.detail_distance))};
    if(depth > metadata.maximum_distance) {
      continue;
    }
    int const shift{5 - context.scaled_shift};
    int32_t const radius{shift > 0 ? narrow16(shift_left(metadata.radius, static_cast<unsigned>(shift))) : metadata.radius >> ((-shift) & 31)};
    auto const [position, clipping]{classify_sphere(context, view, placement.position, radius)};
    if(clipping < 0) {
      continue;
    }
    queued_item item;
    if(metadata.radius < (depth >> 7)) {
      draw_command command;
      point2s point;
      for(size_t i{0}; i < 2; ++i) {
        point[i] = narrow16(divide(view.centre[i] * position[i], position[2]));
      }
      command.points.push_back(point);
      command.colour = 8;
      if(metadata.maximum_distance < (depth >> 8)) {
        command.kind = drawing_kind::point;
      } else {
        command.kind = drawing_kind::sprite;
        auto const bytes{data.image.read(0x465868, 16)};
        std::copy(bytes.begin(), bytes.end(), command.pattern.begin());
      }
      item.commands.push_back(std::move(command));
    } else {
      item.model = model;
      item.distance = depth;
      item.animation_id = placement.live_actor;
      if(!item.animation_id) {
        item.animation_id = model;
        for(auto coordinate : placement.position) {
          item.animation_id = item.animation_id * 16777619U ^ static_cast<uint16_t>(coordinate);
        }
      }
      item.transform.projection_mode = static_cast<int16_t>(clipping);
      auto const &basis{context.source.basis};
      item.transform.basis = {basis[1], basis[2], basis[0]};
      if(placement.angle != 0) {
        rotate(item.transform.basis, 1, -narrow16(placement.angle), data.trigonometry);
      }
      vector3i p;
      for(size_t i{0}; i < 3; ++i) {
        p[i] = int32_t{placement.position[i]} * 8;
      }
      item.transform.position = transform_position(context.source, p);
      if(placement.live_actor && live_scene && live_scene->compose) {
        live_scene->compose(placement.live_actor, item.transform, item.parameters);
      }
    }
    if(metadata.flags & 0xc0) {
      depth = (metadata.flags & 0x40) ? 0x7f9a : 0x7ffa;
    }
    item.depth = depth;
    queue.push_back(std::move(item));
  }
}

void world_renderer::node(terrain_node const &item, prepared_model const &context, model_renderer &renderer) {
  auto const first{queue.size()};
  switch(item.kind) {
  case 0x2003:
    for(auto const &child : item.children) {
      node(child, context, renderer);
    }
    break;
  case 0x2004:
    scenery(item, context, renderer.view);
    break;
  case 0x2005:
    flat(item, context, renderer.view);
    break;
  case 0x2006:
    mesh(item, context, renderer.view);
    break;
  case 0x200e:
    if(renderer.view.flags & 8) {
      auto points{projected_polygon(context, renderer.view, item.vertices)};
      if(!points.empty()) {
        marks(std::move(points), 0x7f9b, mapping[item.colour & 31], 0x465848);
      }
    }
    break;
  default:
    break;
  }
  if(item.kind == 0x2005 || item.kind == 0x2006) {
    for(size_t i{first}; i < queue.size(); ++i) {
      for(auto &c : queue[i].commands) {
        c.shadow = shadow_layer::receiver;
      }
    }
  }
}

void world_renderer::ground_detail(prepared_model context, view_context const &view) {
  if(context.fast) {
    return;
  }
  vector3i p;
  for(size_t i{0}; i < 3; ++i) {
    p[i] = narrow16(context.source.position[i] >> 8);
  }
  auto const density{static_cast<uint16_t>(approximate_distance(p))};
  auto const bytes{data.image.read(0x462a90, 96)};
  binary_view const records{bytes};
  std::vector<vector3s> points;
  for(size_t i{0}; i < (density <= 62 ? 24U : 8U); ++i) {
    points.push_back({records.read<int16_t>(i * 4), records.read<int16_t>(i * 4 + 2), 0});
  }
  draw_command command;
  command.kind = drawing_kind::ground_detail;
  auto const shift{(context.coordinate_shift + 10) & 31};
  for(auto const &point : project_vertices(context, points)) {
    if(point[3] != 0) {
      continue;
    }
    command.ground_marks.push_back({narrow16(6 - (approximate_distance({point[0], point[1], point[2]}) >> shift)), narrow16(divide(int64_t{point[0]} * view.centre[0], point[2])), narrow16(divide(int64_t{point[1]} * view.centre[1], point[2]))});
  }
  if(command.ground_marks.empty()) {
    return;
  }
  auto const addresses{data.image.read(0x4658a8, 32)};
  binary_view const table{addresses};
  for(size_t i{0}; i < command.ground_bitmaps.size(); ++i) {
    auto const mark{data.image.read(i == 3 ? 0x465848 : table.read<uint32_t>(i * 4), 16)};
    std::copy(mark.begin(), mark.end(), command.ground_bitmaps[i].begin());
  }
  queued_item item;
  item.depth = 0x7e0b;
  item.commands.push_back(std::move(command));
  queue.push_back(std::move(item));
}

void world_renderer::sky(view_context const &view) {
  auto const raw{data.image.read(0x465514, 134)};
  binary_view const table{raw};
  int const upper{table.read<int16_t>(0)};
  int const lower{table.read<int16_t>(2)};
  struct band {
    int32_t level{0};
    uint8_t colour{0};
    uint8_t background{0};
    uint8_t pattern{0};
  };
  std::vector<band> rows;
  for(int i{0}; i < upper + lower; ++i) {
    size_t const offset{4 + static_cast<size_t>(i) * 5};
    rows.push_back({table.read<int16_t>(offset), table.read<uint8_t>(offset + 2), table.read<uint8_t>(offset + 3), table.read<uint8_t>(offset + 4)});
  }
  int32_t const height{view.camera_position[1]};
  int32_t level{-(height >> 1)};
  rows.back().level = -0x10000000;
  for(int i{upper + lower - 2}; i >= upper; --i) {
    rows[static_cast<size_t>(i)].level = level >= -16384 ? narrow16(level) : narrow16(0x8201);
    level -= level >> 2;
  }
  auto const &basis{view.camera_basis};
  // The original lowers the background horizon with sqrt(altitude), but its
  // terrain remains flat. Extended visibility exposes sky beneath distant land.
  // Keep the sea's boundary on the same geometric horizon as that terrain.
  int32_t const base{basis[2][1]};
  int32_t const vertical{divide(int32_t{view.frustum[1]} * basis[1][1], view.frustum[2])};
  int32_t const horizontal{divide(int32_t{view.frustum[0]} * basis[0][1], view.frustum[2])};
  std::array<int32_t, 4> const levels{base - vertical - horizontal, base - vertical + horizontal, base + vertical + horizontal, base + vertical - horizontal};
  auto const highest{std::max_element(levels.begin(), levels.end())};
  int32_t const high{*highest};
  int32_t const low{*std::min_element(levels.begin(), levels.end())};
  size_t const best{static_cast<size_t>(highest - levels.begin())};
  int16_t const w{narrow16(view.viewport_size[0] / 2 + 1)};
  int16_t const h{narrow16(view.viewport_size[1] / 2 + 1)};
  std::array<point2s, 4> const points{{{narrow16(-w), narrow16(-h)}, {w, narrow16(-h)}, {w, h}, {narrow16(-w), h}}};
  size_t index{0};
  while(index + 1 < rows.size() && high <= rows.at(index).level) {
    ++index;
  }
  auto const emit{[&](std::vector<point2s> xy, int16_t const depth, bool const flat = false){
    auto const &row{rows.at(index)};
    polygon(std::move(xy), depth, view.smooth ? 0 : 1, row.colour, row.background, 255, row.pattern);
    queue.back().commands.front().shadow = index >= static_cast<size_t>(upper) ? shadow_layer::receiver : shadow_layer::occluder;
    if(view.smooth && !flat && (row.level >= 0 || (index + 1 < rows.size() && rows[index + 1].colour))) {
      auto &command{queue.back().commands.front()};
      command.mode = 6;
      command.shades.assign(command.points.size(), row.colour);
      command.shades.front() = command.shades.back() = rows.at(index + 1).colour;
    }
  }};
  if(high == low) {
    emit({points.begin(), points.end()}, 0x7ffe, true);
    return;
  }
  int32_t current{high + 1};
  int16_t depth{0x7fe1};
  size_t left{best};
  size_t right{best};
  size_t next_left{(best + 3) & 3};
  size_t next_right{(best + 1) & 3};
  std::vector<point2s> cap{points[best]};
  auto const crossing{[&](size_t const start, size_t const end, int32_t const threshold){
    auto const numerator{threshold - levels[start]};
    auto const denominator{levels[end] - levels[start]};
    point2s result;
    for(size_t i{0}; i < 2; ++i) {
      result[i] = narrow16(points[start][i] + divide(int64_t{points[end][i] - points[start][i]} * numerator, denominator));
    }
    return result;
  }};
  while(low < current) {
    if(rows.at(index).level < 0) {
      while(index + 1 < rows.size() && current - rows.at(index).level < 512) {
        ++index;
      }
    }
    current = std::max(rows.at(index).level, low);
    auto xy{cap};
    while(current < levels[next_left]) {
      xy.insert(xy.begin(), points[next_left]);
      left = next_left;
      next_left = (next_left + 3) & 3;
    }
    auto const l{current == levels[next_left] ? points[next_left] : crossing(left, next_left, current)};
    xy.insert(xy.begin(), l);
    while(current < levels[next_right]) {
      xy.push_back(points[next_right]);
      right = next_right;
      next_right = (next_right + 1) & 3;
    }
    auto const r{current == levels[next_right] ? points[next_right] : crossing(right, next_right, current)};
    xy.push_back(r);
    if(current >= 0) {
      depth = narrow16(depth - 1);
    }
    emit(std::move(xy), current < 0 ? 0x7ffe : depth);
    ++index;
    cap = {l, r};
  }
}

void world_renderer::actor(actor_view const &a, view_context const &view, model_transform const &camera) {
  if(!data.registry.contains(a.model & 511)) {
    return;
  }
  auto const projection{project_actor(a, data.metadata[a.model & 511], view, camera, actor_detail_shift, palette_base)};
  if(!projection) {
    return;
  }
  auto const &p{*projection};
  bool const effect{a.type == 0x3007 || a.type == 0x300f || a.type == 0x3010 || a.type == 0x3016};
  if(p.kind != actor_drawing::model) {
    marks({p.point}, p.depth, p.colour, p.kind == actor_drawing::sprite ? 0x465868 : 0);
    queue.back().effect = effect;
    return;
  }
  queued_item item;
  item.depth = p.depth;
  item.model = a.model;
  item.effect = effect;
  item.transform = p.transform;
  item.distance = p.distance;
  item.parameters = a.parameters;
  item.animation_id = a.address ? a.address : a.model;
  item.random_seed = a.random_seed;
  if(a.compose) {
    a.compose(item.transform, item.parameters);
  }
  queue.push_back(std::move(item));
}

void world_renderer::draw(view_context view, model_transform const &camera, framebuffer &target, bool const with_sky, std::span<actor_view const> const actors, std::span<smoke_trail> const trails, world_scene *scene, uint32_t const hidden_actor) {
  queue.clear();
  live_scene = scene;
  view.smooth = view.smooth || target.backend != nullptr;
  view.showcase = data.selected_demo();
  model_renderer renderer{data, std::move(view)};
  renderer.globals = parameters;
  renderer.material_mapping(mapping, shade_gains);
  renderer.random_state(scene ? scene->random_state : random_state);
  if(!terrain_only) {
    clouds.draw(renderer.view.camera_position, [&](actor_view const &a){actor(a, renderer.view, camera);}, renderer.view.detail_distance);
  }
  if(with_sky) {
    sky(renderer.view);
  }
  glare = 0;
  if(sun_enabled) {
    auto const sun{project_sun(renderer.view, clouds.active(), clouds.height(), sun_strength, renderer.view.showcase == demo_edition::dos)};
    glare = sun.glare;
    if(sun.point) {
      queued_item item;
      item.depth = 0x7f9b;
      draw_command command;
      command.kind = drawing_kind::image;
      command.image = &sun_sprite(renderer.view);
      command.points.push_back(*sun.point);
      item.commands.push_back(std::move(command));
      queue.push_back(std::move(item));
    }
  }
  if(scene && !terrain_only) {
    for(auto const &a : scene->actors) {
      if(a.address != hidden_actor) {
        actor(a, renderer.view, camera);
      }
    }
  }
  for(auto const &a : actors) {
    actor(a, renderer.view, camera);
  }
  terrain_traversal traversal{data, renderer.view, camera, radii, [&](terrain_node const &item, prepared_model const &context){node(item, context, renderer);}, [&](prepared_model const &context){ground_detail(context, renderer.view);}, scene, editor_map};
  traversal.run();
  materials colours{data.image};
  colours.base = palette_base;
  colours.mapping = mapping;
  colours.shade_gains = shade_gains;
  auto const raw_indices{data.image.read(0x4628c0, 8)};
  std::array<uint16_t, 4> indices;
  for(size_t i{0}; i < indices.size(); ++i) {
    indices[i] = binary_view{raw_indices}.read<uint16_t>(i * 2);
  }
  auto const size{target.scene_size()};
  double const trail_width{std::max(1., std::min(size[0] / 640., size[1] / 480.))};
  auto const draw_trail{[&](smoke_trail &trail){
    for(auto &p : render_trail(trail, renderer.view, camera, colours, indices, trail_width).polygons) {
      polygon(std::move(p.points), scene_sort_depth(p.midpoint, renderer.view), 2, p.colour, 255, 255, static_cast<uint16_t>(p.pattern));
    }
  }};
  for(auto &trail : trails) {
    draw_trail(trail);
  }
  if(scene && !terrain_only) {
    for(auto &item : scene->late) {
      std::visit([&](auto &value){
        using type = std::decay_t<decltype(value)>;
        if constexpr(std::is_same_v<type, actor_view>) {
          if(!hidden_actor || value.address != hidden_actor) {
            actor(value, renderer.view, camera);
          }
        } else if constexpr(std::is_same_v<type, trail_view>) {
          draw_trail(value.value);
          if(value.commit) {
            value.commit(value.value);
          }
        } else {
          for(auto const &p : project_plume(value, renderer.view, camera)) {
            auto const back{static_cast<uint8_t>((p.colours >> 4) & 15)};
            polygon(plume_outline(p), p.depth, back ? 1 : 2, static_cast<uint8_t>(p.colours & 15), back, 255, static_cast<uint16_t>(p.pattern));
            queue.back().commands.front().radial = true;
          }
        }
      }, item);
    }
  }
  queued_count = queue.size();
  std::vector<size_t> order(queue.size());
  std::iota(order.begin(), order.end(), size_t{0});
  auto const &items{queue};
  auto const sort{[&](this auto const &self, ptrdiff_t const first, ptrdiff_t const last)->void {
    if(last < first) {
      return;
    }
    ptrdiff_t low{first};
    ptrdiff_t high{last};
    auto const pivot{items[order[static_cast<size_t>((first + last) / 2)]].depth};
    for(;;) {
      while(items[order[static_cast<size_t>(low)]].depth > pivot) {
        ++low;
      }
      while(items[order[static_cast<size_t>(high)]].depth < pivot) {
        --high;
      }
      if(low <= high) {
        std::swap(order[static_cast<size_t>(low)], order[static_cast<size_t>(high)]);
        ++low;
        --high;
      }
      if(low >= high) {
        break;
      }
    }
    if(first < high) {
      self(first, high);
    }
    if(low < last) {
      self(low, last);
    }
  }};
  sort(0, static_cast<ptrdiff_t>(order.size()) - 1);
  for(auto const index : order) {
    auto &item{queue[index]};
    auto const first{renderer.commands.size()};
    if(item.model != 0) {
      renderer.flags = 1;
      renderer.distance_key = static_cast<uint16_t>(item.distance);
      auto const scene_seed{renderer.random_state()};
      // Cosmetic chips already have a fixed orientation and a simulated spin.
      renderer.animation_substep = scene && !item.random_seed ? scene->animation_substep : std::nullopt;
      if(item.random_seed) renderer.random_state(*item.random_seed);
      renderer.draw(data.registry.at(item.model), item.transform, item.parameters, 0, true, 0, item.animation_id);
      if(item.random_seed) renderer.random_state(scene_seed);
    } else {
      renderer.commands.insert(renderer.commands.end(), std::make_move_iterator(item.commands.begin()), std::make_move_iterator(item.commands.end()));
    }
    if(item.effect && trail_width > 1) {
      for(auto &c : std::span{renderer.commands}.subspan(first)) {
        c.mark_scale = static_cast<int>(std::lround(trail_width));
      }
    }
  }
  random_state = renderer.random_state();
  if(scene) {
    scene->random_state = random_state;
    if(scene->commit_random) {
      scene->commit_random(random_state);
    }
  }
  command_count = renderer.commands.size();
  if(target.backend) {
    target.backend->draw(target, renderer.commands);
  } else {
    target.draw(renderer.commands);
  }
}

} // namespace flanker
