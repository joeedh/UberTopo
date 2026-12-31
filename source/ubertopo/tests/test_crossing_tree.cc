/* The tree over triangles' boxes (triangle_tree.h) against a plain loop, and
 * when the check for crossing faces builds one (validate_grid.cc), by counts
 * in place of times. That its reports are the same with and without a tree is
 * tested by test_crossing_check. */

#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/face_grid.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/triangle_tree.h"
#include "ubertopo/topo/validate.h"

#include "support/edit_fixture.h"
#include "support/messy_meshes.h"
#include "ut_test.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <functional>
#include <span>
#include <utility>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using test::I3;
using test::pid;
using test::SplitMix64;

namespace {

using Named = std::pair<uint32_t, uint32_t>; /* face, triangle */

/* ---- the tree alone ---- */

std::vector<Named> found(const TriangleTree &tree, const TriangleTree::Box &b, uint32_t except)
{
  std::vector<Named> out;
  tree.query(b, except, [&](uint32_t f, uint32_t t) { out.push_back({f, t}); });
  return out;
}

/** @p boxes boxes in up to @p faces faces, at whole steps of @p unit from @p at, so that many touch and many are equal. */
void test_tree(SplitMix64 &rng, int boxes, int faces, double unit, double at)
{
  std::vector<TriangleTree::Entry> all;
  const auto any_box = [&](int64_t size) {
    TriangleTree::Box b;
    for (int i = 0; i < 3; i++) {
      const int64_t lo = rng.range(-8, 8 - size);
      b.lo[i] = double(lo) * unit + at;
      b.hi[i] = double(lo + rng.range(0, size)) * unit + at;
    }
    return b;
  };
  for (int i = 0; i < boxes; i++) {
    all.push_back({any_box(rng.below(20) == 0 ? 16 : 2), uint32_t(rng.below(uint64_t(faces))), uint32_t(i)});
  }
  TriangleTree tree, other;
  tree.reserve(all.size());
  for (const auto &x : all) {
    tree.add(x.box, x.face, x.tri);
  }
  tree.build();
  /* what was added first makes no difference, to the order of the answers either */
  for (size_t i = all.size(); i > 1; i--) {
    std::swap(all[i - 1], all[size_t(rng.below(i))]);
  }
  for (const auto &x : all) {
    other.add(x.box, x.face, x.tri);
  }
  other.build();
  UT_CHECK(tree.size() == all.size());
  int wrong = 0, moved = 0;
  for (int i = 0; i < 60; i++) {
    const TriangleTree::Box b = any_box(rng.range(0, 6));
    const uint32_t except = rng.coin() ? NONE : uint32_t(rng.below(uint64_t(faces)));
    std::vector<Named> want, got = found(tree, b, except);
    for (const auto &x : all) {
      if (x.face != except && b.overlaps(x.box)) {
        want.push_back({x.face, x.tri});
      }
    }
    moved += got != found(other, b, except);
    std::sort(want.begin(), want.end());
    std::sort(got.begin(), got.end());
    wrong += got != want;
  }
  UT_CHECK(wrong == 0);
  UT_CHECK(moved == 0);

  using Pair = std::pair<uint32_t, uint32_t>;
  std::vector<Pair> want, got, got_other;
  const auto into = [](std::vector<Pair> &out) {
    return [&out](const TriangleTree::Entry &a, const TriangleTree::Entry &b) {
      out.push_back({std::min(a.tri, b.tri), std::max(a.tri, b.tri)});
    };
  };
  for (const auto &a : all) {
    for (const auto &b : all) {
      if (a.tri < b.tri && a.box.overlaps(b.box)) {
        want.push_back({a.tri, b.tri});
      }
    }
  }
  tree.pairs(into(got));
  other.pairs(into(got_other));
  UT_CHECK(got == got_other);
  std::sort(want.begin(), want.end());
  std::sort(got.begin(), got.end());
  UT_CHECK(got == want);
}

void test_trees()
{
  SplitMix64 rng(20261229);
  for (const int boxes : {0, 1, 4, 5, 9, 100, 2000}) {
    for (const int faces : {1, 2, 40}) {
      test_tree(rng, boxes, faces, 1, 0);
      test_tree(rng, boxes, faces, std::ldexp(1.0, -30), 5e6); /* steps of about one rounding */
      test_tree(rng, boxes, faces, DBL_MAX / 8, 0);            /* sums of two would be infinite */
      test_tree(rng, boxes, faces, DBL_TRUE_MIN, 0);
    }
  }
  /* boxes that aren't finite are left out, as the grid leaves out their faces */
  TriangleTree tree;
  tree.add({{0, 0, 0}, {1, 1, 1}}, 0, 0);
  tree.add({{0, 0, 0}, {1, INFINITY, 1}}, 1, 0);
  tree.add({{0, NAN, 0}, {1, 1, 1}}, 2, 0);
  tree.build();
  UT_CHECK(tree.size() == 1);
  UT_CHECK(found(tree, {{-9, -9, -9}, {9, 9, 9}}, NONE) == std::vector<Named>({{0, 0}}));
}

/* ---- when the check builds one ---- */

struct Mesh {
  Complex<double> k;
  TessCache<double> tess;
  FaceGrid grid;
  Builder<double> b;
  uint32_t verts = 0, faces = 0, wires = 0;

