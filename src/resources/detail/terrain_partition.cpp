#include "terrain_partition.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include "io/binary.h"

namespace flanker {
namespace {
using point = std::array<double, 2>;
using polygon = std::vector<uint16_t>;
double constexpr epsilon{9.999999974752427e-7};
point subtract(point a, point b) {
  return {a[0] - b[0], a[1] - b[1]};
}
double cross(point a, point b) {
  return a[0] * b[1] - a[1] * b[0];
}
double dot(point a, point b) {
  return a[0] * b[0] + a[1] * b[1];
}
struct candidate {
  int score{0};
  size_t target{0};
  double distance{0};
};

class partitioner {
public:
  explicit partitioner(std::vector<point> source) : points{std::move(source)} {
    polygon root(points.size());
    std::iota(root.begin(), root.end(), uint16_t{0});
    parts.push_back(std::move(root));
    double area{0};
    for(size_t i{0}; i < points.size(); ++i) {
      area += cross(points[(i + points.size() - 1) % points.size()], points[i]);
    }
    if(std::abs(area) <= epsilon) {
      return;
    }
    if(area < 0) {
      for(auto &p : points) {
        p[0] = -p[0];
      }
    }
    split(0);
  }
  std::vector<polygon> parts;
private:
  std::vector<vector2d> points;
  void split(size_t index) {
    auto const poly{parts[index]};
    auto const n{poly.size()};
    if(n < 4) {
      return;
    }
    std::vector<point> p;
    for(auto v : poly) {
      p.push_back(points[v]);
    }
    auto const previous{[n](size_t i){return (i + n - 1) % n;}};
    auto const next{[n](size_t i){return (i + 1) % n;}};
    std::vector<size_t> reflex;
    for(size_t i{0}; i < n; ++i) {
      if(cross(subtract(p[i], p[previous(i)]), subtract(p[next(i)], p[i])) < -epsilon) {
        reflex.push_back(i);
      }
    }
    // The original temporary array has n-3 slots and rejects further reflexes.
    if(reflex.empty() || reflex.size() > n - 3) {
      return;
    }
    std::vector<candidate> choices(reflex.size());
    int maximum{0};
    auto const offer{[&](size_t i, size_t j, int score, double distance, bool replace_equal = true){
      maximum = std::max(maximum, score);
      auto &c{choices[i]};
      if(c.score < score || (replace_equal && c.score == score && distance < c.distance)) {
        c = {score, j, distance};
      }
    }};
    for(size_t ai{0}; ai + 1 < reflex.size(); ++ai) {
      auto const a{reflex[ai]};
      bool stop{false};
      for(size_t bi{ai + 1}; bi < reflex.size() && !stop; ++bi) {
        auto const b{reflex[bi]};
        if(b == a + 1) {
          continue;
        }
        auto const delta{subtract(p[b], p[a])};
        double const length{dot(delta, delta)};
        if(length == 0) {
          continue;
        }
        double const inverse{1 / std::sqrt(length)};
        point const normal{delta[1] * inverse, -delta[0] * inverse};
        for(size_t k{0}; k + 1 < n; ++k) {
          if(k + 1 == a || k == a || k + 1 == b || k == b) {
            continue;
          }
          double const da{dot(subtract(p[k], p[a]), normal)};
          double const db{dot(subtract(p[k + 1], p[a]), normal)};
          if((da < -epsilon && db < -epsilon) || (da > epsilon && db > epsilon)) {
            continue;
          }
          auto const edge{subtract(p[k + 1], p[k])};
          double const ca{cross(edge, subtract(p[a], p[k]))};
          double const cb{cross(edge, subtract(p[b], p[k]))};
          if((ca > epsilon && cb > epsilon) || (ca < -epsilon && cb < -epsilon)) {
            continue;
          }
          stop = true;
          break;
        }
        double const an{dot(subtract(p[next(a)], p[a]), normal)};
        double const ap{dot(subtract(p[a], p[previous(a)]), normal)};
        double const bn{dot(subtract(p[b], p[next(b)]), normal)};
        double const bp{dot(subtract(p[previous(b)], p[b]), normal)};
        if(std::max(an, ap) <= epsilon || std::max(bn, bp) <= epsilon) {
          continue;
        }
        bool const ar{an > -epsilon && ap > -epsilon};
        bool const br{bn > -epsilon && bp > -epsilon};
        if(ar && br) {
          int const score{bi - ai == 1 || reflex.size() - bi + ai == 1 ? 6 : 5};
          offer(ai, b, score, length);
          offer(bi, a, score, length, false);
          stop = true;
        } else if(ar) {
          offer(ai, b, 4, length);
        } else {
          if(choices[ai].score <= 2) {
            offer(ai, b, 2, length);
          }
          if(br) {
            offer(bi, a, 4, length);
          } else if(!choices[bi].score) {
            offer(bi, a, 2, length);
          }
        }
      }
    }
    if(maximum < 3) {
      for(size_t ai{0}; ai < reflex.size(); ++ai) {
        auto const a{reflex[ai]};
        for(size_t b{0}; b < n; ++b) {
          if(std::ranges::find(reflex, b) != reflex.end()) {
            continue;
          }
          auto const delta{subtract(p[b], p[a])};
          double const length{dot(delta, delta)};
          double const v1{cross(subtract(p[next(a)], p[a]), delta)};
          double const v2{cross(subtract(p[a], p[previous(a)]), delta)};
          if(std::max(v1, v2) <= epsilon) {
            continue;
          }
          if(v1 > -epsilon && v2 > -epsilon) {
            offer(ai, b, 3, length);
            if(reflex.size() == 2 && ai == 0) {
              auto const a2{reflex[1]};
              auto const d2{subtract(p[b], p[a2])};
              if(cross(subtract(p[a2], p[previous(a2)]), d2) > epsilon && cross(subtract(p[next(a2)], p[a2]), d2) > epsilon) {
                maximum = 4;
                choices[ai].score = 4;
                choices[ai].target = b;
                ++ai;
                break;
              }
            }
          } else if(choices[ai].score <= 1) {
            offer(ai, b, 1, length);
          }
        }
      }
    }
    if(!maximum) {
      return;
    }
    size_t best{choices.size()};
    for(size_t i{0}; i < choices.size(); ++i) {
      if(choices[i].score == maximum && (best == choices.size() || choices[i].distance < choices[best].distance)) {
        best = i;
      }
    }
    if(best == choices.size()) {
      return;
    }
    auto const [a, b]{std::minmax(reflex[best], choices[best].target)};
    if(b - a <= 1 || b - a >= n - 1) {
      return;
    }
    polygon remainder{poly.begin(), poly.begin() + static_cast<ptrdiff_t>(a + 1)};
    remainder.insert(remainder.end(), poly.begin() + static_cast<ptrdiff_t>(b), poly.end());
    parts[index] = std::move(remainder);
    parts.emplace_back(poly.begin() + static_cast<ptrdiff_t>(a), poly.begin() + static_cast<ptrdiff_t>(b + 1));
    split(parts.size() - 1);
    split(index);
  }
};
} // anonymous namespace
std::vector<std::vector<uint16_t>> partition_flat_terrain(std::span<point2s const> vertices) {
  if(vertices.size() > 512) {
    throw format_error{"alternate terrain polygon exceeds native scratch capacity"};
  }
  std::vector<point> points;
  for(auto p : vertices) {
    points.push_back({static_cast<double>(p[0]), static_cast<double>(p[1])});
  }
  // 0x43d307 removes eleven coordinate pairs for this particular vertex count,
  // but keeps identity indices. The loader then indexes the original vertices.
  if(points.size() == 202) {
    points.erase(points.begin() + 101, points.begin() + 112);
  }
  auto parts{partitioner{std::move(points)}.parts};
  if(parts.size() == 1) {
    parts.front().resize(vertices.size());
    std::iota(parts.front().begin(), parts.front().end(), uint16_t{0});
  }
  return parts;
}

std::vector<uint16_t> triangulate_terrain_face(std::span<vector3s const> vertices, std::span<uint16_t const> indices) {
  std::vector<point> footprint;
  footprint.reserve(indices.size());
  for(auto i : indices) {
    auto const &p{vertices[i]};
    footprint.push_back({static_cast<double>(p[0]), static_cast<double>(p[1])});
  }
  std::vector<uint16_t> triangles;
  partitioner const split{std::move(footprint)};
  for(auto const &part : split.parts) {
    for(size_t i{2}; i < part.size(); ++i) {
      triangles.insert(triangles.end(), {indices[part.front()], indices[part[i - 1]], indices[part[i]]});
    }
  }
  return triangles;
}
} // namespace flanker
