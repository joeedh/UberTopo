/* implicit/mesh: finding and repairing the faults of a rounded mesh, and the check of its pieces (plan
 * 2026-12-30-implicit-mesher, steps 5 and 6). */

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>
#include <vector>

#include "litestl/tests/test_harness.h"
#include "support/implicit_meshes.h"
#include "support/topo_fixtures.h"
#include "ubertopo/implicit/mesh/clean.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/validate.h"

using namespace implicit_test;
using namespace ubertopo::implicit;
using litestl::test::cases;
using litestl::test::FailureLog;
using litestl::util::Vector;
using ubertopo::geom::Lattice;
using ubertopo::test::pid;
namespace topo = ubertopo::topo;

test_init;

namespace {

using Row = std::array<int64_t, 3>;

constexpr double kFar = double(1 << 26);

Vector<uint8_t> no_marks(const TriangleMesh &mesh)
{
  Vector<uint8_t> gone;
  gone.resize(mesh.triangle_count());
  std::fill(gone.begin(), gone.end(), uint8_t(0));
  return gone;
}

MeshFaults faults_of(const TriangleMesh &mesh)
{
  topo::TriangleTree tree;
  MeshFaults out;
  find_faults(mesh, no_marks(mesh), tree, out);
  return out;
}

/* ---- two triangles ---- */

Row minus(const Row &a, const Row &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
Row cross(const Row &a, const Row &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
int64_t dot(const Row &a, const Row &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/** Whether some direction has a positive product with all of these, which don't all lie on one line. The directions with
 * no negative product form a cone. Its edges are at right angles to two of the rows, or to one within the rows' plane,
 * and their sum is inside the cone. */
bool on_one_side(const std::vector<Row> &rows)
{
  Row sum = {0, 0, 0};
  const auto add = [&](const Row &w) {
    for (const int64_t sign : {1, -1}) {
      const Row v = {sign * w[0], sign * w[1], sign * w[2]};
      if (std::all_of(rows.begin(), rows.end(), [&](const Row &r) { return dot(v, r) >= 0; })) {
        sum = {sum[0] + v[0], sum[1] + v[1], sum[2] + v[2]};
      }
    }
  };
  for (const Row &a : rows) {
    for (const Row &b : rows) {
      const Row normal = cross(a, b);
      add(normal);
      add(cross(normal, a));
    }
  }
  return std::all_of(rows.begin(), rows.end(), [&](const Row &r) { return dot(sum, r) > 0; });
}

/** What meet_wrongly() should say, from separating planes. @p shared: the first corners are the same. */
bool should_meet(const Row a[3], const Row b[3], int shared)
{
  std::vector<Row> rows;
  if (shared == 2) {
    const Row side = minus(a[1], a[0]);
    const Row n = cross(side, minus(a[2], a[0])), m = cross(side, minus(b[2], a[0]));
    const Row c = cross(n, m);
    return c == Row{0, 0, 0} && dot(n, m) > 0;
  }
  if (shared == 1) { /* the cones from the corner */
    rows = {minus(a[1], a[0]), minus(a[2], a[0]), minus(a[0], b[1]), minus(a[0], b[2])};
  }
  else {
    for (int i = 0; i < 9; i++) {
      rows.push_back(minus(a[i / 3], b[i % 3]));
    }
  }
  return !on_one_side(rows);
}

void test_pairs()
{
  FailureLog log("pairs of triangles");
  SplitMix64 rng(1);
  int met[3] = {0, 0, 0}, tested[3] = {0, 0, 0};
  /* The second time far away, where the products need more than 64 bits. */
  for (const auto &[scale, at] : {std::pair<int64_t, int64_t>{1, 0}, {5592405, 0}, {1, (1 << 26) - 4}}) {
    for (int64_t n = 0; n < cases(60000); n++) {
      const int shared = int(rng.below(3)), size = 1 + int(rng.below(4));
      Row a[3], b[3];
      for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++) {
          a[i][k] = rng.range(-size, size);
          b[i][k] = i < shared ? a[i][k] : rng.range(-size, size);
        }
      }
      const auto triangle = [&](const Row p[3], int turn, uint32_t first) {
        GridPoint at_grid[3];
        uint32_t v[3];
        for (int i = 0; i < 3; i++) {
          const int from = (i + turn) % 3;
          v[i] = from < shared ? uint32_t(from) : first + uint32_t(from);
          for (int k = 0; k < 3; k++) {
            at_grid[i][k] = Lattice(scale * p[from][k] + (k == 1 ? -at : at));
          }
        }
        return GridTriangle(at_grid[0], at_grid[1], at_grid[2], v);
      };
      const GridTriangle s = triangle(a, int(rng.below(3)), 10), t = triangle(b, int(rng.below(3)), 20);
      const Row none = {0, 0, 0};
      log.count_case();
      const bool line_a = cross(minus(a[1], a[0]), minus(a[2], a[0])) == none;
      const bool line_b = cross(minus(b[1], b[0]), minus(b[2], b[0])) == none;
      log.check(s.collapsed == line_a && t.collapsed == line_b, [] { fprintf(stderr, "collapsed"); });
      const bool want = !line_a && !line_b && should_meet(a, b, shared);
      tested[shared]++;
      met[shared] += want;
      log.check(meet_wrongly(s, t) == want && meet_wrongly(t, s) == want,
                [&] { fprintf(stderr, "case %d with %d common corners, should be %d", int(n), shared, want); });
    }
  }
  for (int i = 0; i < 3; i++) { /* the test is worth something only if both answers are common */
    test_assert(met[i] > tested[i] / 100 && met[i] < tested[i] * 9 / 10);
  }
  const GridPoint p[3] = {GridPoint(Lattice(0), Lattice(0), Lattice(0)), GridPoint(Lattice(1), Lattice(0), Lattice(0)),
                          GridPoint(Lattice(0), Lattice(1), Lattice(0))};
  const uint32_t v[3] = {0, 1, 2}, back[3] = {0, 2, 1};
  test_assert(meet_wrongly(GridTriangle(p[0], p[1], p[2], v), GridTriangle(p[0], p[2], p[1], back)));
  test_assert(log.finish());
}

/* ---- faults of a whole mesh ---- */

ContourMesh random_mesh(SplitMix64 &rng, double damage_size)
{
  const auto any = [&](double lo, double hi) { return lo + (hi - lo) * rng.unit(); };
  ContourMesh mesh;
  switch (rng.below(4)) {
    case 0:
      add_ball(mesh, {any(4, 5), any(4, 5), any(4, 5)}, any(1, 3), 2);
      break;
    case 1: /* as thin as two grid steps where a cell has 6 */
      add_sheet(mesh, {any(1, 2), any(1, 2), any(3, 4)}, 4, 3, any(.34, .6), any(0, .4));
      break;
    case 2:
      add_ball(mesh, {4, 4, 4}, 2, 2);
      add_ball(mesh, {8 + any(.1, .4), 4 + any(-.3, .3), 4}, 2, 2);
      break;
    default:
      add_ring(mesh, {5, 5, any(4, 5)}, 3, any(.5, .9), 14);
      break;
  }
  damage(mesh, rng, .3, damage_size);
  return mesh;
}

/** The mesh as a body, or false where a body can't be made of it. */
bool build_body(const TriangleMesh &mesh, topo::Complex<Lattice> &out)
{
  topo::Builder<Lattice> builder;
  for (size_t v = 0; v < size_t(mesh.vertices.size()); v++) {
    builder.vertex(pid(v + 1, 1), mesh.vertices[v]);
  }
  for (size_t t = 0; t < mesh.triangle_count(); t++) {
    const uint32_t *c = &mesh.corners[3 * t];
    builder.face(pid(t + 1, 2), {{c[0], c[1], c[2]}});
  }
  topo::BuildReport report;
  return builder.build(out, report);
}

/** The bad pairs of a mesh against those of bodies, and against a loop over all pairs. */
void test_whole_meshes()
{
  FailureLog log("faults of whole meshes");
  SplitMix64 rng(2);
  int with_pairs = 0, bodies = 0;
  for (int64_t n = 0; n < cases(60); n++) {
    const ContourMesh contour = random_mesh(rng, n % 2 ? .6 : .2);
    TriangleMesh mesh;
    test_assert(round_to_grid(contour, {{100, -kFar + 300, 0}, n % 3 ? 6.0 : 1000.0}, mesh));
    const MeshFaults faults = faults_of(mesh);
    log.count_case();

    std::set<std::pair<uint32_t, uint32_t>> want, got;
    std::set<uint32_t> collapsed;
    const uint32_t count = uint32_t(mesh.triangle_count());
    std::vector<GridTriangle> all;
    for (uint32_t t = 0; t < count; t++) {
      all.push_back(GridTriangle(mesh, t));
      if (all.back().collapsed) {
        collapsed.insert(t);
      }
      for (uint32_t s = 0; s < t; s++) {
        if (meet_wrongly(all[s], all[t])) {
          want.insert({s, t});
        }
      }
    }
    for (const BadPair &p : faults.pairs) {
      got.insert({p.first, p.second});
    }
    log.check(got == want && got.size() == size_t(faults.pairs.size()) &&
                  collapsed == std::set<uint32_t>(faults.collapsed.begin(), faults.collapsed.end()),
              [&] { fprintf(stderr, "mesh %d: another result than all pairs one by one", int(n)); });
    with_pairs += got.size() != 0;

    topo::Complex<Lattice> body;
    if (faults.collapsed.size() || !build_body(mesh, body)) {
      continue;
    }
    bodies++;
    const topo::ValidationReport report = topo::validate(body, topo::ValidateLevel::Global, topo::CrossingRule::Never);
    std::set<std::pair<uint32_t, uint32_t>> crossing;
    for (const topo::ValidationIssue &i : report.issues) {
      if (i.code == topo::ValidateCode::FaceIntersection) {
        crossing.insert({i.index, i.other_face});
      }
    }
    log.check(report.total == report.count(topo::ValidateCode::FaceIntersection) && crossing == got, [&] {
      fprintf(stderr, "mesh %d: %d pairs, but topo::validate finds %d", int(n), int(got.size()), int(crossing.size()));
    });
  }
  test_assert(with_pairs > cases(60) / 4 && bodies > cases(60) / 4);
  test_assert(log.finish());
}

/* ---- the repair ---- */

/** Checks a repaired mesh against the rounded one, by the keys. */
void check_result(FailureLog &log, int n, const TriangleMesh &before, const TriangleMesh &after, double cell)
{
  const auto fail = [&](const char *what) {
    return [n, what] { fprintf(stderr, "mesh %d: %s", n, what); };
  };
  const MeshFaults faults = faults_of(after);
  log.check(faults.none(), fail("there are faults left"));

  const auto place = [](const Vector<uint64_t> &keys, uint64_t key) {
    return size_t(std::lower_bound(keys.begin(), keys.end(), key) - keys.begin());
  };
  bool right = after.vertices.size() == after.vertex_keys.size() && after.face_keys.size() == after.triangle_count() &&
               after.owner.size() == after.triangle_count();
  bool near = true;
  const auto close = [&](const GridPoint &p, const GridPoint &q) {
    double sum = 0;
    for (int k = 0; k < 3; k++) {
      sum += double((p[k].raw - q[k].raw) * (p[k].raw - q[k].raw));
    }
    return sum <= cell * cell / 4;
  };
  for (size_t v = 0; right && v < size_t(after.vertices.size()); v++) {
    const size_t old = place(before.vertex_keys, after.vertex_keys[v]);
    right = old < size_t(before.vertices.size()) && before.vertex_keys[old] == after.vertex_keys[v] &&
            (v == 0 || after.vertex_keys[v - 1] < after.vertex_keys[v]);
    near = near && right && close(after.vertices[v], before.vertices[old]);
  }
  for (size_t t = 0; right && t < after.triangle_count(); t++) {
    const size_t old = place(before.face_keys, after.face_keys[t]);
    right = old < before.triangle_count() && before.face_keys[old] == after.face_keys[t] &&
            before.owner[old] == after.owner[t] && (t == 0 || after.face_keys[t - 1] < after.face_keys[t]);
    for (int i = 0; right && i < 3; i++) { /* also what was joined to another vertex stays near its place */
      near = near && close(after.vertices[after.corners[3 * t + i]], before.vertices[before.corners[3 * old + i]]);
    }
  }
  log.check(right, fail("keys or owners are wrong"));
  log.check(near, fail("a vertex is further than half a cell from its place"));
}

void test_random_repairs()
{
  FailureLog log("random repairs");
  SplitMix64 rng(3);
  int faulty = 0, moved = 0, joined = 0, refused = 0;
  /* Cells of 6 and of 2^16 steps, at the origin and at the limits of the coordinates. */
  const CellGrid grids[4] = {{{0, 0, 0}, 6},
                             {{kFar - 72, -kFar, kFar - 90}, 6},
                             {{kFar - 12 * 65536, -kFar, kFar - 12 * 65536}, 65536},
                             {{1e6 + .3, 7.1, -3e5}, 11.3}};
  for (int64_t n = 0; n < cases(800); n++) {
    const CellGrid &grid = grids[n % 4];
    const ContourMesh contour = random_mesh(rng, n % 3 ? .5 : .3);
    const int want = euler(contour);
    TriangleMesh rounded;
    test_assert(want != -1000000 && round_to_grid(contour, grid, rounded));
    Pieces pieces;
    find_pieces(contour, pieces);
    log.count_case();

    TriangleMesh mesh = rounded;
    Vector<uint8_t> gone = no_marks(mesh);
    RepairReport repair;
    FaultPlace place;
    RepairBudget budget;
    const bool repaired = repair_mesh(mesh, grid.cell, pieces, gone, repair, place, budget);
    /* Whatever the repair believes, a search through the whole mesh finds the same. */
    topo::TriangleTree tree;
    MeshFaults left;
    find_faults(mesh, gone, tree, left);
    if (!repaired) {
      log.check(!left.none() && place.count > 0, [&] { fprintf(stderr, "mesh %d: refused without a fault", int(n)); });
      refused++;
      continue;
    }
    log.check(left.none(), [&] { fprintf(stderr, "mesh %d: the repair has overlooked faults", int(n)); });
    faulty += repair.bad_pairs || repair.collapsed;
    moved += repair.moved;
    joined += repair.joined;

    mesh = rounded;
    CleanReport report;
    CleanFault fault;
    const size_t count = pieces.list.size();
    const bool clean = clean_mesh(mesh, grid.cell, pieces, report, fault);
    log.check(clean, [&] { fprintf(stderr, "mesh %d: clean_mesh() finds a fault of kind %d", int(n), int(fault.kind)); });
    if (clean) {
      check_result(log, int(n), rounded, mesh, grid.cell);
      log.check(euler(mesh) == want && pieces.list.size() == count,
                [&] { fprintf(stderr, "mesh %d: Euler characteristic %d, not %d", int(n), euler(mesh), want); });
    }
  }
  printf("  %d of the meshes had faults; %d vertices moved, %d sides joined; %d meshes couldn't be repaired\n", faulty,
         moved, joined, refused);
  /* With this much damage, some have turned so far into themselves that small changes don't help. */
  test_assert(refused <= cases(800) / 50);
  test_assert(faulty > cases(800) / 6 && moved > cases(800) / 8 && joined > cases(800) / 8);
  test_assert(log.finish());
}

struct Cleaned {
  bool ok;
  TriangleMesh mesh;
  Pieces pieces;
  CleanReport report;
  CleanFault fault;
  Vector<uint8_t> faulty;
};

Cleaned clean(const ContourMesh &contour, const CellGrid &grid)
{
  Cleaned c;
  test_assert(round_to_grid(contour, grid, c.mesh));
  find_pieces(contour, c.pieces);
  RepairBudget budget;
  c.ok = clean_mesh(c.mesh, grid.cell, c.pieces, c.report, c.fault, budget, &c.faulty);
  return c;
}

/** Balls and rings that are only a few grid steps wide, with far more vertices than there is room for. Most of their
 * sides have to go, down to where one more would tear the surface.
 *
 * With 6 steps in a cell all can be repaired. With 4, half a cell is so little that this limit often decides, and then
 * not all can be. */
void test_narrow_pieces(double steps)
{
  FailureLog log("narrow pieces");
  SplitMix64 rng(4);
  int joined = 0, refused = 0;
  for (int64_t n = 0; n < cases(400); n++) {
    const auto any = [&](double lo, double hi) { return lo + (hi - lo) * rng.unit(); };
    ContourMesh contour;
    const At at = {any(4, 5), any(4, 5), any(4, 5)};
    if (n % 4 == 0) {
      add_ball(contour, at, any(.15, .6), 2);
    }
    else { /* The link condition matters most here. The rings are more than one step thick: thinner ones can't always be
              repaired. */
      add_ring(contour, at, any(.6, 1.4), any(.1, .25), 30);
    }
    damage(contour, rng, .3, .05);
    const int want = euler(contour);
    Cleaned c = clean(contour, {{0, 0, 0}, steps});
    TriangleMesh rounded;
    round_to_grid(contour, {{0, 0, 0}, steps}, rounded);
    log.count_case();
    joined += c.report.repair.joined;
    refused += !c.ok;
    log.check(c.ok || steps < 6, [&] { fprintf(stderr, "mesh %d: a fault of kind %d is left", int(n), int(c.fault.kind)); });
    if (!c.ok) {
      continue;
    }
    check_result(log, int(n), rounded, c.mesh, steps);
    log.check((euler(c.mesh) == want && c.pieces.list.size() == 1) || (steps < 6 && c.pieces.list.size() == 0),
              [&] { fprintf(stderr, "mesh %d: Euler characteristic %d, not %d", int(n), euler(c.mesh), want); });
  }
  printf("  %g steps: %d sides joined, %d meshes couldn't be repaired\n", steps, joined, refused);
  test_assert(refused < cases(400) / 2);
  test_assert(joined > cases(400) * 5);
  test_assert(log.finish());
}

/** The top of an L-shaped block is a fan of triangles around a vertex that lies on the line of one side, so one triangle
 * has collapsed. One step to one side repairs it. One step to the other side costs the same, but there the fan's triangles
 * lie on each other, and on nothing else. Only a test of the changed triangles with each other can tell. */
void test_own_triangles()
{
  const double outline[6][2] = {{0, 0}, {20, 0}, {20, 10}, {10, 10}, {10, 20}, {0, 20}};
  for (int turned = 0; turned < 8; turned++) {
    ContourMesh contour;
    const auto add = [&](double x, double y, double z) {
      x = turned & 1 ? 20 - x : x;
      y = turned & 2 ? 20 - y : y;
      add_vertex(contour, turned & 4 ? At{y, x, z} : At{x, y, z});
    };
    const bool mirrored = ((turned & 1) + (turned >> 1 & 1) + (turned >> 2)) % 2;
    const auto triangle = [&](uint32_t a, uint32_t b, uint32_t c) {
      add_triangle(contour, a, mirrored ? c : b, mirrored ? b : c, 0);
    };
    for (const double z : {0, 12}) {
      for (const auto &p : outline) {
        add(p[0], p[1], z);
      }
    }
    add(5, 5, 0);
    add(10, 5, 12); /* on the line of the side at x = 10 */
    for (uint32_t i = 0; i < 6; i++) {
      const uint32_t j = (i + 1) % 6;
      triangle(12, j, i);
      triangle(13, 6 + i, 6 + j);
      triangle(i, j, 6 + j);
      triangle(i, 6 + j, 6 + i);
    }
    test_assert(euler(contour) == 2);
    const CellGrid grid = {{100, 100, 100}, 1};
    TriangleMesh mesh;
    test_assert(round_to_grid(contour, grid, mesh));
    test_assert(faults_of(mesh).collapsed.size() == 1);
    Pieces pieces;
    find_pieces(contour, pieces);
    CleanReport report;
    CleanFault fault;
    test_assert(clean_mesh(mesh, 20, pieces, report, fault));
    test_assert(report.repair.moved + report.repair.joined == 1 && faults_of(mesh).none());
  }
}

/** What can't be repaired is said, with the place. */
void test_no_repair()
{
  /* Two balls that lie halfway in each other, and two others far away */
  ContourMesh contour;
  add_ball(contour, {4, 4, 4}, 2, 2);
  add_ball(contour, {5.5, 4, 4}, 2, 2);
  add_ball(contour, {40, 40, 40}, 2, 2);
  add_ball(contour, {41.5, 40, 40}, 2, 2);
  TriangleMesh mesh;
  test_assert(round_to_grid(contour, {{1000, 0, -1000}, 100}, mesh));
  Pieces pieces;
  find_pieces(contour, pieces);
  const uint32_t all = uint32_t(faults_of(mesh).pairs.size());
  CleanReport report;
  CleanFault fault;
  Vector<uint8_t> faulty;
  const size_t before = mesh.triangle_count();
  RepairBudget budget;
  test_assert(!clean_mesh(mesh, 100, pieces, report, fault, budget, &faulty));
  test_assert(fault.kind == CleanFault::Kind::Meeting);
  /* The balls are still there, without what the tries to repair them have removed. Only what is near one of the two
   * places where they meet is marked. */
  const size_t left = mesh.triangle_count();
  test_assert(size_t(faulty.size()) == left && left <= before && left > before * 3 / 4);
  size_t marked = 0;
  for (size_t t = 0; t < left; t++) {
    const GridPoint &v = mesh.vertices[mesh.corners[3 * t]];
    const double x = double(v[0].raw) - 1000;
    test_assert(!faulty[t] || std::fabs(x - 475) < 220 || std::fabs(x - 4075) < 220);
    marked += faulty[t];
  }
  printf("  four balls: %zu of %zu triangles marked\n", marked, left);
  test_assert(marked > 0 && marked < left * 3 / 4);
  test_assert(report.repair.bad_pairs == all && fault.count > 0 && fault.count <= all / 2);
  /* The balls meet in the plane x = 4.75. */
  test_assert(std::fabs(fault.at[0] - 1475) < 100 && std::fabs(fault.at[1] - 400) < 250 && std::fabs(fault.at[2] + 600) < 250);

  /* Coordinates outside a body's range */
  ContourMesh ball;
  add_ball(ball, {2, 2, 2}, 1, 1);
  test_assert(round_to_grid(ball, {{kFar - 300, 0, 0}, 100}, mesh));
  test_assert(!round_to_grid(ball, {{kFar - 299, 0, 0}, 100}, mesh));
  test_assert(!round_to_grid(ball, {{0, -kFar - 101, 0}, 100}, mesh));
  ball.vertices[3].at[1] = NAN;
  test_assert(!round_to_grid(ball, {{0, 0, 0}, 100}, mesh));
}

/* ---- pieces ---- */

/** Whether these pieces are left, each solid or not and directly in this one. All must be balls. */
bool nested_like(const Cleaned &c, const std::vector<std::pair<bool, int>> &want)
{
  if (!c.ok || size_t(c.pieces.list.size()) != want.size()) {
    return false;
  }
  for (size_t i = 0; i < want.size(); i++) {
    if (c.pieces.list[i].solid != want[i].first || c.pieces.list[i].inside != want[i].second) {
      return false;
    }
  }
  return euler(c.mesh) == 2 * int(want.size());
}

void test_nesting()
{
  using Kind = CleanFault::Kind;
  constexpr bool kHollow = true;
  const At middle = {12, 12, 12};
  for (const CellGrid &grid : {CellGrid{{0, 0, 0}, 6}, CellGrid{{kFar - 24 * 65536, -kFar, 0}, 65536}}) {
    { /* a ball in a hollow in a ball, listed from the inside, and one beside them */
      ContourMesh m;
      add_ball(m, middle, 2, 2);
      add_ball(m, middle, 4, 2, kHollow);
      add_ball(m, {2, 2, 2}, 1.5, 2);
      add_ball(m, middle, 6, 2);
      test_assert(nested_like(clean(m, grid), {{true, 1}, {false, 3}, {true, -1}, {true, -1}}));
    }
    { /* two hollows beside each other, and a ball that is only within the box of the large one */
      ContourMesh m;
      add_ball(m, middle, 9, 3);
      add_ball(m, {8, 12, 12}, 2, 2, kHollow);
      add_ball(m, {16, 12, 12}, 2, 2, kHollow);
      add_ball(m, {4, 4, 4}, 1.5, 2);
      const Cleaned c = clean(m, grid);
      test_assert(nested_like(c, {{true, -1}, {false, 0}, {false, 0}, {true, -1}}) && c.report.widest.width == -1);
    }
    const struct {
      bool inner_hollow, outer, outer_hollow;
      Kind kind;
    } wrong[] = {
        {false, true, false, Kind::SolidInSolid},
        {true, false, false, Kind::HollowInNothing},
        {true, true, true, Kind::HollowInHollow},
    };
    for (const auto &w : wrong) {
      for (const bool small : {false, true}) {
        ContourMesh m;
        if (w.outer_hollow) {
          add_ball(m, middle, 9, 3);
        }
        if (w.outer) {
          add_ball(m, middle, 6, 2, w.outer_hollow);
        }
        add_ball(m, {13, 12, 11}, small ? .45 : 1.5, small ? 0 : 2, w.inner_hollow);
        const uint32_t pieces = 1 + uint32_t(w.outer) + uint32_t(w.outer_hollow);
        const Cleaned c = clean(m, grid);
        if (small) { /* smaller than a cell: dropped */
          test_assert(c.ok && c.report.nested_wrongly == 1 && uint32_t(c.pieces.list.size()) == pieces - 1);
          test_assert(euler(c.mesh) == 2 * int(pieces - 1));
        }
        else {
          test_assert(!c.ok && c.fault.kind == w.kind);
          /* The whole ball in the wrong place is marked and nothing else. It is the last one. */
          const size_t all = c.mesh.triangle_count(), ball = 8 * 16;
          test_assert(size_t(c.faulty.size()) == all && all > ball - 1);
          for (size_t t = 0; t < all; t++) {
            test_assert(c.faulty[t] == (t >= all - ball));
          }
          test_assert(std::fabs(c.fault.at[0] - grid.corner[0] - 13 * grid.cell) <= grid.cell / 6 &&
                      std::fabs(c.fault.at[1] - grid.corner[1] - 12 * grid.cell) <= grid.cell / 6 &&
                      std::fabs(c.fault.at[2] - grid.corner[2] - 11 * grid.cell) <= grid.cell / 6);
        }
      }
    }
  }
  /* A dropped piece no longer counts for what is in it: a hollow in a small ball in a large one, and a ball in a small
   * hollow in nothing. */
  ContourMesh hollow, ball;
  add_ball(hollow, middle, 4, 2);
  add_ball(hollow, middle, .45, 0);
  add_ball(hollow, middle, .2, 0, kHollow);
  Cleaned c = clean(hollow, {{0, 0, 0}, 100});
  test_assert(nested_like(c, {{true, -1}, {false, 0}}) && c.report.nested_wrongly == 1);
  add_ball(ball, middle, .45, 0, kHollow);
  add_ball(ball, middle, .2, 0);
  c = clean(ball, {{0, 0, 0}, 100});
  test_assert(nested_like(c, {{true, -1}}) && c.report.nested_wrongly == 1);
  test_assert(c.report.widest.width == 90 && c.report.widest.lo[0] == 1155 && c.report.widest.hi[2] == 1245);
}

/** Pieces that the rounding leaves no volume, or turns inside out. */
void test_lost_pieces()
{
  /* All vertices of the small one get to one grid point. */
  ContourMesh m;
  add_ball(m, {4, 4, 4}, 2, 2);
  add_ball(m, {8, 8, 8}, .05, 1);
  Cleaned c = clean(m, {{0, 0, 0}, 6});
  test_assert(nested_like(c, {{true, -1}}) && c.report.flat_or_inverted == 1);
  test_assert(c.mesh.vertices.size() == 66 && c.mesh.vertex_keys[65] == m.vertex_keys[65]);

  /* A flat one, whose triangles lie on each other */
  ContourMesh flat;
  add_ball(flat, {4, 4, 4}, 2, 2);
  add_sheet(flat, {8, 8, 8}, 1, 1, .02, 0);
  c = clean(flat, {{0, 0, 0}, 6});
  test_assert(nested_like(c, {{true, -1}}) && c.report.flat_or_inverted == 1);

  /* Nothing is left at all. */
  ContourMesh tiny;
  add_ball(tiny, {8, 8, 8}, .05, 1);
  c = clean(tiny, {{0, 0, 0}, 6});
  test_assert(c.ok && c.mesh.triangle_count() == 0 && c.mesh.vertices.size() == 0 && c.pieces.list.size() == 0);

  /* A tetrahedron that is turned inside out: its last corner lies above the plane of the others, and is rounded to
   * below it. It has no bad pair, so only the sign of its volume tells. */
  ContourMesh turned;
  const At corners[4] = {{0, 0, .6 / 6}, {4, 0, .6 / 6}, {0, 4, 2.6 / 6}, {1, 1, 1.4 / 6}};
  for (const At &p : corners) {
    add_vertex(turned, p);
  }
  add_triangle(turned, 0, 2, 1, 1);
  add_triangle(turned, 0, 1, 3, 1);
  add_triangle(turned, 1, 2, 3, 1);
  add_triangle(turned, 2, 0, 3, 1);
  Pieces before, after;
  TriangleMesh rounded;
  find_pieces(turned, before);
  test_assert(round_to_grid(turned, {{0, 0, 0}, 6}, rounded));
  find_pieces(rounded, after);
  test_assert(faults_of(rounded).none());
  test_assert(before.list[0].solid && !after.list[0].solid);
  c = clean(turned, {{0, 0, 0}, 6});
  test_assert(c.ok && c.mesh.triangle_count() == 0 && c.report.flat_or_inverted == 1 && c.report.nested_wrongly == 0);
}

/** As clean(), with a safe version of the mesh to fall back on. */
Cleaned clean(const ContourMesh &contour, const ContourMesh &safe, const CellGrid &grid)
{
  Cleaned c;
  TriangleMesh rounded_safe;
  test_assert(round_to_grid(contour, grid, c.mesh) && round_to_grid(safe, grid, rounded_safe));
  find_pieces(safe, c.pieces);
  c.ok = clean_mesh(c.mesh, rounded_safe, grid.cell, c.pieces, c.report, c.fault);
  return c;
}

int differences(const TriangleMesh &a, const TriangleMesh &b)
{
  test_assert(a.vertices.size() == b.vertices.size());
  int count = 0;
  for (int v = 0; v < int(std::min(a.vertices.size(), b.vertices.size())); v++) {
    count += a.vertices[v][0].raw != b.vertices[v][0].raw || a.vertices[v][1].raw != b.vertices[v][1].raw ||
             a.vertices[v][2].raw != b.vertices[v][2].raw;
  }
  return count;
}

/** Vertices outside their cells that the repair can't cope with go back towards them, but only near that place. */
void test_ways_back()
{
  const CellGrid grid{{0, 0, 0}, 20};
  ContourMesh safe;
  add_ball(safe, {4, 4, 4}, 2, 2);
  add_ball(safe, {14, 4, 4}, 2, 2);
  const int per_ball = int(safe.vertices.size()) / 2;
  ContourMesh wide = safe; /* the second ball is a bit larger, which is no fault */
  for (int v = per_ball; v < 2 * per_ball; v++) {
    for (int k = 0; k < 3; k++) {
      const double center = k ? 4 : 14;
      wide.vertices[v].at[k] = center + 1.2 * (safe.vertices[v].at[k] - center);
    }
  }
  TriangleMesh rounded;
  test_assert(round_to_grid(wide, grid, rounded));
  Cleaned c = clean(wide, safe, grid);
  test_assert(c.ok && differences(c.mesh, rounded) == 0);

  /* A corner of the first ball sticks out on its other side. Half of the way back is enough. */
  ContourMesh pierced = wide;
  const At from = {safe.vertices[0].at[0], safe.vertices[0].at[1], safe.vertices[0].at[2]};
  test_assert(from.x == 6 && from.y == 4 && from.z == 4);
  pierced.vertices[0] = {{1, 4, 4}};
  test_assert(!clean(pierced, grid).ok);
  c = clean(pierced, safe, grid);
  test_assert(c.ok && nested_like(c, {{true, -1}, {true, -1}}));
  test_assert(faults_of(c.mesh).none() && differences(c.mesh, rounded) == 1 && c.mesh.vertices[0][0].raw == 70);

  /* A small piece that has collapsed isn't lost. */
  ContourMesh small = safe, collapsed = wide;
  add_ball(small, {9, 9, 9}, .5, 1);
  add_ball(collapsed, {9, 9, 9}, .001, 1);
  test_assert(round_to_grid(collapsed, grid, rounded));
  test_assert(clean(collapsed, grid).report.flat_or_inverted == 1);
  c = clean(collapsed, small, grid);
  test_assert(c.ok && c.pieces.list.size() == 3 && c.report.flat_or_inverted == 0);
  test_assert(faults_of(c.mesh).none() && differences(c.mesh, rounded) > 0);
  for (int v = 0; v < 2 * per_ball; v++) {
    test_assert(c.mesh.vertices[v][0].raw == rounded.vertices[v][0].raw);
  }

  /* If the piece is as small in the safe mesh, nothing helps. Then the result is that of the safe mesh alone, with its
   * corners: in the other mesh, one triangle begins at another corner. */
  ContourMesh tiny = safe;
  add_ball(tiny, {9, 9, 9}, .001, 1);
  ContourMesh other = collapsed;
  const Cleaned want = clean(tiny, grid);
  std::rotate(other.corners.begin(), other.corners.begin() + 1, other.corners.begin() + 3);
  c = clean(other, tiny, grid);
  test_assert(want.ok && c.ok && c.report.flat_or_inverted == 1 && differences(c.mesh, want.mesh) == 0);
  test_assert(c.mesh.corners.size() == want.mesh.corners.size() &&
              std::equal(c.mesh.corners.begin(), c.mesh.corners.end(), want.mesh.corners.begin()));

  /* The same if both fail. */
  c = clean(pierced, pierced, grid);
  test_assert(!c.ok && c.fault.kind == CleanFault::Kind::Meeting && c.fault.count > 0);
}

} // namespace

int main()
{
  test_pairs();
  test_whole_meshes();
  test_random_repairs();
  test_narrow_pieces(6);
  test_narrow_pieces(4);
  test_own_triangles();
  test_no_repair();
  test_nesting();
  test_lost_pieces();
  test_ways_back();
  return test_end();
}
