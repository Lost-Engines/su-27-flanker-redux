#include "raster.h"
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <utility>

namespace flanker {
namespace {

struct edge {
  int16_t x{0};
  int16_t start{0};
  int16_t end{0};
  int16_t error{0};
  int16_t remainder{0};
  int16_t whole{0};
  int16_t direction{1};
  int16_t height{0};

  void step() {
    x = narrow16(x + whole);
    error = narrow16(error - remainder);
    while(error < 0) {
      x = narrow16(x + direction);
      error = narrow16(error + height);
    }
  }
};

std::optional<std::pair<point2s, point2s>> clip_line(point2s a, point2s b, int const width, int const height) {
  auto const code{[&](point2s const &p){
    return (p[0] < 0 ? 1 : p[0] >= width ? 2 : 0) | (p[1] < 0 ? 4 : p[1] >= height ? 8 : 0);
  }};
  int cb{code(b)};
  for(size_t i{0}; i < 32; ++i) {
    int ca{code(a)};
    if(!(ca | cb)) {
      return std::pair{a, b};
    }
    if(ca & cb) {
      return std::nullopt;
    }
    if(ca == 0) {
      std::swap(a, b);
      std::swap(ca, cb);
    }
    if(ca & 3) {
      auto const x{narrow16((ca & 1) ? 0 : width - 1)};
      a = {x, narrow16(divide(narrow16(x - b[0]) * narrow16(a[1] - b[1]), narrow16(a[0] - b[0])) + b[1])};
    } else {
      auto const y{narrow16((ca & 4) ? 0 : height - 1)};
      a = {narrow16(divide(narrow16(a[0] - b[0]) * narrow16(y - b[1]), narrow16(a[1] - b[1])) + b[0]), y};
    }
  }
  throw std::runtime_error{"line clip did not terminate"};
}

} // anonymous namespace

framebuffer::framebuffer(int const width, int const height)
  : width{width},
    height{height},
    origin{narrow16(width / 2), narrow16(height / 2)} {
  if(width < 1 || height < 1 || width > 8192 || height > 8192) {
    throw std::invalid_argument{"framebuffer dimensions"};
  }
  pixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
}

void framebuffer::clear(uint8_t const colour) {
  std::fill(pixels.begin(), pixels.end(), colour); colour_pixels.clear(); colour_coverage.clear();
  std::fill(coverage.begin(),coverage.end(),uint8_t{0});
}

void framebuffer::resize(int const new_width, int const new_height) {
  if(width == new_width && height == new_height) { return; }
  framebuffer replacement{new_width,new_height}; replacement.inherit_backend(*this);
  *this = std::move(replacement);
}

void framebuffer::composite(framebuffer const &source, double const scale) {
  if(!std::isfinite(scale) || scale <= 0) { throw std::invalid_argument{"invalid layer scale"}; }
  if(!source.colour_coverage.empty() && colour_coverage.empty()) { colour_pixels.resize(pixels.size()); colour_coverage.resize(pixels.size()); }
  double const left{width/2. - source.width*scale/2.},top{height/2. - source.height*scale/2.};
  int const x0{std::max(0,static_cast<int>(std::ceil(left-.5)))},y0{std::max(0,static_cast<int>(std::ceil(top-.5)))};
  int const x1{std::min(width,static_cast<int>(std::ceil(left+source.width*scale-.5)))},y1{std::min(height,static_cast<int>(std::ceil(top+source.height*scale-.5)))};
  for(int y{y0}; y < y1; ++y) {
    int const sy{std::clamp(static_cast<int>((y+.5-top)/scale),0,source.height-1)};
    for(int x{x0}; x < x1; ++x) {
      int const sx{std::clamp(static_cast<int>((x+.5-left)/scale),0,source.width-1)};
      auto const from{static_cast<size_t>(sy*source.width+sx)},to{static_cast<size_t>(y*width+x)};
      if(!source.coverage.empty() && !source.coverage[from]) { continue; }
      write(to,source.pixels[from]);
      if(!source.colour_coverage.empty() && source.colour_coverage[from]) { colour_pixels[to] = source.colour_pixels[from]; colour_coverage[to] = 1; }
    }
  }
}
void framebuffer::fit(framebuffer const &source) { composite(source,std::min(double(width)/source.width,double(height)/source.height)); }

void framebuffer::tint_colours(int32_t strength,std::array<int32_t,3> const &colour) {
  if(!strength) { return; }
  for(size_t i{0}; i<colour_coverage.size(); ++i) { if(colour_coverage[i]) {
    auto pixel{std::bit_cast<std::array<uint8_t,4>>(colour_pixels[i])};
    for(size_t j{0}; j<3; ++j) { pixel[j] = static_cast<uint8_t>(pixel[j]-(narrow32(int64_t{pixel[j]-colour[j]}*strength)>>14)); }
    colour_pixels[i] = std::bit_cast<uint32_t>(pixel);
  } }
}

void framebuffer::fill(size_t at,size_t count,uint8_t colour) {
  if(active_shadow == shadow_layer::shadow) { for(size_t i{at};i<at+count;++i) { write(i,colour); } return; }
  if(!shadow_receivers.empty() && (active_shadow == shadow_layer::receiver || active_shadow == shadow_layer::occluder)) {
    std::fill_n(shadow_receivers.begin()+static_cast<ptrdiff_t>(at),count,static_cast<uint8_t>(active_shadow == shadow_layer::receiver));
  }
  std::fill_n(pixels.begin()+static_cast<ptrdiff_t>(at),count,colour);
  if(!coverage.empty()) { std::fill_n(coverage.begin()+static_cast<ptrdiff_t>(at),count,uint8_t{1}); }
  if(!colour_coverage.empty()) { std::fill_n(colour_coverage.begin()+static_cast<ptrdiff_t>(at),count,uint8_t{0}); }
}

void framebuffer::copy_span(size_t at,framebuffer const &source,size_t from,size_t count) {
  if(at>pixels.size() || count>pixels.size()-at || from>source.pixels.size() || count>source.pixels.size()-from) { throw format_error{"framebuffer copy outside surface"}; }
  std::copy_n(source.pixels.begin()+static_cast<ptrdiff_t>(from),count,pixels.begin()+static_cast<ptrdiff_t>(at));
  if(!source.coverage.empty()) {
    if(coverage.empty()) { coverage.resize(pixels.size(),1); }
    std::copy_n(source.coverage.begin()+static_cast<ptrdiff_t>(from),count,coverage.begin()+static_cast<ptrdiff_t>(at));
  } else if(!coverage.empty()) { std::fill_n(coverage.begin()+static_cast<ptrdiff_t>(at),count,uint8_t{1}); }
  if(!source.colour_coverage.empty()) {
    if(colour_coverage.empty()) {
      colour_coverage.resize(pixels.size(), 0);
      colour_pixels.resize(pixels.size());
    }
    std::copy_n(source.colour_coverage.begin() + static_cast<ptrdiff_t>(from), count, colour_coverage.begin() + static_cast<ptrdiff_t>(at));
    std::copy_n(source.colour_pixels.begin() + static_cast<ptrdiff_t>(from), count, colour_pixels.begin() + static_cast<ptrdiff_t>(at));
  } else if(!colour_coverage.empty()) {
    std::fill_n(colour_coverage.begin() + static_cast<ptrdiff_t>(at), count, uint8_t{0});
  }
}

void framebuffer::polygon(draw_command const &command) {
  /// Preserve the original inclusive edge coverage and pattern address phase.
  if(command.points.size() < 2) {
    return;
  }
  std::vector<point2s> points;
  points.reserve(command.points.size());
  for(auto const &p : command.points) {
    points.push_back({narrow16(p[0] + origin[0]), narrow16(p[1] + origin[1])});
  }
  int ymin{32767};
  int ymax{-32768};
  int xmin{32767};
  int xmax{-32768};
  for(auto const &p : points) {
    xmin = std::min(xmin, int{p[0]});
    xmax = std::max(xmax, int{p[0]});
    ymin = std::min(ymin, int{p[1]});
    ymax = std::max(ymax, int{p[1]});
  }
  if(xmin >= width || xmax < 0 || ymin >= height || ymax < 0) {
    return;
  }
  std::vector<edge> edges;
  edges.reserve(points.size());
  for(size_t i{0}; i < points.size(); ++i) {
    auto a{points[i]};
    auto b{points[(i + points.size() - 1) % points.size()]};
    if(a[1] == b[1]) {
      continue;
    }
    if(a[1] > b[1]) {
      std::swap(a, b);
    }
    if(b[1] < 0 || a[1] >= height) {
      continue;
    }
    int16_t const extent{narrow16(b[1] - a[1])};
    int16_t const raw_delta{narrow16(b[0] - a[0])};
    if(extent <= 0) {
      throw std::runtime_error{"polygon exceeds original edge range"};
    }
    int16_t const direction{static_cast<int16_t>(raw_delta < 0 ? -1 : 1)};
    int const delta{std::abs(int{raw_delta})};
    int16_t whole{0};
    int16_t remainder{narrow16(delta)};
    if(delta >= extent) {
      whole = narrow16(divide(narrow16(delta + 1), extent) - 1);
      remainder = narrow16(delta - whole * extent);
      whole = narrow16(whole * direction);
    }
    edge value{a[0], a[1], b[1], 0, remainder, whole, direction, extent};
    int16_t const skip{narrow16(-value.start)};
    if(skip > 0) {
      value.start = narrow16(value.start + skip);
      if(value.remainder != 0) {
        int32_t q{value.remainder * skip / value.height};
        if(value.remainder * skip % value.height == 0) {
          ++q;
          value.error = value.height;
        }
        value.x = narrow16(value.x + value.whole * skip + direction * q);
      }
    }
    edges.push_back(value);
  }
  if(edges.size() < 2) {
    return;
  }
  std::stable_sort(edges.begin(), edges.end(), [](edge const &a, edge const &b){
    return std::pair{a.start, a.x} < std::pair{b.start, b.x};
  });
  int y{std::max(ymin, 0)};
  int last{std::min(ymax, height - 1)};
  std::vector<edge> active;
  std::vector<edge> pending;
  for(auto const &value : edges) {
    (value.start == y ? active : pending).push_back(value);
  }
  for(;;) {
    std::stable_sort(active.begin(), active.end(), [](edge const &a, edge const &b){return a.x < b.x;});
    for(size_t i{0}; i + 1 < active.size(); i += 2) {
      int const x0{std::max(0, int{active[i].x})};
      int const x1{std::min(width - 1, int{active[i + 1].x})};
      if(x0 > x1) {
        continue;
      }
      size_t const begin{static_cast<size_t>(y * width + x0)};
      int const mode{command.mode & 7};
      if(mode == 0 || mode == 6 || mode == 7) {
        fill(begin, static_cast<size_t>(x1 - x0 + 1), command.colour);
        continue;
      }
      for(int x{x0}; x <= x1; ++x) {
        size_t const pos{static_cast<size_t>(y * width + x)};
        if(mode == 3) {
          if(pixels[pos] == command.background) {
            write(pos, command.colour);
          }
        } else {
          int const size{mode == 1 || mode == 2 ? 4 : 8};
          size_t const column{size == 4 ? pos & 3 : static_cast<size_t>(x & 7)};
          bool const on{(command.pattern[static_cast<size_t>(y & (size - 1))] & (1U << column)) != 0};
          if(on) {
            write(pos, command.colour);
          } else if(mode == 1 || mode == 4) {
            write(pos, command.background);
          }
        }
      }
    }
    if(y >= last) {
      break;
    }
    std::erase_if(active, [y](edge const &value){return value.end <= y;});
    for(auto const &value : pending) {
      if(value.start == y) {
        active.push_back(value);
      }
    }
    std::erase_if(pending, [y](edge const &value){return value.start == y;});
    if(active.size() < 2) {
      break;
    }
    for(auto &value : active) {
      value.step();
    }
    ++y;
  }
}

void framebuffer::line(point2s a, point2s b, uint8_t const colour) {
  for(size_t i{0}; i < 2; ++i) {
    a[i] = narrow16(a[i] + origin[i]);
    b[i] = narrow16(b[i] + origin[i]);
  }
  auto const pair{clip_line(a, b, width, height)};
  if(!pair) {
    return;
  }
  a = pair->first;
  b = pair->second;
  if(a[1] > b[1]) {
    std::swap(a, b);
  }
  int x{a[0]};
  int y{a[1]};
  int dx{b[0] - x};
  int dy{b[1] - y};
  int const step{dx < 0 ? -1 : 1};
  dx = std::abs(dx);
  if(dy == 0) {
    fill(static_cast<size_t>(y * width + std::min(a[0], b[0])),static_cast<size_t>(dx + 1),colour);
  } else if(dx > dy) {
    int error{dx >> 1};
    for(int i{0}; i <= dx; ++i) {
      write(static_cast<size_t>(y * width + x), colour);
      x += step;
      error -= dy;
      if(error < 0) {
        error += dx;
        ++y;
      }
    }
  } else {
    int error{dy >> 1};
    for(int i{0}; i <= dy; ++i) {
      write(static_cast<size_t>(y * width + x), colour);
      ++y;
      error -= dx;
      if(error < 0) {
        error += dy;
        x += step;
      }
    }
  }
}

void framebuffer::bitmap(std::span<uint8_t const> const record, point2s const point, uint8_t const colour) {
  binary_view const data{record, "bitmap"};
  auto const w{data.read<uint16_t>(0)};
  auto const hf{data.read<uint16_t>(2)};
  auto const row_bytes{data.read<uint16_t>(8)};
  int const h{hf & 32767};
  int const x0{narrow16(point[0] + origin[0] - data.read<int16_t>(4))};
  int const y0{narrow16(point[1] + origin[1] - data.read<int16_t>(6))};
  data.range(10, static_cast<size_t>(h) * row_bytes);
  data.require(row_bytes * 8 >= w, "short bitmap row");
  for(int row{0}; row < h; ++row) {
    int const y{y0 + row};
    if(y < 0 || y >= height) {
      continue;
    }
    for(int column{0}; column < w; ++column) {
      int const x{x0 + column};
      if(x < 0 || x >= width) {
        continue;
      }
      int const bit{(hf & 32768) ? column & 7 : 7 - (column & 7)};
      if(record[static_cast<size_t>(10 + row * row_bytes + column / 8)] & (1 << bit)) {
        write(static_cast<size_t>(y * width + x), colour);
      }
    }
  }
}

void framebuffer::point(point2s const point, uint8_t const colour) {
  int const x{point[0] + origin[0]};
  int const y{point[1] + origin[1]};
  if(x >= 0 && x < width && y >= 0 && y < height) {
    write(static_cast<size_t>(y * width + x), colour);
  }
}

void framebuffer::image(indexed_image const &source, std::array<int, 2> const position) {
  int const x0{position[0] + origin[0] - source.origin_x};
  int const y0{position[1] + origin[1] - source.origin_y};
  for(int y{std::max(0, -y0)}; y < std::min(int{source.height}, height - y0); ++y) {
    for(int x{std::max(0, -x0)}; x < std::min(int{source.width}, width - x0); ++x) {
      size_t const i{static_cast<size_t>(y * source.width + x)};
      if(source.coverage[i]) {
        write(static_cast<size_t>((y + y0) * width + x + x0), source.pixels[i]);
      }
    }
  }
}

uint8_t framebuffer::ground_detail_colour(point2s const position) const {
  int const x{narrow16(position[0] + origin[0])};
  int const y{narrow16(position[1] + origin[1])};
  // Native get-pixel (0x45c31d) clips before reading. On rejection its
  // low return byte is the translated X coordinate, still used for tint.
  auto const underneath{x < 0 || x >= width || y < 0 || y >= height
    ? static_cast<uint8_t>(x) : pixels[static_cast<size_t>(y * width + x)]};
  return static_cast<uint8_t>(underneath == 220 || underneath == 226 ? 7 : 0);
}

void framebuffer::draw(std::span<draw_command const> const commands) {
  if(std::ranges::any_of(commands,[](auto const &c) { return c.shadow == shadow_layer::shadow; })) { shadow_receivers.assign(pixels.size(),1); }
  for(auto const &command : commands) {
    active_shadow = shadow_receivers.empty() ? shadow_layer::none : command.shadow;
    switch(command.kind) {
    case drawing_kind::image:
      if(command.image) {
        for(auto const &p : command.points) {
          image(*command.image, {p[0], p[1]});
        }
      }
      break;
    case drawing_kind::fill:
      polygon(command);
      break;
    case drawing_kind::line:
      for(size_t i{1}; i < command.points.size(); ++i) {
        line(command.points[i - 1], command.points[i], command.colour);
      }
      if(command.closed && !command.points.empty()) {
        line(command.points.back(), command.points.front(), command.colour);
      }
      break;
    case drawing_kind::sprite:
      for(auto const &p : command.points) {
        bitmap(command.pattern, p, command.colour);
      }
      break;
    case drawing_kind::ground_detail:
      if(!command.ground_marks.empty()) {
        auto const &first{command.ground_marks.front()};
        uint8_t const colour{ground_detail_colour({first[1], first[2]})};
        for(auto const &mark : command.ground_marks) {
          if(mark[0] < 1) {
            point({mark[1], mark[2]}, colour);
          } else {
            bitmap(command.ground_bitmaps[static_cast<size_t>(mark[0] & 7)], {mark[1], mark[2]}, colour);
          }
        }
      }
      break;
    case drawing_kind::point:
      for(auto const &p : command.points) {
        point(p, command.colour);
      }
      break;
    }
  }
  active_shadow = shadow_layer::none; shadow_receivers.clear();
}

void framebuffer::save_ppm(std::filesystem::path const &path, std::array<rgb, 256> const &palette) const {
  std::ofstream file{path, std::ios::binary};
  file << "P6\n" << width << ' ' << height << "\n255\n";
  for(auto const pixel : rgba(palette)) {
    auto const colour{std::bit_cast<std::array<uint8_t, 4>>(pixel)};
    file.put(static_cast<char>(colour[0]));
    file.put(static_cast<char>(colour[1]));
    file.put(static_cast<char>(colour[2]));
  }
  if(!file) {
    throw std::runtime_error{"cannot write " + path.string()};
  }
}

void framebuffer::save_indices(std::filesystem::path const &path) const {
  std::ofstream file{path, std::ios::binary};
  file.write(reinterpret_cast<char const *>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
  if(!file) {
    throw std::runtime_error{"cannot write " + path.string()};
  }
}

std::vector<uint32_t> framebuffer::rgba(std::array<rgb, 256> const &palette) const {
  std::array<uint32_t, 256> colours;
  for(size_t i{0}; i < colours.size(); ++i) {
    auto const &p{palette[i]};
    colours[i] = std::bit_cast<uint32_t>(std::array<uint8_t, 4>{p.red, p.green, p.blue, 255});
  }
  std::vector<uint32_t> result;
  result.reserve(pixels.size());
  for(size_t i{0}; i < pixels.size(); ++i) {
    result.push_back(!colour_coverage.empty() && colour_coverage[i] ? colour_pixels[i] : colours[pixels[i]]);
  }
  return result;
}

} // namespace flanker