  uint32_t v(double x, double y, double z)
  {
    return b.vertex(pid(++verts, 1), {x, y, z});
  }
  void face(const std::vector<uint32_t> &loop)
  {
    const uint32_t size[1] = {uint32_t(loop.size())};
    b.face(pid(++faces, 2), loop, size);
  }
  /** A flat polygon with this many corners. */
  void disk(int corners, double z)
  {
    std::vector<uint32_t> loop;
    for (int i = 0; i < corners; i++) {
      const double a = 2 * 3.14159265358979323846 * i / corners;
      loop.push_back(v(5 * std::cos(a), 5 * std::sin(a), z));
    }
    face(loop);
  }
  /** Triangles beside each other. */
  void row(int count)
  {
    for (int i = 0; i < count; i++) {
      face({v(20, i, 0), v(21, i, 0), v(20, i + 0.5, 0)});
    }
  }
  void finish()
  {
    BuildReport rep;
    UT_CHECK(b.build(k, rep));
    tess.build(k);
    grid.build(k, tess);
  }
  /** The work of a check that lists these faces, by their number; those of @p kept are kept. */
  CrossingWork work(const std::function<bool(uint32_t)> &listed, const std::function<bool(uint32_t)> &kept = {},
                    CrossingSearch search = CrossingSearch::Auto)
  {
    CrossingWork w;
    ValidateFilter flt;
    flt.tess = &tess;
    flt.work = &w;
    flt.search = search;
    k.faces.for_each_live([&](uint32_t f) {
      const uint32_t n = uint32_t(k.face_id(FaceRef(f)).lo) - 1;
      if (listed(n)) {
        flt.faces.append(f);
      }
      if (kept && kept(n)) {
        flt.kept.append(f);
      }
    });
    ValidationReport rep;
    validate_global_grid<double>(k, rep, flt, grid);
    UT_CHECK(rep.ok());
    return w;
  }
};

const auto every = [](uint32_t) { return true; };
const auto first = [](uint32_t n) { return [n](uint32_t f) { return f < n; }; };

void test_share()
{
  Mesh m;
  m.row(400);
  m.finish();
  UT_CHECK(m.work(every).trees == 1);
  UT_CHECK(m.work(first(200)).trees == 1);
  UT_CHECK(m.work(first(199)).trees == 0);
  UT_CHECK(m.work(first(1)).trees == 0);
  UT_CHECK(m.work([](uint32_t) { return false; }).trees == 0);

  /* what counts are the faces that are searched for: the kept ones aren't */
  const CrossingWork none = m.work(every, every);
  UT_CHECK(none.trees == 0 && none.candidates == 0 && none.faces == 0);
  UT_CHECK(m.work(every, first(200)).trees == 1);
  UT_CHECK(m.work(every, first(201)).trees == 0);

  Mesh few;
  few.row(63);
  few.finish();
  UT_CHECK(few.work(every).trees == 0);

  Mesh empty;
  empty.finish();
  UT_CHECK(empty.work(every).trees == 0);
  UT_CHECK(empty.work(every, {}, CrossingSearch::Tree).candidates == 0);
}

/* A polygon has as many triangles as a mesh of faces */
void test_polygons()
{
  Mesh one; /* there is nothing to find but eight triangles */
  one.disk(500, 0);
  one.row(8);
  one.finish();
  UT_CHECK(one.work(every).trees == 0 && one.work(first(1)).trees == 0);

  Mesh seven;
  for (int i = 0; i < 7; i++) {
    seven.disk(500, i);
  }
  seven.row(1);
  seven.finish();
  UT_CHECK(seven.work([](uint32_t f) { return f == 7; }).trees == 0); /* the small triangle */
  UT_CHECK(seven.work(first(1)).trees == 0);                          /* one polygon: a seventh of the triangles */
  UT_CHECK(seven.work(first(3)).trees == 0);
  UT_CHECK(seven.work(first(4)).trees == 1); /* four sevenths */
  UT_CHECK(seven.work(every).trees == 1);

  Mesh beside; /* one of 401 faces, and more than half of the triangles */
  beside.disk(500, 0);
  beside.row(400);
  beside.finish();
  UT_CHECK(beside.work(first(1)).trees == 1);
}

/** A box of @p n narrow bands, ten long: each band is far longer than a cell. */
void bands(Mesh &m, int n)
{
  std::vector<uint32_t> at[4];
  for (int i = 0; i <= n; i++) {
    const double x = 10.0 * i / n;
    at[0].push_back(m.v(x, 0, 0)), at[1].push_back(m.v(x, 1, 0)), at[2].push_back(m.v(x, 1, 1)), at[3].push_back(m.v(x, 0, 1));
  }
  for (size_t i = 0; i < size_t(n); i++) {
    for (int s = 0; s < 4; s++) {
      const auto &p = at[s], &q = at[(s + 1) % 4];
      m.face({p[i], q[i], q[i + 1]});
      m.face({p[i], q[i + 1], p[i + 1]});
    }
  }
}

void test_candidates()
{
  Mesh m;
  bands(m, 200);
  m.finish();
  const CrossingWork grid = m.work(every, {}, CrossingSearch::Grid), tree = m.work(every, {}, CrossingSearch::Tree);
  printf("bands: %llu pairs; %llu candidates from the grid, %llu from the tree\n", (unsigned long long)grid.pairs,
         (unsigned long long)grid.candidates, (unsigned long long)tree.candidates);
  UT_CHECK(grid.pairs == tree.pairs && grid.full == tree.full);
  UT_CHECK(tree.candidates * 5 < grid.candidates);
  UT_CHECK(m.work(every).candidates == tree.candidates);
}

/* Wires don't keep a mesh from having a tree, and are found from it */
void test_wires()
{
  Mesh m;
  m.row(400);
  for (int i = 0; i < 40; i++) {
    m.b.wire(pid(++m.wires, 3), m.v(20.1, 10 * i + 0.1, 0.5), m.v(20.1, 10 * i + 0.1, 0.01 * (i + 1)));
  }
  m.finish();
  const CrossingWork w = m.work(every);
  UT_CHECK(w.trees == 1);
  UT_CHECK(m.work(first(220)).trees == 1);
  UT_CHECK(m.work(first(219)).trees == 0); /* of 440 */
}

/* ---- through the editor ---- */

void test_edits()
{
  for (const int disks : {1, 7}) {
    Mesh m;
    for (int i = 0; i < disks; i++) {
      m.disk(500, i);
    }
    m.row(8);
    m.finish();
    RegionReport regions;
    UT_CHECK(build_regions(m.k, regions));
    CrossingWork work;
    EditorOptions opt{ValidateMode::Local};
    opt.crossing_work = &work;
    Journal<double> j;
    Editor<double> ed(m.k, &j, nullptr, opt);
    std::vector<VertRef> verts;
    m.k.verts.for_each_live([&](uint32_t v) { verts.push_back(VertRef(v)); });
    const auto corner = std::find_if(verts.begin(), verts.end(), [&](VertRef v) { return m.k.vert_id(v).lo == 1; });
    UT_CHECK(corner != verts.end());

    /* one corner of a polygon, within its plane */
    const VertRef one[1] = {*corner};
    const geom::Point<double> out[1] = {m.k.pos(*corner) * 1.001};
    EXPECT_EDIT(ed, ed.set_positions(one, out), EditCode::Ok);
    UT_CHECK(work.faces == 1 && work.trees == 0);

    /* everything */
    work = {};
    std::vector<geom::Point<double>> to;
    for (const VertRef v : verts) {
      to.push_back(m.k.pos(v) + geom::Point<double>(0, 0, 0.25));
    }
    EXPECT_EDIT(ed, ed.set_positions(verts, to), EditCode::Ok);
    UT_CHECK(work.faces == uint64_t(disks + 8) && work.trees == (disks > 1 ? 1u : 0u));
  }
}

/* ---- the largest coordinates ---- */

/** A triangle across the whole of space and one through it, or one beside that; with the sizes of coordinates that @p C takes. */
template <geom::CoordType C> void test_largest(C most)
{
  for (const bool through : {true, false}) {
    Complex<C> k;
    Builder<C> b;
    uint64_t verts = 0;
    const auto v = [&](int x, int y, int z) {
      const auto at = [&](int i) { return i > 0 ? most : i < 0 ? C(0) - most : C(0); };
      return b.vertex(pid(++verts, 1), geom::Point<C>(at(x), at(y), at(z)));
    };
    const uint32_t size[1] = {3};
    const uint32_t flat[3] = {v(-1, -1, 0), v(1, -1, 0), v(0, 1, 0)};
    const uint32_t wall[3] = {v(-1, through ? 0 : 1, -1), v(1, through ? 0 : 1, -1), v(through ? 0 : 1, through ? 0 : 1, 1)};
    b.face(pid(1, 2), flat, size);
    b.face(pid(2, 2), wall, size);
    BuildReport built;
    UT_CHECK(b.build(k, built));
    TessCache<C> tess;
    tess.build(k);
    FaceGrid grid;
    grid.build(k, tess);
    ValidateFilter flt;
    flt.tess = &tess;
    k.faces.for_each_live([&](uint32_t f) { flt.faces.append(f); });
    for (const CrossingSearch search : {CrossingSearch::Grid, CrossingSearch::Tree}) {
      flt.search = search;
      ValidationReport rep;
      validate_global_grid<C>(k, rep, flt, grid);
      /* the one beside it stands on its corner (0, 1, 0), which is no corner of its own */
      UT_CHECK(rep.count(ValidateCode::FaceIntersection) == 1);
    }
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_trees();
  test_share();
  test_polygons();
  test_candidates();
  test_wires();
  test_edits();
  test_largest<double>(0x1.0p200);
  test_largest<float>(FLT_MAX);
  test_largest<geom::Lattice>(geom::Lattice(int64_t(1) << 26));
  return ut_test_end();
}
