#include "clip.h"
#include <algorithm>
#include <stdexcept>
#include <utility>
#include "vectorstorm/vector/vector3.h"
#include "render/geometry.h"

namespace flanker {
namespace {

std::pair<clip_point, int32_t> intersect(clip_point const &a, clip_point const &b, int32_t const mask) {
  int32_t chosen{0};
  int32_t ratio{32767};
  int64_t numerator{0};
  int64_t denominator{0};
  for(int const bit : {16, 2, 1, 8, 4}) {
    if(!(mask & bit)) {
      continue;
    }
    auto const distance{[bit](clip_point const &p){
      switch(bit) {
      case 16:
        return int64_t{p[2]} - 1;
      case 2:
        return int64_t{p[2]} - p[0];
      case 1:
        return int64_t{p[2]} + p[0];
      case 8:
        return int64_t{p[2]} - p[1];
      default:
        return int64_t{p[2]} + p[1];
      }
    }};
    int64_t const n{distance(a)};
    int64_t const d{n - distance(b)};
    int32_t const t{divide(n * 16384, d)};
    if(t < ratio) {
      ratio = t;
      numerator = n;
      denominator = d;
      chosen = bit;
    }
  }
  if(chosen == 0) {
    throw std::runtime_error{"clip edge has no crossing plane"};
  }
  auto const &start{numerator < 0 ? b : a};
  auto const &end{numerator < 0 ? a : b};
  int64_t const n{numerator < 0 ? denominator - numerator : numerator};
  clip_point result;
  for(size_t i{0}; i < 2; ++i) {
    result[i] = divide((int64_t{end[i]} - start[i]) * n, denominator) + start[i];
  }
  result[2] = chosen == 16 ? 1 : chosen == 2 ? result[0] : chosen == 1 ? -result[0] : chosen == 8 ? result[1] : -result[1];
  int32_t code{outcode(result[0], result[1], result[2])};
  if(result[2] == 1) {
    code &= ~16;
  }
  code &= a[3] | b[3];
  result[3] = code;
  return {result, mask & (code | chosen)};
}

} // anonymous namespace

std::vector<point2s> clip_project_quad(std::array<clip_point, 4> const &points, point2s const scales) {
  int32_t outside{0}, common{31};
  for(auto const &p : points) {
    outside |= p[3];
    common &= p[3];
  }
  if(common) return {};
  if(!outside) return clip_project(points, scales, true);

  // Clip in homogeneous coordinates before the perspective divide. The
  // original edge walk may visit a screen corner and double back along the
  // border. Rasterising that path cancels the detour; widening it does not.
  std::vector<vector3d> polygon, clipped;
  for(auto const &p : points) polygon.emplace_back(p[0], p[1], p[2]);
  auto const clip{[&](int bit, auto distance){
    if(!(outside & bit) || polygon.empty()) return;
    clipped.clear();
    auto previous{polygon.back()};
    double from{distance(previous)};
    for(auto const &current : polygon) {
      double const to{distance(current)};
      if((from < 0 && to > 0) || (from > 0 && to < 0)) {
        clipped.push_back(previous + (current - previous) * (from / (from - to)));
      }
      if(to >= 0) clipped.push_back(current);
      previous = current;
      from = to;
    }
    polygon.swap(clipped);
  }};
  clip(16, [](vector3d const &p){return p.z - 1;});
  clip(1, [](vector3d const &p){return p.z + p.x;});
  clip(2, [](vector3d const &p){return p.z - p.x;});
  clip(4, [](vector3d const &p){return p.z + p.y;});
  clip(8, [](vector3d const &p){return p.z - p.y;});

  std::vector<point2s> result;
  for(auto const &p : polygon) {
    result.push_back({static_cast<int16_t>(std::clamp(p.x / p.z, -1., 1.) * scales[0]),
                      static_cast<int16_t>(std::clamp(p.y / p.z, -1., 1.) * scales[1])});
  }
  return result;
}

std::vector<point2s> clip_project(std::span<clip_point const> const points, point2s const scales, bool const closed) {
  /// Walk the original boundary and reuse its scratch endpoint across near-plane bridges.
  if(points.size() < 2) {
    return {};
  }
  std::vector<point2s> output;
  std::vector<int16_t> border;
  size_t interior{0};
  ptrdiff_t index{0};
  ptrdiff_t remaining{static_cast<ptrdiff_t>(points.size())};
  clip_point const *a{closed ? &points.back() : &points.front()};
  clip_point const *b{&points.front()};
  clip_point const *q{a};
  clip_point scratch{};
  clip_point start_clip{};
  clip_point enter_point{};
  clip_point zero{};
  auto const crossing{[&](clip_point const &first, clip_point const &second, int32_t const mask){
    auto const result{intersect(first, second, mask)};
    scratch = result.first;
    q = &scratch;
    return result.second;
  }};
  auto const advance{[&]{
    a = b;
    ++index;
    --remaining;
    b = index >= 0 && static_cast<size_t>(index) < points.size() ? &points[static_cast<size_t>(index)] : &zero;
    return remaining > 0;
  }};
  auto const emit{[&](clip_point const &p){
    int16_t const code{static_cast<int16_t>(p[3] & 15)};
    if(code == 0) {
      border.clear();
    } else {
      if(border.size() >= 2 && (border.back() & border[border.size() - 2] & code)) {
        border.pop_back();
        output.pop_back();
        if((code & 3) && (code & 12) && code == border.back()) {
          return;
        }
      }
      border.push_back(code);
    }
    int32_t const x{(code & 3) ? ((code & 1) ? -scales[0] : scales[0]) : divide(int64_t{p[0]} * scales[0], p[2])};
    int32_t const y{(code & 12) ? ((code & 8) ? scales[1] : -scales[1]) : divide(int64_t{p[1]} * scales[1], p[2])};
    output.push_back({narrow16(x), narrow16(y)});
  }};
  if((*a)[3] & 16) {
    while((*b)[3] & 16) {
      if(!advance()) {
        return {};
      }
    }
    start_clip = intersect(*b, *a, 16).first;
    q = &start_clip;
  }
  int32_t code{(*q)[3]};
  for(size_t step{0}; step < 4096; ++step) {
    bool behind{false};
    if(code == 0) {
      ++interior;
      if((*b)[3] == 0) {
        emit(*b);
        if(!advance()) {
          return interior || output.size() > 2 ? output : std::vector<point2s>{};
        }
        code = (*a)[3];
        continue;
      }
      auto const mask{crossing(*a, *b, (*b)[3])};
      if(!(mask & 16)) {
        emit(*q);
        code = (*q)[3];
        continue;
      }
      behind = true;
    } else {
      if(!((*b)[3] & code)) {
        auto const mask{crossing(*b, *a, code)};
        if(!((*q)[3] & 16)) {
          emit(*q);
          code = mask ^ (*q)[3];
          continue;
        }
      }
      if((*b)[3] & 16) {
        crossing(*a, *b, 16);
        behind = true;
      } else {
        if(code != (*b)[3] && ((*b)[3] & 3) && ((*b)[3] & 12)) {
          emit(*b);
        }
        if(!advance()) {
          return interior || output.size() > 2 ? output : std::vector<point2s>{};
        }
        code = (*a)[3];
        continue;
      }
    }
    if(behind) {
      emit(*q);
      auto const *exit_point{q};
      for(;;) {
        if(!advance()) {
          if(!closed) {
            return interior || output.size() > 2 ? output : std::vector<point2s>{};
          }
          a = exit_point;
          b = &start_clip;
          code = (*a)[3];
          break;
        }
        if(!((*b)[3] & 16)) {
          enter_point = intersect(*b, *a, 16).first;
          a = exit_point;
          b = &enter_point;
          --index;
          ++remaining;
          code = (*a)[3];
          break;
        }
      }
    }
  }
  throw std::runtime_error{"clip edge walk did not terminate"};
}

} // namespace flanker
