/* implicit/mesh: from a model to a closed mesh, before the rounding (plan 2026-12-30-implicit-mesher, steps 1 to 4).
 *
 * data/implicit/mesh has test shapes, and what the prototype makes of them. Both come from
 * docs/plans/2026-12-29-implicit-experiment-data/prototype/mesh_reference.py. */

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>

#include "litestl/tests/test_harness.h"
#include "support/implicit_mesh_check.h"
#include "support/implicit_model.h"
#include "support/implicit_random.h"
#include "ubertopo/implicit/mesh/contour.h"
#include "ubertopo/implicit/mesh/cycles.h"

using namespace implicit_test;
using litestl::test::FailureLog;
using namespace ubertopo::implicit;
using Kind = MeshFault::Kind;

test_init;

namespace {

struct Result {
  ContourMesh mesh;
  MeshReport report;
  MeshFault fault;
};

/** A space of @p size around the origin on each axis. */
MeshOptions options_for(double size, double cell)
{
  return {{-size, -size, -size}, {size, size, size}, cell};
}

/** Meshes the formula's root. The fault is reported only in the result. */
Result mesh_of(const Formula &formula, const MeshOptions &options)
{
  Model model;
  test_assert(!model.build(formula));
  Result r;
  const bool ok = make_contour(model, options, r.mesh, r.report, r.fault);
  test_assert(ok == !r.fault);
  test_assert(ok || r.mesh.vertices.size() + r.mesh.triangle_count() == 0);
  return r;
}

template <typename T> bool same_bytes(const Vector<T> &a, const Vector<T> &b)
{
  return a.size() == b.size() && memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0;
}
bool same_bytes(const ContourMesh &a, const ContourMesh &b)
{
  return same_bytes(a.vertices, b.vertices) && same_bytes(a.corners, b.corners) &&
         same_bytes(a.vertex_keys, b.vertex_keys) && same_bytes(a.face_keys, b.face_keys) &&
         same_bytes(a.owner, b.owner);
}

bool all_different(const Vector<uint64_t> &keys)
{
  Vector<uint64_t> sorted = keys;
  std::sort(sorted.data(), sorted.data() + sorted.size());
  return std::adjacent_find(sorted.data(), sorted.data() + sorted.size()) == sorted.data() + sorted.size();
}

/** The distance of a vertex from a point that is given in the model's units, in cells. */
double cells_from(const MeshOptions &options, const CellPoint &v, double x, double y, double z)
{
  const double p[3] = {x, y, z};
  double sum = 0;
  for (int a = 0; a < 3; a++) {
    const double d = v.at[a] - (p[a] - grid_origin(options.lo[a], options.cell)) / options.cell;
    sum += d * d;
  }
  return std::sqrt(sum);
}

/** A ball around x, y, z. */
int32_t add_ball(Formula &f, double x, double y, double z, double r)
{
  const int32_t a = f.add(Op::sub, f.add(Op::x), f.constant(x)), b = f.add(Op::sub, f.add(Op::y), f.constant(y)),
                c = f.add(Op::sub, f.add(Op::z), f.constant(z));
  return f.add(Op::sphere, a, b, c, {&r, 1});
}
Formula ball(double r)
{
  Formula f;
  add_ball(f, 0, 0, 0, r);
  return f;
}

/* ---- cycles ---- */

/** The rule stated a second time: walks from side to side over the faces. False if the table differs. */
bool cycles_follow_rule(int signs, int joined)
{
  const auto inside = [&](int corner) { return bool(signs >> corner & 1); };
  const auto ends = [](int side, int end) { return kCellSides[side].corner | end << kCellSides[side].axis; };
  const auto on_face = [&](int side, int face) {
    return (ends(side, 0) >> face / 2 & 1) == face % 2 && (ends(side, 1) >> face / 2 & 1) == face % 2;
  };
  const auto crossed = [&](int side) { return inside(ends(side, 0)) != inside(ends(side, 1)); };
  /* The side to which the surface goes on this face. With four crossed sides that is the one that shares the corner
   * that is cut off: an inside corner, or an outside corner if the inside corners are joined. */
  const auto partner = [&](int side, int face) {
    int others[3], count = 0;
    for (int s = 0; s < 12; s++) {
      if (s != side && on_face(s, face) && crossed(s)) {
        others[count++] = s;
      }
    }
    if (count == 1) {
      return others[0];
    }
    const bool cut_off = !(joined >> face & 1);
    const int corner = inside(ends(side, 0)) == cut_off ? ends(side, 0) : ends(side, 1);
    for (const int s : others) {
      if (ends(s, 0) == corner || ends(s, 1) == corner) {
        return s;
      }
    }
    return -1;
  };

  const CellCycles &found = cell_cycles(uint8_t(signs), uint8_t(joined));
  int cycle[12], count = 0, twice = 0;
  for (int side = 0; side < 12; side++) {
    cycle[side] = -1;
  }
  for (int first = 0; first < 12; first++) {
    if (!crossed(first) || cycle[first] >= 0) {
      continue;
    }
    int passed[6] = {};
    int side = first, from = -1; /* the face it came over */
    do {
      cycle[side] = count;
      int face = 0;
      while (face == from || !on_face(side, face)) {
        face++;
      }
      twice |= int(++passed[face] == 2) << face;
      side = partner(side, face);
      from = face;
    } while (side != first);
    count++;
  }
  bool same = found.count == count && found.passed_twice == twice;
  for (int side = 0; side < 12; side++) {
    same = same && found.cycle[side] == cycle[side];
  }
  return same;
}

void test_cycles()
{
  FailureLog log("cycles");
  for (int i = 0; i < 256 * 64; i++) {
    log.count_case();
    log.check(cycles_follow_rule(i / 64, i % 64), [&] { fprintf(stderr, "signs %d, joined %d", i / 64, i % 64); });
  }

  /* join_faces() relies on this: from cells without joined faces only cells with at most one face that is passed twice
   * are reached, joining it gives one more cycle, and no face is passed twice after it was joined. */
  int with_joins = 0;
  for (int signs = 0; signs < 256; signs++) {
    int joined = 0;
    while (true) {
      const CellCycles &c = cell_cycles(uint8_t(signs), uint8_t(joined));
      if (!c.passed_twice) {
        break;
      }
      with_joins += joined == 0;
      const int next = joined | c.passed_twice;
      log.count_case();
      const bool right = std::popcount(c.passed_twice) == 1 && next != joined &&
                         cell_cycles(uint8_t(signs), uint8_t(next)).count == c.count + 1;
      log.check(right, [&] { fprintf(stderr, "joins: signs %d, joined %d", signs, joined); });
      if (!right) {
        break;
      }
      joined = next;
    }
  }
  test_assert(with_joins == 36);
  test_assert(log.finish());
}

/* ---- the solver ---- */

void test_solve_planes()
{
  FailureLog log("solve_planes");
  Random r(3);
  for (int round = 0; round < 2000; round++) {
    /* Planes through one point, with 1, 2 or 3 different directions. The nearest one to 0 has no part along others. */
    double direction[3][3], point[3], m[3][3] = {}, right[3] = {}, y[3];
    const int count = 1 + round % 3;
    for (auto &d : direction) {
      double length = 0;
      do {
        for (double &a : d) {
          a = r.between(-1, 1);
        }
        length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
      } while (length < 0.1);
      for (double &a : d) {
        a /= length;
      }
    }
    for (double &a : point) {
      a = r.between(-1, 1);
    }
    for (int i = 0; i < count; i++) {
      const double *n = direction[i];
      const double d = n[0] * point[0] + n[1] * point[1] + n[2] * point[2];
      for (int a = 0; a < 3; a++) {
        right[a] += n[a] * d;
        for (int b = 0; b < 3; b++) {
          m[a][b] += n[a] * n[b];
        }
      }
    }
    solve_planes(m, right, y);
    double off = 0;
    if (count == 1) {
      /* The foot of the perpendicular */
      const double d = right[0] * direction[0][0] + right[1] * direction[0][1] + right[2] * direction[0][2];
      for (int a = 0; a < 3; a++) {
        off = std::max(off, std::fabs(y[a] - d * direction[0][a]));
      }
    }
    else {
      const double(&u)[3] = direction[0], (&v)[3] = direction[1], (&w)[3] = direction[2];
      const double n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
      const double cosine = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
      const double volume = n[0] * w[0] + n[1] * w[1] + n[2] * w[2];
      if (count == 2 ? 1 - std::fabs(cosine) < 0.15 : std::fabs(volume) < 0.6) {
        continue; /* an eigenvalue could be below the limit */
      }
      for (int i = 0; i < count; i++) {
        const double *d = direction[i];
        off = std::max(off, std::fabs((y[0] - point[0]) * d[0] + (y[1] - point[1]) * d[1] + (y[2] - point[2]) * d[2]));
      }
      if (count == 2) {
        off = std::max(off, std::fabs(y[0] * n[0] + y[1] * n[1] + y[2] * n[2]));
      }
    }
    log.count_case();
    log.check(off < 1e-13, [&] { fprintf(stderr, "round %d: off by %g", round, off); });
  }
  /* Two planes at 5 degrees: the direction along which they hardly differ is left out. */
  const double c = 0.9961946980917455, s = 0.08715574274765817, y0 = 0.3;
  const double m[3][3] = {{1 + c * c, c * s, 0}, {c * s, s * s, 0}, {0, 0, 0}};
  const double right[3] = {c * s * y0, s * s * y0, 0}; /* they meet at (0, 0.3) */
  double y[3];
  solve_planes(m, right, y);
  test_assert(std::fabs(y[1]) < 0.01 && std::fabs(y[0]) < 0.02);
  const double none[3][3] = {}, zero[3] = {};
  solve_planes(none, zero, y);
  test_assert(y[0] == 0 && y[1] == 0 && y[2] == 0);
  test_assert(log.finish());
}

/* ---- the prototype ---- */

uint64_t mixed(uint64_t a)
{
  a = (a ^ a >> 30) * 0xbf58476d1ce4e5b9u;
  a = (a ^ a >> 27) * 0x94d049bb133111ebu;
  return a ^ a >> 31;
}

/** Of the triangles as cycles of keys. Their order doesn't matter, and neither does the corner that is first. */
uint64_t checksum(const ContourMesh &mesh)
{
  uint64_t sum = 0;
  for (int t = 0; t < int(mesh.triangle_count()); t++) {
    uint64_t key[3];
    for (int i = 0; i < 3; i++) {
      key[i] = mesh.vertex_keys[int(mesh.corners[3 * t + i])];
    }
    const int first = int(std::min_element(key, key + 3) - key);
    uint64_t total = 0;
    for (int i = 0; i < 3; i++) {
      total = mixed(total + key[(first + i) % 3]);
    }
    sum += total;
  }
  return sum;
}

/** Meshes with different numbers of threads and checks what holds for every mesh. */
Result mesh_model(const ModelFile &file)
{
  MeshOptions options;
  std::copy(file.lo, file.lo + 3, options.lo);
  std::copy(file.hi, file.hi + 3, options.hi);
  options.cell = file.cell;
  Result one = mesh_of(file.formula, options);
  test_assert(!one.fault);
  for (const int threads : {2, 4, 7}) {
    options.threads = threads;
    const Result many = mesh_of(file.formula, options);
    test_assert(same_bytes(one.mesh, many.mesh));
    test_assert(one.report.cut_off_at_box == many.report.cut_off_at_box);
  }
  test_assert(topology(one.mesh).manifold());
  test_assert(all_different(one.mesh.vertex_keys) && all_different(one.mesh.face_keys));
  return one;
}

void test_against_prototype()
{
  FILE *file = fopen(UT_IMPLICIT_DATA_DIR "/mesh/expected.txt", "rb");
  test_assert(file != nullptr);
  if (!file) {
    return;
  }
  char name[64];
  long long vertices, triangles;
  int joined, shapes = 0;
  unsigned long long sum;
  while (fscanf(file, "%63s %lld %lld %d %llx", name, &vertices, &triangles, &joined, &sum) == 5) {
    ModelFile model;
    test_assert(read_model(UT_IMPLICIT_DATA_DIR "/mesh", name, model));
    const Result r = mesh_model(model);
    printf("%s: %zu vertices, %zu triangles\n", name, r.mesh.vertices.size(), r.mesh.triangle_count());
    test_assert(int64_t(r.mesh.vertices.size()) == vertices && int64_t(r.mesh.triangle_count()) == triangles);
    /* The prototype splits one quad of the wedge and two of the touching boxes along the other diagonal. Three corners
     * of these quads lie on a straight edge of the shape, so one diagonal gives a triangle without area, and only
     * rounding decides whether that triangle looks folded. */
    const uint64_t expected = model.name == "wedge"          ? 0xcac87f411c35c809u :
                              model.name == "touching_boxes" ? 0xfd312578c9766c5fu :
                                                               sum;
    test_assert(checksum(r.mesh) == expected);
    test_assert(r.report.cut_off_at_box == (model.name == "noise"));
    double worst = 0;
    for (int i = 0; i < 12; i++) {
      unsigned long long key;
      double at[3];
      test_assert(fscanf(file, "%llx %lf %lf %lf", &key, at, at + 1, at + 2) == 4);
      const int v = r.mesh.vertex_keys.index_of(key);
      test_assert(v >= 0);
      for (int a = 0; a < 3 && v >= 0; a++) {
        worst = std::max(worst, std::fabs(r.mesh.vertices[v].at[a] - at[a]));
      }
    }
    test_assert(worst < 1e-6);
    shapes++;
  }
  fclose(file);
  test_assert(shapes == 8);
}

/** A model of the experiment, which has more cubes than the shapes. The numbers come from the prototype too. */
void test_model()
{
  ModelFile model;
  test_assert(read_model(UT_IMPLICIT_DATA_DIR, "q6C", model));
  const Result r = mesh_model(model);
  test_assert(r.mesh.vertices.size() == 28148 && r.mesh.triangle_count() == 56304);
  test_assert(checksum(r.mesh) == 0xaecd9d60c74c7c5au);
}

/* ---- shapes whose result is known ---- */

void test_known_shapes()
{
  const double cell = 0.05, pi = 3.14159265358979323846;
  {
    Formula f;
    const double sizes[5] = {1.0, 0.7, 0.4, 0, 0};
    f.add(Op::box, f.add(Op::x), f.add(Op::y), f.add(Op::z), sizes);
    const Result r = mesh_of(f, options_for(0.8, cell));
    const Topology t = topology(r.mesh);
    test_assert(t.manifold() && t.pieces == 1 && t.euler == 2 && !r.report.cut_off_at_box);
    test_assert(std::fabs(volume(r.mesh) - 1.0 * 0.7 * 0.4 / (cell * cell * cell)) < 1e-3);
    test_assert(r.mesh.owner.size() == r.mesh.triangle_count() && r.mesh.owner[0] == -1);
  }
  {
    const MeshOptions options = options_for(0.8, cell);
    const Result r = mesh_of(ball(0.6), options);
    const Topology t = topology(r.mesh);
    test_assert(t.manifold() && t.pieces == 1 && t.euler == 2);
    const double full = 4 * pi / 3 * std::pow(0.6 / cell, 3);
    test_assert(std::fabs(volume(r.mesh) / full - 1) < 0.01);
    double worst = 0;
    for (const CellPoint &v : r.mesh.vertices) {
      worst = std::max(worst, std::fabs(cells_from(options, v, 0, 0, 0) - 0.6 / cell));
    }
    test_assert(worst < 0.05);
  }
  {
    Formula f;
    const int32_t outer = add_ball(f, 0, 0, 0, 0.6), inner = add_ball(f, 0, 0, 0, 0.3);
    f.add(Op::max, outer, f.add(Op::sub, f.constant(0), inner));
    const Result r = mesh_of(f, options_for(0.8, cell));
    const Topology t = topology(r.mesh);
    test_assert(t.manifold() && t.pieces == 2 && t.euler == 4);
    const double full = 4 * pi / 3 * (std::pow(0.6 / cell, 3) - std::pow(0.3 / cell, 3));
    test_assert(std::fabs(volume(r.mesh) / full - 1) < 0.01);
  }
}

/** All faces lie exactly on grid points, where the value is 0. */
void test_zero_at_grid_points()
{
  Formula f;
  const double sizes[5] = {1, 0.5, 0.25, 0, 0};
  f.add(Op::box, f.add(Op::x), f.add(Op::y), f.add(Op::z), sizes);
  MeshOptions options;
  options.cell = 1.0 / 32;
  for (int a = 0; a < 3; a++) {
    options.lo[a] = -20.0 / 32 + 1.5037 / 32;
    options.hi[a] = 0.6;
    test_assert(grid_origin(options.lo[a], options.cell) == -20.0 / 32);
  }
  const Result r = mesh_of(f, options);
  const Topology t = topology(r.mesh);
  test_assert(t.manifold() && t.pieces == 1 && t.euler == 2);
  /* Each face is moved in by the 2 % that vertices keep from the border of a cell. */
  test_assert(std::fabs(volume(r.mesh) - 31.96 * 15.96 * 7.96) < 1e-3);
}

/** Values of any size give the same surface, also where the two sides differ a lot. */
void test_value_sizes()
{
  const double cell = 0.1;
  const MeshOptions options = options_for(0.8, cell);
  for (const double factor : {1e-9, 1.0, 1e6, 1e9, 1e200}) {
    Formula f;
    const double sizes[5] = {1, 1, 1, 0, 0};
    const int32_t box = f.add(Op::box, f.add(Op::x), f.add(Op::y), f.add(Op::z), sizes);
    f.add(Op::mul, box, f.constant(factor));
    const Result r = mesh_of(f, options);
    test_assert(topology(r.mesh).manifold() && std::fabs(volume(r.mesh) - 1000) < 1e-3);
  }
  for (const double outside : {1.0, 1e6, 1e9, 1e300}) {
    /* A ball that ends at z = 0.03, where the value jumps */
    Formula f = ball(0.6);
    const int32_t inside = f.root, z = f.add(Op::z);
    f.add(Op::where, f.add(Op::less, z, f.constant(0.03)), f.constant(outside), inside);
    const Result r = mesh_of(f, options);
    double lowest = 1;
    for (const CellPoint &v : r.mesh.vertices) {
      lowest = std::min(lowest, grid_origin(-0.8, cell) + v.at[2] * cell);
    }
    test_assert(topology(r.mesh).manifold() && std::fabs(lowest - 0.03) < 1e-6);
  }
}

/** A ridge right beside a block. The slope at the block's border needs a point on the other side of the ridge, where the
 * block's own shorter graph must still be right. So the result is the same as for a ridge within a block. */
void test_ridge_between_blocks()
{
  const double cell = 0.0625;
  const double ridge = grid_origin(-0.5, cell) + (8 - 5e-5) * cell; /* slopes need points 1e-4 cells away */
  Formula f;
  const int32_t x = f.add(Op::sub, f.add(Op::x), f.constant(ridge)), slope = f.add(Op::mul, x, f.constant(0.7)),
                z = f.add(Op::sub, f.add(Op::z), f.constant(0.02));
  const int32_t is_left = f.add(Op::less, x, f.constant(0));
  f.add(Op::where, is_left, f.add(Op::sub, z, slope), f.add(Op::add, z, slope));
  std::vector<std::vector<CellPoint>> near;
  for (int shift = 0; shift < 4; shift++) {
    MeshOptions options = options_for(0.5, cell);
    options.lo[0] -= shift * cell;
    const Result r = mesh_of(f, options);
    test_assert(topology(r.mesh).manifold());
    near.emplace_back();
    for (CellPoint v : r.mesh.vertices) {
      v.at[0] -= shift;
      if (std::fabs(v.at[0] - 8) < 1.5 && v.at[1] > 4 && v.at[1] < 12 && v.at[2] > 4) {
        near.back().push_back(v);
      }
    }
    std::sort(near.back().begin(), near.back().end(), [](const CellPoint &a, const CellPoint &b) {
      return std::lexicographical_compare(a.at, a.at + 3, b.at, b.at + 3,
                                          [](double p, double q) { return p < q - 1e-6; });
    });
    test_assert(near.back().size() >= 16 && near.back().size() == near[0].size());
    for (size_t i = 0; i < std::min(near[0].size(), near.back().size()); i++) {
      for (int a = 0; a < 3; a++) {
        test_assert(std::fabs(near.back()[i].at[a] - near[0][i].at[a]) < 1e-6);
      }
    }
  }
}

/* ---- the space ---- */

void test_cut_off()
{
  const double cell = 0.05;
  const MeshOptions options = options_for(0.5, cell);
  {
    /* A ball of 0.6 in a box of 0.5 loses six caps. */
    const Result r = mesh_of(ball(0.6), options);
    const Topology t = topology(r.mesh);
    test_assert(!r.fault && r.report.cut_off_at_box && t.manifold() && t.pieces == 1 && t.euler == 2);
    const double pi = 3.14159265358979323846, height = 0.1, cap = pi * height * height * (3 * 0.6 - height) / 3;
    const double full = (4 * pi / 3 * 0.6 * 0.6 * 0.6 - 6 * cap) / (cell * cell * cell);
    test_assert(std::fabs(volume(r.mesh) / full - 1) < 0.01);
    for (const CellPoint &v : r.mesh.vertices) {
      for (const double a : v.at) {
        test_assert(a > 1.5037 - 0.05 && a < 1.5037 + 20 + 0.05);
      }
    }
  }
  /* Exactly as large as its space, or a bit smaller: nothing is cut off. */
  for (const double size : {1.0, 0.98}) {
    Formula f;
    const double sizes[5] = {size, size, size, 0, 0};
    f.add(Op::box, f.add(Op::x), f.add(Op::y), f.add(Op::z), sizes);
    const Result r = mesh_of(f, options);
    test_assert(!r.report.cut_off_at_box && topology(r.mesh).manifold());
    test_assert(std::fabs(volume(r.mesh) - std::pow(size / cell, 3)) < 1e-3);
  }
  {
    /* The same beside the origin, where the model and the space round their distances differently */
    Formula f;
    const double sizes[5] = {0.4, 0.4, 0.4, 0, 0};
    f.add(Op::box, f.add(Op::sub, f.add(Op::x), f.constant(0.1)), f.add(Op::sub, f.add(Op::y), f.constant(0.3)),
          f.add(Op::sub, f.add(Op::z), f.constant(0.7)), sizes);
    const Result r = mesh_of(f, {{-0.1, 0.1, 0.5}, {0.3, 0.5, 0.9}, 0.03});
    test_assert(!r.fault && !r.report.cut_off_at_box && topology(r.mesh).manifold());
  }
  {
    /* Everything is inside: the space itself */
    Formula f;
    f.constant(-1);
    const Result r = mesh_of(f, options);
    test_assert(r.report.cut_off_at_box && topology(r.mesh).manifold());
    test_assert(std::fabs(volume(r.mesh) - 20.0 * 20 * 20) < 1e-3);
  }
  {
    /* sqrt(x + 0.5) - 0.8 has no value left of the space, and none is needed there. It is cut off at all sides but one,
     * which is at x = 0.14. */
    Formula f;
    f.add(Op::sub, f.add(Op::sqrt, f.add(Op::add, f.add(Op::x), f.constant(0.5))), f.constant(0.8));
    const Result r = mesh_of(f, options);
    test_assert(!r.fault && r.report.cut_off_at_box && topology(r.mesh).manifold());
    test_assert(std::fabs(volume(r.mesh) - 0.64 / cell * 20 * 20) < 1e-2);
  }
}

/* ---- values that aren't finite, or aren't numbers ---- */

/** 1e300 squared */
int32_t add_infinity(Formula &f)
{
  const int32_t big = f.add(Op::exp, f.constant(700));
  return f.add(Op::mul, big, big);
}

void test_infinite_values()
{
  /* A ball whose value is infinite outside, inside, or both. The crossing points must still be right. There are no
   * slopes, so each vertex is the mean of its crossing points. That lies less than 0.05 cells below the ball. */
  const MeshOptions options = options_for(0.8, 0.05);
  const Result finite = mesh_of(ball(0.6), options);
  for (int infinite = 1; infinite < 4; infinite++) {
    Formula f;
    const int32_t d = add_ball(f, 0, 0, 0, 0.6), big = add_infinity(f);
    const int32_t minus = f.add(Op::sub, f.constant(0), big);
    const int32_t outside = infinite & 1 ? big : d, inside = infinite & 2 ? minus : d;
    f.add(Op::where, f.add(Op::less, d, f.constant(0)), inside, outside);
    const Result r = mesh_of(f, options);
    test_assert(!r.fault && topology(r.mesh).manifold());
    test_assert(same_bytes(r.mesh.vertex_keys, finite.mesh.vertex_keys));
    double worst = 0;
    for (const CellPoint &v : r.mesh.vertices) {
      worst = std::max(worst, std::fabs(cells_from(options, v, 0, 0, 0) - 12));
    }
    printf("infinite values %d: vertices at most %.3f cells away\n", infinite, worst);
    test_assert(worst < 0.05);
  }
}

/** Where x is closer to @p at than @p width, @p value isn't a number. */
int32_t add_gap(Formula &f, int32_t value, double at, double width)
{
  const int32_t big = add_infinity(f), nothing = f.add(Op::sub, big, big);
  const int32_t off = f.add(Op::abs, f.add(Op::sub, f.add(Op::x), f.constant(at)));
  return f.add(Op::where, f.add(Op::less, off, f.constant(width)), nothing, value);
}

void test_not_a_number()
{
  MeshOptions options = options_for(0.8, 0.05);
  const auto check = [&](const Formula &f, double at, double width) {
    options.threads = 1;
    const Result one = mesh_of(f, options);
    test_assert(one.fault.kind == Kind::not_a_number);
    test_assert(std::fabs(one.fault.at[0] - at) < width);
    test_assert(std::fabs(one.fault.at[1]) <= 0.8 && std::fabs(one.fault.at[2]) <= 0.8);
    for (int round = 0; round < 5; round++) {
      options.threads = 4;
      const Result many = mesh_of(f, options);
      test_assert(one.fault == many.fault);
    }
  };
  {
    /* At grid corners */
    Formula f;
    add_gap(f, add_ball(f, 0, 0, 0, 0.6), 0.2, 0.06);
    check(f, 0.2, 0.06);
  }
  {
    /* Only between grid corners, at a wall x = 0.21: found in the search for its crossing points. */
    Formula f;
    const int32_t wall = f.add(Op::sub, f.add(Op::x), f.constant(0.21));
    add_gap(f, wall, 0.21, 1e-4);
    check(f, 0.21, 1e-4);
  }
  {
    /* Outside the space nothing is asked for. */
    Formula f;
    add_gap(f, add_ball(f, 0, 0, 0, 0.6), 0.9, 0.09);
    test_assert(!mesh_of(f, options).fault);
  }
}

/* ---- limits ---- */

void test_limits()
{
  const auto kind = [](const MeshOptions &options) { return mesh_of(ball(0.6), options).fault.kind; };
  const auto with = [](double size, double cell, double meters) {
    MeshOptions o = options_for(size, cell);
    o.meters_per_unit = meters;
    return o;
  };
  const double step = 1.0 / 8192;
  test_assert(kind(with(0.8, 0.05, 6 * step / 0.05)) == Kind::none);
  test_assert(kind(with(0.8, 0.05, 5.99 * step / 0.05)) == Kind::cell_too_small);
  test_assert(kind(with(0.8, 0.05, 160)) == Kind::none);
  test_assert(kind(with(0.8, 0.05, 160.1)) == Kind::cell_too_large);
  test_assert(kind(with(0.8, 0, 1)) == Kind::cell_too_small);
  test_assert(kind(with(0.8, -1, 1)) == Kind::cell_too_small);
  test_assert(kind(with(0.8, std::numeric_limits<double>::quiet_NaN(), 1)) == Kind::cell_too_small);
  test_assert(kind(with(0.8, -0.05, -1)) == Kind::cell_too_small);
  test_assert(kind(with(0, 0.05, 1)) == Kind::empty_space);
  test_assert(kind(with(std::numeric_limits<double>::infinity(), 0.05, 1)) == Kind::empty_space);
  test_assert(kind(with(std::numeric_limits<double>::quiet_NaN(), 0.05, 1)) == Kind::empty_space);
  test_assert(kind(with(8193, 8, 1)) == Kind::too_far);
  test_assert(kind(with(8000, 8, 1)) == Kind::nothing_there); /* the ball is much smaller than a cell */
  {
    /* 2^20 cells along an axis, and one cube of 32 on the others */
    MeshOptions o = options_for(0.5, 0.05);
    o.lo[0] = -0.05 * (1 << 19);
    o.hi[0] = 0.05 * ((1 << 19) - 10);
    o.meters_per_unit = 0.1;
    test_assert(kind(o) == Kind::none);
    o.hi[0] = 0.05 * ((1 << 19) + 10);
    test_assert(kind(o) == Kind::grid_too_large);
  }
  test_assert(kind(with(130, 0.05, 1)) == Kind::grid_too_large); /* 163^3 cubes */
  {
    Formula f;
    f.constant(1);
    test_assert(mesh_of(f, options_for(0.8, 0.05)).fault.kind == Kind::nothing_there);
  }
  {
    MeshOptions o = options_for(0.8, 0.02);
    o.most_triangles = 3000;
    const Result r = mesh_of(ball(0.6), o);
    test_assert(r.fault.kind == Kind::too_many_triangles && r.fault.cell > o.cell);
    o.threads = 4;
    test_assert(mesh_of(ball(0.6), o).fault.cell == r.fault.cell);
    o.cell = r.fault.cell;
    const Result fits = mesh_of(ball(0.6), o);
    test_assert(!fits.fault && fits.mesh.triangle_count() > 2700);
    o.most_triangles = int64_t(fits.mesh.triangle_count());
    test_assert(!mesh_of(ball(0.6), o).fault);
    o.most_triangles--;
    test_assert(mesh_of(ball(0.6), o).fault.kind == Kind::too_many_triangles);
    for (const int64_t most : {int64_t(1), int64_t(0), int64_t(-10), std::numeric_limits<int64_t>::min()}) {
      o.most_triangles = most;
      const MeshFault fault = mesh_of(ball(0.6), o).fault;
      test_assert(fault.kind == Kind::too_many_triangles && std::isfinite(fault.cell) && fault.cell > o.cell);
    }
  }
  {
    /* 1 / (1000 (y - y) + 1) is 1, but no interval shows it. */
    Formula f;
    const int32_t y = f.add(Op::y);
    const int32_t zero = f.add(Op::mul, f.constant(1000), f.add(Op::sub, y, y));
    f.add(Op::div, f.constant(1), f.add(Op::add, zero, f.constant(1)));
    Model model;
    test_assert(!model.build(f));
    const double lo[3] = {-1, -1, -1}, hi[3] = {1, 1, 1};
    MeshInput input{model, {{-1, -1, -1}, {1, 1, 1}}, {}, 1};
    test_assert(make_grid(lo, hi, 0.05, input.grid));
    /* About 40 * 40 * 40 cells are in the space. */
    const int64_t blocks = int64_t(input.grid.cells[0] / 4) * (input.grid.cells[1] / 4) * (input.grid.cells[2] / 4);
    for (const int threads : {1, 4}) {
      input.threads = threads;
      for (const int64_t most : {blocks, int64_t(1000)}) {
        input.most_blocks = most;
        Crossings crossings;
        MeshFault fault;
        test_assert(!find_crossings(input, 1000, crossings, fault));
        test_assert(fault.kind == (most == blocks ? Kind::nothing_there : Kind::too_many_blocks));
      }
    }
  }
}

/** The smallest cells at the end of the range of a body. */
void test_far_away()
{
  const double step = 1.0 / 8192, cell = 6 * step, r = 8 * cell, middle[3] = {8191.9, -8191.9, 8191.9};
  Formula f;
  add_ball(f, middle[0], middle[1], middle[2], r);
  MeshOptions options;
  options.cell = cell;
  for (int a = 0; a < 3; a++) {
    options.lo[a] = middle[a] - 1.5 * r;
    options.hi[a] = middle[a] + 1.5 * r;
  }
  const Result result = mesh_of(f, options);
  test_assert(!result.fault && topology(result.mesh).manifold());
  double worst = 0;
  for (const CellPoint &v : result.mesh.vertices) {
    worst = std::max(worst, std::fabs(cells_from(options, v, middle[0], middle[1], middle[2]) - 8));
  }
  printf("far away: vertices at most %.3f cells away\n", worst);
  test_assert(worst < 0.1);
}

/* ---- keys ---- */

/** If one of two balls changes, the triangles of the other keep their keys and places. */
void test_keys_stay()
{
  Result r[2];
  for (int i = 0; i < 2; i++) {
    Formula f;
    const int32_t a = add_ball(f, -0.4, 0.1, 0, 0.3), b = add_ball(f, 0.4, 0, 0.1 * i, 0.25 + 0.05 * i);
    f.add(Op::min, a, b);
    r[i] = mesh_of(f, options_for(0.8, 0.04));
    test_assert(!r[i].fault && topology(r[i].mesh).pieces == 2);
  }
  const auto left = [](const ContourMesh &mesh, int triangle, int i) {
    const int v = int(mesh.corners[3 * triangle + i]);
    return mesh.vertices[v].at[0] < 20 ? v : -1; /* the balls are 0 to 17 and 22 to 40 cells from the corner */
  };
  int compared = 0, count[2] = {};
  for (int i = 0; i < 2; i++) {
    for (int t = 0; t < int(r[i].mesh.triangle_count()); t++) {
      count[i] += left(r[i].mesh, t, 0) >= 0;
    }
  }
  for (int t = 0; t < int(r[0].mesh.triangle_count()); t++) {
    if (left(r[0].mesh, t, 0) < 0) {
      continue;
    }
    const int u = r[1].mesh.face_keys.index_of(r[0].mesh.face_keys[t]);
    bool same = u >= 0;
    for (int i = 0; i < 3 && same; i++) {
      const int a = left(r[0].mesh, t, i), b = left(r[1].mesh, u, i);
      same = b >= 0 && r[0].mesh.vertex_keys[a] == r[1].mesh.vertex_keys[b] &&
             memcmp(&r[0].mesh.vertices[a], &r[1].mesh.vertices[b], sizeof(CellPoint)) == 0;
    }
    test_assert(same);
    compared++;
  }
  test_assert(compared > 500 && count[0] == compared && count[1] == compared);
}

} // namespace

int main()
{
  const size_t baseline = litestl::alloc::getMemorySize();
  test_cycles();
  test_solve_planes();
  test_against_prototype();
  test_model();
  test_known_shapes();
  test_zero_at_grid_points();
  test_value_sizes();
  test_ridge_between_blocks();
  test_cut_off();
  test_infinite_values();
  test_not_a_number();
  test_limits();
  test_far_away();
  test_keys_stay();
  test_assert(litestl::alloc::getMemorySize() == baseline);
  return test_end();
}
