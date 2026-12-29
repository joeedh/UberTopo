/* bench_crossing_tree: the check for crossing faces alone, with its candidates
 * from the editor's grid and from a tree (triangle_tree.h), when a part of the
 * mesh is listed. Reported, not gated; not in ctest.
 *   bench_crossing_tree <shape> <triangles> [runs] [spread]
 * Shapes: ball, grid, fargrid (5,000,000 away), wires (above a grid), plate,
 * quads (a box of squares), tiles (squares with 16 corners), bands, arch, boxes; and
 * with <triangles> corners in each large polygon: disk (one, and eight small
 * triangles), disks3 and disks7 (above each other, and one small triangle),
 * prism (two, and a wall of two triangles for each corner).
 * Each line is a share of the triangles, those nearest to one point or (spread)
 * one in so many. For the last four it is what moving one corner lists, then
 * everything. Times are the lowest of the runs, in turns, in ms. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

#include "gen/bench_models.h"
#include "ubertopo/topo/face_grid.h"
#include "ubertopo/topo/validate.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::bench;

namespace {

using P = geom::Point<double>;
constexpr double kPi = 3.14159265358979323846;

struct Mesh {
  std::vector<P> points;
  std::vector<std::vector<uint32_t>> faces;
  std::vector<std::pair<uint32_t, uint32_t>> wires;

  void quad(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
  {
    faces.push_back({a, b, c});
    faces.push_back({a, c, d});
  }
  void append(const Mesh &m, const P &by)
  {
    const uint32_t first = uint32_t(points.size());
    for (const P &p : m.points) {
      points.push_back(p + by);
    }
    for (std::vector<uint32_t> f : m.faces) {
      for (uint32_t &v : f) {
        v += first;
      }
      faces.push_back(f);
    }
  }
};

Mesh ball(int triangles)
{
  const int r = std::max(3, int(std::round(std::sqrt(triangles / 4.0) + 0.5))), s = 2 * r;
  Mesh m;
  m.points.push_back({0, 0, -1});
  for (int i = 1; i < r; i++) {
    for (int j = 0; j < s; j++) {
      const double a = kPi * i / r - kPi / 2, b = 2 * kPi * j / s;
      m.points.push_back({std::cos(a) * std::cos(b), std::cos(a) * std::sin(b), std::sin(a)});
    }
  }
  m.points.push_back({0, 0, 1});
  const uint32_t top = uint32_t(m.points.size() - 1);
  const auto at = [&](int i, int j) { return uint32_t(1 + (i - 1) * s + (j % s)); };
  for (int j = 0; j < s; j++) {
    m.faces.push_back({0, at(1, j + 1), at(1, j)});
    m.faces.push_back({top, at(r - 1, j), at(r - 1, j + 1)});
    for (int i = 1; i + 1 < r; i++) {
      m.quad(at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i + 1, j));
    }
  }
  return m;
}

Mesh grid(int triangles, double at)
{
  const int n = int(std::round(std::sqrt(triangles / 2.0)));
  Mesh m;
  for (int i = 0; i <= n; i++) {
    for (int j = 0; j <= n; j++) {
      m.points.push_back({at + double(i) / n, at + double(j) / n, 0});
    }
  }
  const auto v = [&](int i, int j) { return uint32_t(i * (n + 1) + j); };
  for (int i = 0; i < n; i++) {
    for (int j = 0; j < n; j++) {
      m.quad(v(i, j), v(i + 1, j), v(i + 1, j + 1), v(i, j + 1));
    }
  }
  return m;
}

/* the surface of a box of nx x ny x 1 parts, its points moved by place(x, y, z) from [0, 1]^3 */
Mesh box(int nx, int ny, const std::function<P(double, double, double)> &place)
{
  Mesh m;
  std::map<std::array<int, 3>, uint32_t> known;
  const auto at = [&](int x, int y, int z) {
    const auto [it, fresh] = known.try_emplace({x, y, z}, uint32_t(m.points.size()));
    if (fresh) {
      m.points.push_back(place(double(x) / nx, double(y) / ny, z));
    }
    return it->second;
  };
  for (int x = 0; x < nx; x++) {
    for (int y = 0; y < ny; y++) {
      m.quad(at(x, y, 0), at(x, y + 1, 0), at(x + 1, y + 1, 0), at(x + 1, y, 0));
      m.quad(at(x, y, 1), at(x + 1, y, 1), at(x + 1, y + 1, 1), at(x, y + 1, 1));
    }
    m.quad(at(x, 0, 0), at(x + 1, 0, 0), at(x + 1, 0, 1), at(x, 0, 1));
    m.quad(at(x, ny, 0), at(x, ny, 1), at(x + 1, ny, 1), at(x + 1, ny, 0));
  }
  for (int y = 0; y < ny; y++) {
    m.quad(at(0, y, 0), at(0, y, 1), at(0, y + 1, 1), at(0, y + 1, 0));
    m.quad(at(nx, y, 0), at(nx, y + 1, 0), at(nx, y + 1, 1), at(nx, y, 1));
  }
  return m;
}

