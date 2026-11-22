#include "clip.h"
#include <stdexcept>
#include <utility>
#include "render/geometry.h"

namespace flanker {
namespace {

std::pair<clip_point, int16_t> intersect(clip_point const &a, clip_point const &b, int16_t const mask) {
  int16_t chosen{0};
  int32_t ratio{32767};
  int32_t numerator{0};
  int32_t denominator{0};
  for(int16_t const bit : std::array<int16_t, 5>{16, 2, 1, 8, 4}) {
    if(!(mask & bit)) {
      continue;
    }
    auto const distance{[bit](clip_point const &p){
      switch(bit) {
      case 16:
        return narrow16(p[2] - 1);
      case 2:
        return narrow16(p[2] - p[0]);
      case 1:
        return narrow16(p[2] + p[0]);
      case 8:
        return narrow16(p[2] - p[1]);
      default:
        return narrow16(p[2] + p[1]);
      }
    }};
    int32_t const n{distance(a)};
    int32_t const d{narrow16(n - distance(b))};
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
  int32_t const n{numerator < 0 ? narrow16(denominator - numerator) : numerator};
  clip_point result;
  for(size_t i{0}; i < 2; ++i) {
    result[i] = narrow16(divide(narrow16(end[i] - start[i]) * n, denominator) + start[i]);
  }
  result[2] = chosen == 16 ? 1 : chosen == 2 ? result[0] : chosen == 1 ? narrow16(-result[0]) : chosen == 8 ? result[1] : narrow16(-result[1]);
  int16_t code{outcode(result[0], result[1], result[2])};
  if(result[2] == 1) {
    code &= ~16;
  }
  code = static_cast<int16_t>(code & (a[3] | b[3]));
  result[3] = code;
  return {result, static_cast<int16_t>(mask & (code | chosen))};
}

} // anonymous namespace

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
  auto const crossing{[&](clip_point const &first, clip_point const &second, int16_t const mask){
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
    int32_t const x{(code & 3) ? ((code & 1) ? -scales[0] : scales[0]) : divide(p[0] * scales[0], p[2])};
    int32_t const y{(code & 12) ? ((code & 8) ? scales[1] : -scales[1]) : divide(p[1] * scales[1], p[2])};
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
  int16_t code{(*q)[3]};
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
