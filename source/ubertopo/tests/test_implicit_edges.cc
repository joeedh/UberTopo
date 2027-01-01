/* implicit/mesh: sharp edges at an angle to the grid are straight (plan 2026-12-31-implicit-edges). */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "litestl/tests/test_harness.h"
#include "litestl/util/rand.h"
#include "support/implicit_model.h"
#include "ubertopo/implicit/mesh/mesher.h"
#include "ubertopo/implicit/mesh/repair.h"

using namespace implicit_test;
using namespace ubertopo::implicit;

test_init;

namespace {

using P3 = std::array<double, 3>;

P3 minus(const P3 &a, const P3 &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
double dot(const P3 &a, const P3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
P3 cross(const P3 &a, const P3 &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

double distance_to_triangle(const P3 &p, const std::array<P3, 3> &t)
{
  const P3 n = cross(minus(t[1], t[0]), minus(t[2], t[0]));
  const double area = std::sqrt(dot(n, n));
  bool within = area > 0;
  double best = 1e30;
  for (int i = 0; i < 3; i++) {
    const P3 side = minus(t[(i + 1) % 3], t[i]), to = minus(p, t[i]);
    const double along = std::clamp(dot(to, side) / std::max(dot(side, side), 1e-30), 0.0, 1.0);
    const P3 rest = {to[0] - along * side[0], to[1] - along * side[1], to[2] - along * side[2]};
    best = std::min(best, std::sqrt(dot(rest, rest)));
    within = within && dot(cross(side, to), n) >= 0;
  }
  return within ? std::fabs(dot(minus(p, t[0]), n)) / area : best;
}

/** A model around the origin in any position, with its coordinates and points of its edges. A cell has the size 1. */
struct Placed {
  Formula f;
  int32_t axis[3]; /* the model's own coordinates */
  std::vector<P3> edge;

  explicit Placed(int number)
  {
    litestl::util::Random random(uint32_t(number) * 7919 + 5);
    const auto any = [&] { return double(random.get_float()) * 2 - 1; };
    double q[4], sum = 0;
    do {
      sum = 0;
      for (double &v : q) {
        v = any();
        sum += v * v;
      }
    } while (sum > 1 || sum < 0.01);
    const double s = 2 / sum, w = q[0], x = q[1], y = q[2], z = q[3];
    const double turn[3][3] = {{1 - s * (y * y + z * z), s * (x * y - z * w), s * (x * z + y * w)},
                               {s * (x * y + z * w), 1 - s * (x * x + z * z), s * (y * z - x * w)},
                               {s * (x * z - y * w), s * (y * z + x * w), 1 - s * (x * x + y * y)}};
    const int32_t at[3] = {f.add(Op::x), f.add(Op::y), f.add(Op::z)};
    int32_t from[3];
    for (int a = 0; a < 3; a++) {
      std::copy_n(turn[a], 3, turn_[a]);
      shift_[a] = any() / 2;
      from[a] = f.add(Op::sub, at[a], f.constant(shift_[a]));
    }
    for (int i = 0; i < 3; i++) {
      int32_t total = f.add(Op::mul, from[0], f.constant(turn[0][i]));
      for (int a = 1; a < 3; a++) {
        total = f.add(Op::add, total, f.add(Op::mul, from[a], f.constant(turn[a][i])));
      }
      axis[i] = total;
    }
  }

  void point(const P3 &p)
  {
    P3 out;
    for (int a = 0; a < 3; a++) {
      out[a] = shift_[a] + turn_[a][0] * p[0] + turn_[a][1] * p[1] + turn_[a][2] * p[2];
    }
    edge.push_back(out);
  }
  void line(const P3 &a, const P3 &b)
  {
    for (int i = 0; i <= 60; i++) {
      const double t = i / 60.0;
      point({a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2])});
    }
  }
  void circle(double radius, double z)
  {
    for (int i = 0; i < 200; i++) {
      const double t = i * 0.0314159265358979;
      point({radius * std::cos(t), radius * std::sin(t), z});
    }
  }
  /** The edges of a prism along z. */
  void prism(const std::vector<std::array<double, 2>> &outline, double half)
  {
    for (size_t i = 0; i < outline.size(); i++) {
      const auto &a = outline[i], &b = outline[(i + 1) % outline.size()];
      line({a[0], a[1], -half}, {a[0], a[1], half});
      line({a[0], a[1], -half}, {b[0], b[1], -half});
      line({a[0], a[1], half}, {b[0], b[1], half});
    }
  }
  int32_t box(const P3 &center, const P3 &half)
  {
    int32_t from[3];
    for (int a = 0; a < 3; a++) {
      from[a] = f.add(Op::sub, axis[a], f.constant(center[a]));
    }
    const double sizes[5] = {2 * half[0], 2 * half[1], 2 * half[2], 0, 0};
    return f.add(Op::box, from[0], from[1], from[2], sizes);
  }
  int32_t cylinder(double radius, double height)
  {
    const double sizes[4] = {radius, height, 0, 0};
    return f.add(Op::cylinder, axis[0], axis[1], axis[2], sizes);
  }
  void cut(int32_t from, int32_t away)
  {
    f.add(Op::max, from, f.add(Op::sub, f.constant(0), away));
  }

private:
  double turn_[3][3], shift_[3];
};

/** The distances of the points from the surface, in cells, in increasing order. */
template <typename Point, typename Place>
std::vector<double> distances(const std::vector<P3> &points, const TriangleMeshOf<Point> &mesh, Place place)
{
  std::vector<std::array<P3, 3>> triangles;
  for (size_t t = 0; t < mesh.triangle_count(); t++) {
    std::array<P3, 3> &corners = triangles.emplace_back();
    for (int i = 0; i < 3; i++) {
      corners[i] = place(mesh.vertices[int(mesh.corners[int(3 * t) + i])]);
    }
  }
  std::vector<double> out;
  for (const P3 &p : points) {
    double best = 1e30;
    for (const std::array<P3, 3> &t : triangles) {
      /* A triangle whose first corner is far away can't be the closest: no side is longer than 6 cells. */
      const P3 to = minus(t[0], p);
      if (dot(to, to) < 64) {
        best = std::min(best, distance_to_triangle(p, t));
      }
    }
    out.push_back(best);
  }
  std::sort(out.begin(), out.end());
  return out;
}

double at_share(const std::vector<double> &sorted, double share)
{
  return sorted[size_t(share * double(sorted.size() - 1))];
}

/** @p build: adds the shape and the points of its edges. At least 99 % of the points must be as close to the surface as
 * @p limit, and half a step of the grid. */
template <typename Build> void check_edges(const char *name, double steps, double limit, Build build)
{
  std::vector<double> all, safe_all;
  for (int number = 0; number < 4; number++) {
    Placed shape(number);
    build(shape);
    Model model;
    test_assert(!model.build(shape.f));
    MeshOptions options{{-16, -16, -16}, {16, 16, 16}, 1};
    options.meters_per_unit = steps / 8192;
    options.find_small = false;
    TriangleMesh mesh;
    Pieces pieces;
    MeshReport report;
    MeshFault fault;
    const bool ok = make_mesh(model, options, mesh, pieces, report, fault);
    test_assert(ok && report.dropped_pieces == 0);
    const std::vector<double> found = distances(shape.edge, mesh, [&](const GridPoint &p) {
      return P3{double(p[0].raw) / steps, double(p[1].raw) / steps, double(p[2].raw) / steps};
    });
    all.insert(all.end(), found.begin(), found.end());

    /* With each vertex in its cell the edges are jagged, so this test would notice if that came back. */
    ContourMesh exact, safe;
    test_assert(make_contour(model, options, exact, safe, report, fault));
    const std::vector<double> jagged = distances(shape.edge, safe, [&](const CellPoint &p) {
      const double first = -16 - 1.5037; /* grid_origin() */
      return P3{first + p.at[0], first + p.at[1], first + p.at[2]};
    });
    safe_all.insert(safe_all.end(), jagged.begin(), jagged.end());
    /* Not always one: the grid can cut off the tip of a narrow corner, before any vertex has a place. */
    Pieces before;
    find_pieces(safe, before);
    test_assert(pieces.list.size() == before.list.size());
  }
  std::sort(all.begin(), all.end());
  std::sort(safe_all.begin(), safe_all.end());
  const double found = at_share(all, 0.99), jagged = at_share(safe_all, 0.99);
  printf("%s, %g steps in a cell: 99 %% of the edges within %.3f cells, all within %.3f. In their cells: %.3f\n", name,
         steps, found, all.back(), jagged);
  test_assert(found <= limit + 0.5 / steps);
  test_assert(jagged > 0.2);
}

void test_sharp_edges()
{
  const auto box = [](Placed &s) {
    s.box({0, 0, 0}, {9, 6, 7});
    s.prism({{-9, -6}, {9, -6}, {9, 6}, {-9, 6}}, 7);
  };
  for (const double steps : {80.0, 6.0}) {
    check_edges("box", steps, 0.05, box);
  }
  check_edges("L", 80, 0.05, [](Placed &s) {
    const int32_t whole = s.box({0, 0, 0}, {8, 8, 7});
    s.cut(whole, s.box({8, 8, 0}, {8, 8, 20}));
    s.prism({{-8, -8}, {8, -8}, {8, 0}, {0, 0}, {0, 8}, {-8, 8}}, 7);
  });
  check_edges("wedge of 62 degrees", 80, 0.05, [](Placed &s) {
    const double half = 31 * 3.14159265358979323846 / 180, c = 8 * std::cos(half), d = 16 * std::sin(half);
    /* The sides go from -c, 0 to c, -d and c, d. */
    const int32_t part[2] = {s.f.add(Op::mul, s.f.add(Op::add, s.axis[0], s.f.constant(c)), s.f.constant(-std::sin(half))),
                             s.f.add(Op::mul, s.f.add(Op::abs, s.axis[1]), s.f.constant(std::cos(half)))};
    const int32_t sides = s.f.add(Op::add, part[0], part[1]), end = s.f.add(Op::sub, s.axis[0], s.f.constant(c)),
                  flat = s.f.add(Op::sub, s.f.add(Op::abs, s.axis[2]), s.f.constant(8));
    s.f.add(Op::max, s.f.add(Op::max, sides, end), flat);
    s.prism({{-c, 0}, {c, -d}, {c, d}}, 8);
  });
  check_edges("cylinder", 80, 0.05, [](Placed &s) {
    s.cylinder(6, 14);
    s.circle(6, 7);
    s.circle(6, -7);
  });
  /* A chord of the circle that is a cell long is 0.04 cells inside it. */
  check_edges("bore", 80, 0.08, [](Placed &s) {
    const int32_t whole = s.box({0, 0, 0}, {8, 8, 5});
    s.cut(whole, s.cylinder(3, 40));
    s.circle(3, 5);
    s.circle(3, -5);
  });
}

} // namespace

int main()
{
  const size_t baseline = litestl::alloc::getMemorySize();
  test_sharp_edges();
  test_assert(litestl::alloc::getMemorySize() == baseline);
  return test_end();
}