/* polygons above each other, and small triangles beside them */
Mesh disks(int count, int corners, int small)
{
  Mesh m;
  for (int d = 0; d < count; d++) {
    std::vector<uint32_t> loop;
    for (int i = 0; i < corners; i++) {
      const double a = 2 * kPi * i / corners;
      loop.push_back(uint32_t(m.points.size()));
      m.points.push_back({5 * std::cos(a), 5 * std::sin(a), double(d)});
    }
    m.faces.push_back(loop);
  }
  for (int i = 0; i < small; i++) {
    const uint32_t v = uint32_t(m.points.size());
    for (const P &p : {P(20, i, 0), P(21, i, 0), P(20, i + 0.5, 0)}) {
      m.points.push_back(p);
    }
    m.faces.push_back({v, v + 1, v + 2});
  }
  return m;
}

Mesh make(std::string_view shape, int n)
{
  if (shape == "ball") {
    return ball(n);
  }
  if (shape == "grid" || shape == "fargrid") {
    return grid(n, shape == "grid" ? 0 : 5e6);
  }
  if (shape == "wires") { /* a grid, and above it a wire for each four triangles */
    Mesh m = grid(n, 0);
    const uint32_t s = uint32_t(std::round(std::sqrt(n / 2.0))), corners = uint32_t(m.points.size());
    for (uint32_t i = 0; i < corners; i += 2) {
      const uint32_t v = uint32_t(m.points.size());
      m.points.push_back(m.points[i] + P(0.3 / s, 0.2 / s, 0.1 / s));
      m.points.push_back(m.points[i] + P(0.3 / s, 0.2 / s, 1.0 / s));
      m.wires.push_back({v, v + 1});
    }
    return m;
  }
  if (shape == "plate") { /* bent to a quarter of a circle */
    const int s = int(std::round(std::sqrt(n / 4.0)));
    return box(s, s, [](double x, double y, double z) {
      const double a = x * kPi / 2, r = 1 + 0.02 * z;
      return P{r * std::sin(a), y, r * std::cos(a)};
    });
  }
  if (shape == "bands") {
    return box(n / 8, 1, [](double x, double y, double z) { return P{10 * x, y, z}; });
  }
  if (shape == "arch") {
    return box(n / 8, 1, [](double x, double y, double z) {
      const double a = x * kPi, r = 5 + z;
      return P{-r * std::cos(a), y, r * std::sin(a)};
    });
  }
  if (shape == "quads") { /* a box with n squares on each side */
    const int q = int(std::round(std::sqrt(n / 12.0)));
    Mesh m;
    std::map<std::array<int, 3>, uint32_t> known;
    for (int side = 0; side < 6; side++) {
      const int a = side / 2, u = (a + 1 + side % 2) % 3, v = 3 - a - u;
      for (int i = 0; i < q * q; i++) {
        std::vector<uint32_t> loop;
        for (const auto &[x, y] : {std::pair{0, 0}, {1, 0}, {1, 1}, {0, 1}}) {
          std::array<int, 3> at;
          at[size_t(a)] = side % 2 ? 0 : q;
          at[size_t(u)] = i / q + x;
          at[size_t(v)] = i % q + y;
          const auto [it, fresh] = known.try_emplace(at, uint32_t(m.points.size()));
          if (fresh) {
            m.points.push_back(P(at[0], at[1], at[2]) * (1.0 / q));
          }
          loop.push_back(it->second);
        }
        m.faces.push_back(loop);
      }
    }
    return m;
  }
  if (shape == "tiles") { /* flat squares with 16 corners each */
    const int q = int(std::round(std::sqrt(n / 14.0)));
    Mesh m;
    std::map<std::pair<int, int>, uint32_t> known;
    for (int i = 0; i < q * q; i++) {
      std::vector<uint32_t> loop;
      for (int c = 0; c < 16; c++) {
        const int d = c % 4, side = c / 4;
        const int x = side == 0 ? d : side == 1 ? 4 : side == 2 ? 4 - d : 0, y = side == 0 ? 0 : side == 1 ? d : side == 2 ? 4 : 4 - d;
        const auto [it, fresh] = known.try_emplace({4 * (i / q) + x, 4 * (i % q) + y}, uint32_t(m.points.size()));
        if (fresh) {
          m.points.push_back(P(it->first.first, it->first.second, 0) * (0.25 / q));
        }
        loop.push_back(it->second);
      }
      m.faces.push_back(loop);
    }
    return m;
  }
  if (shape == "boxes") {
    const Mesh one = box(1, 1, [](double x, double y, double z) { return P{x, y, z}; });
    const int count = n / 12, s = int(std::ceil(std::cbrt(double(count))));
    Mesh m;
    for (int i = 0; i < count; i++) {
      m.append(one, {1.5 * (i % s), 1.5 * (i / s % s), 1.5 * (i / s / s)});
    }
    return m;
  }
  if (shape == "prism") {
    Mesh m = disks(2, n, 0);
    for (uint32_t i = 0; i < uint32_t(n); i++) {
      const uint32_t j = (i + 1) % uint32_t(n), up = uint32_t(n);
      m.quad(i, j, j + up, i + up);
    }
    return m;
  }
  return shape == "disk" ? disks(1, n, 8) : disks(shape == "disks3" ? 3 : 7, n, 1);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc < 3) {
    printf("bench_crossing_tree <shape> <triangles> [runs]\n");
    return 1;
  }
  topo::register_column_types();
  const std::string_view shape = argv[1];
  const int runs = argc > 3 ? std::max(1, atoi(argv[3])) : 3;
  const bool spread = argc > 4 && std::string_view(argv[4]) == "spread";
  const bool few = shape == "prism" || shape.substr(0, 4) == "disk";
  const Mesh m = make(shape, atoi(argv[2]));

  Builder<double> b;
  std::vector<uint32_t> keys;
  for (const P &p : m.points) {
    keys.push_back(b.vertex(ident::derive_generator(ident::derive(ident::tag::TestOnly, 1), "v", int64_t(keys.size()), 0, 0), p));
  }
  for (size_t f = 0; f < m.faces.size(); f++) {
    std::vector<uint32_t> loop;
    for (const uint32_t v : m.faces[f]) {
      loop.push_back(keys[v]);
    }
    const uint32_t size[1] = {uint32_t(loop.size())};
    b.face(ident::derive_generator(ident::derive(ident::tag::TestOnly, 1), "f", int64_t(f), 0, 0), loop, size);
  }
  for (const auto &[from, to] : m.wires) {
    b.wire(ident::derive_generator(ident::derive(ident::tag::TestOnly, 1), "w", int64_t(from), 0, 0), keys[from], keys[to]);
  }
  Complex<double> k;
  BuildReport rep;
  if (!b.build(k, rep)) {
    printf("build failed\n");
    return 1;
  }
  TessCache<double> tess;
  tess.build(k);
  FaceGrid cells;
  cells.build(k, tess);

  /* the faces by their distance from one of them, or as they come */
  std::vector<std::pair<double, uint32_t>> order;
  uint64_t all = 0;
  const auto mid = [&](uint32_t f) {
    const TessFace<double> e = tess.face(f);
    return (e.box_min + e.box_max) * 0.5;
  };
  const P from = mid(k.faces.capacity() * 2 / 5);
  k.faces.for_each_live([&](uint32_t f) {
    order.push_back({few || spread ? 0.0 : (mid(f) - from).dot(mid(f) - from), f});
    all += tess.slot(f).tris;
  });
  std::sort(order.begin(), order.end());
  printf("%s: %llu triangles, %zu faces\n", argv[1], (unsigned long long)all, order.size());

  for (const int part : few ? std::vector<int>{0, 1} : std::vector<int>{64, 32, 16, 8, 4, 3, 2, 1}) {
    ValidateFilter flt;
    flt.tess = &tess;
    uint64_t listed = 0;
    for (size_t i = 0; i < order.size(); i++) {
      const uint32_t f = order[i].second;
      if (part == 0) {
        const TessFace<double> e = tess.face(f); /* those that touch the first point */
        bool touches = true;
        for (int a = 0; a < 3; a++) {
          touches = touches && e.box_min[a] <= m.points[0][a] && m.points[0][a] <= e.box_max[a];
        }
        if (!touches) {
          continue;
        }
      }
      else if (!spread && listed * uint64_t(part) >= all) {
        break;
      }
      else if (spread && i % size_t(part) != 0) {
        continue;
      }
      flt.faces.append(f);
      listed += tess.slot(f).tris;
    }
    std::sort(flt.faces.begin(), flt.faces.end());
    double best[3] = {INFINITY, INFINITY, INFINITY};
    CrossingWork work[3];
    for (int run = 0; run < runs; run++) {
      for (const CrossingSearch way : {CrossingSearch::Auto, CrossingSearch::Grid, CrossingSearch::Tree}) {
        flt.search = way;
        work[int(way)] = {};
        flt.work = &work[int(way)];
        ValidationReport r;
        const auto t0 = Clock::now();
        validate_global_grid<double>(k, r, flt, cells);
        best[int(way)] = std::min(best[int(way)], ms_since(t0));
        if (!r.ok()) {
          printf("  %u issues\n", r.total);
          return 1;
        }
      }
    }
    const CrossingWork &g = work[int(CrossingSearch::Grid)], &t = work[int(CrossingSearch::Tree)];
    printf("  %7llu listed (1/%-5.1f) grid %10.3f  tree %10.3f  tree/grid %5.2f  auto %10.3f %s  candidates %llu, %llu\n",
           (unsigned long long)listed, double(all) / double(listed), best[int(CrossingSearch::Grid)],
           best[int(CrossingSearch::Tree)], best[int(CrossingSearch::Tree)] / best[int(CrossingSearch::Grid)],
           best[int(CrossingSearch::Auto)], work[int(CrossingSearch::Auto)].trees ? "tree" : "grid",
           (unsigned long long)g.candidates, (unsigned long long)t.candidates);
    fflush(stdout);
  }
  return 0;
}
