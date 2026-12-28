/* The check for crossing faces (validate_grid.cc) and its cheap pair test
 * (triangle_pair.h): the same reports as the check it replaced, issue by issue
 * and in the same order, on meshes made to break it; the pairs that the cheap
 * test must not answer, one by one; and how much work a check does, counted. */

#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/triangle_pair.h"
#include "ubertopo/topo/validate.h"

#include "support/crossing_reference.h"
#include "support/edit_fixture.h"
#include "support/messy_meshes.h"
#include "ut_test.h"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <span>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using test::I3;
using test::pid;
using test::Place;
using test::pt;
using test::SplitMix64;

namespace {

/* ---- old against new ---- */

struct Compared {
  int checks = 0, by_tree = 0, with_faults = 0, different = 0, moves = 0;
  uint32_t crossings = 0, wires = 0;
};

bool same_reports(const ValidationReport &a, const ValidationReport &b)
{
  bool same = a.total == b.total && a.issues.size() == b.issues.size();
  for (int i = 0; same && i < int(a.issues.size()); i++) {
    const ValidationIssue &x = a.issues[i], &y = b.issues[i];
    same = x.code == y.code && x.kind == y.kind && x.index == y.index && x.other_face == y.other_face;
  }
  return same;
}

/** Both checks on one list, the new one with every way to search. Returns the report of the old one. */
template <geom::CoordType C>
ValidationReport compare(const Complex<C> &k, const ValidateFilter &flt, const FaceGrid &grid, Compared &out)
{
  ValidationReport want;
  test::crossing_reference::crossings_by_reference<C>(k, want, flt, grid);
  out.checks++;
  out.with_faults += want.total != 0;
  out.crossings += want.count(ValidateCode::FaceIntersection);
  out.wires += want.count(ValidateCode::WireCrossesFace);
  CrossingWork work[3];
  for (const CrossingSearch search : {CrossingSearch::Auto, CrossingSearch::Grid, CrossingSearch::Tree}) {
    ValidateFilter by = flt;
    by.search = search;
    by.work = &work[int(search)];
    ValidationReport got;
    validate_global_grid<C>(k, got, by, grid);
    if (!same_reports(want, got)) {
      out.different++;
      if (out.different < 4) {
        fprintf(stderr, "  different reports (check %d, search %d): %u issues, not %u\n", out.checks, int(search), got.total,
                want.total);
      }
    }
  }
  /* the same pairs of triangles are tested, wherever they come from */
  const CrossingWork &g = work[int(CrossingSearch::Grid)], &t = work[int(CrossingSearch::Tree)];
  UT_CHECK(g.faces == t.faces && g.pairs == t.pairs && g.full == t.full);
  UT_CHECK(g.trees == 0 && (t.trees == 1 || t.faces == 0));
  out.by_tree += int(work[int(CrossingSearch::Auto)].trees);
  return want;
}

/** All faces and wires, then some of them, then some with a part kept from before. */
template <geom::CoordType C> void compare_lists(const Complex<C> &k, SplitMix64 &rng, Compared &out)
{
  TessCache<C> tess;
  tess.build(k);
  FaceGrid grid;
  grid.build(k, tess);
  std::set<uint32_t> skip; /* faces that aren't valid by themselves: with one of them listed, nothing else is checked */
  for (int round = 0; round < 4; round++) {
    const uint64_t percent = round < 2 ? 100 : 20 + rng.below(80);
    ValidateFilter flt;
    flt.tess = &tess;
    k.faces.for_each_live([&](uint32_t f) {
      if (rng.below(100) < percent && !skip.count(f)) {
        flt.faces.append(f);
        if (round == 3 && rng.below(4) == 0) {
          flt.kept.append(f);
        }
      }
    });
    k.edges.for_each_live([&](uint32_t e) {
      if (rng.below(100) < percent) {
        flt.edges.append(e);
      }
    });
    const ValidationReport rep = compare(k, flt, grid, out);
    for (const ValidationIssue &i : rep.issues) {
      if (round == 0 && i.kind == ident::ElemKind::Face && i.code != ValidateCode::FaceIntersection) {
        skip.insert(i.index);
      }
    }
  }
}

template <geom::CoordType C> void test_against_reference(const char *name, uint64_t seed, int rounds)
{
  test::MessyCounts made;
  Compared all;
  for (int p = 0; p < int(Place::Count); p++) {
    if (!test::place_fits<C>(Place(p))) {
      continue;
    }
    Compared here;
    for (int round = 0; round < rounds; round++) {
      SplitMix64 rng(seed + uint64_t(p) * 1000 + uint64_t(round));
      test::MessyMesh<C> m(rng, Place(p), 12, made);
      UT_CHECK(m.ok);
      if (!m.ok) {
        continue;
      }
      compare_lists(m.k, rng, here);
      /* a few corners moved, unchecked: faces that cross in new ways, and projected ones */
      Editor<C> ed(m.k, nullptr);
      ed.options().validate = ValidateMode::None;
      m.k.verts.for_each_live([&](uint32_t v) {
        if (rng.below(8) == 0) {
          const VertRef vs[1] = {VertRef(v)};
          const geom::Point<C> to[1] = {m.elsewhere(vs[0])};
          here.moves += ed.set_positions(vs, to) == EditCode::Ok;
        }
      });
      compare_lists(m.k, rng, here);
    }
    /* a kind of place where nothing crosses would test nothing */
    UT_CHECK(here.crossings > 0);
    all.checks += here.checks, all.by_tree += here.by_tree, all.with_faults += here.with_faults, all.different += here.different;
    all.moves += here.moves, all.crossings += here.crossings, all.wires += here.wires;
  }
  UT_CHECK(all.different == 0);
  UT_CHECK(all.by_tree > 0 && all.by_tree < all.checks);
  UT_CHECK(made.polygons > 0 && made.holes > 0 && made.curves > 0);
  UT_CHECK(made.wires > 0 && all.wires > 0 && all.moves > 0);
  printf("%s: %d meshes, %d faces (%d polygons, %d with a hole), %d curved edges, %d wires, %d moves; "
         "%d checks (%d by a tree), %d with faults, %u crossing pairs, %d different\n",
         name, made.meshes, made.faces, made.polygons, made.holes, made.curves, made.wires, all.moves, all.checks,
         all.by_tree, all.with_faults, all.crossings, all.different);
}

/* ---- pairs of triangles, one by one ---- */

/** Some points as vertices; two triangles of them are asked about. */
template <geom::CoordType C> struct Pairs {
  Complex<C> k;
  std::vector<uint32_t> rows;

  explicit Pairs(const std::vector<I3> &points)
  {
    Editor<C> ed(k, nullptr);
    for (const I3 &p : points) {
      VertRef v;
      UT_CHECK(ed.make_vertex(pt<C>(p), pid(rows.size() + 1), &v) == EditCode::Ok);
      rows.push_back(v.i);
    }
  }
  bool apart(const vdetail::SkelTri &a, const vdetail::SkelTri &b)
  {
    Skeleton<C> sk(k);
    const auto ids = [&](vdetail::SkelTri t) {
      for (uint32_t &v : t) {
        v = rows[v];
      }
      return t;
    };
    const bool one = vdetail::triangles_apart<C>(sk, ids(a), ids(b)), two = vdetail::triangles_apart<C>(sk, ids(b), ids(a));
    UT_CHECK(one == two);
    return one;
  }
};

template <geom::CoordType C> void test_pairs()
{
  /* 0 1 2: a triangle in z = 0 with its corner at the origin; what follows is placed against it */
  Pairs<C> flat({{0, 0, 0}, {8, 0, 0}, {0, 8, 0}, {4, -4, 0}, {8, -4, 0}, {4, 0, 0}, {-4, -4, 0}, {8, 8, 0}, {2, 2, 0}});
  UT_CHECK(flat.apart({0, 1, 2}, {6, 3, 4}));  /* beside it, in its plane */
  UT_CHECK(!flat.apart({0, 1, 2}, {5, 3, 4})); /* a corner on its edge */
  UT_CHECK(flat.apart({0, 1, 2}, {0, 3, 6}));  /* a shared corner, the rest beside it */
  UT_CHECK(flat.apart({0, 1, 2}, {1, 2, 7}));  /* a shared edge, one on each side */
  UT_CHECK(!flat.apart({0, 1, 2}, {1, 2, 8})); /* a shared edge, both on one side: one lies on the other */
  UT_CHECK(!flat.apart({0, 1, 2}, {0, 1, 2})); /* the same three corners */
  UT_CHECK(!flat.apart({0, 1, 2}, {2, 1, 0}));
  UT_CHECK(!flat.apart({0, 1, 5}, {0, 1, 5})); /* the same, without area */
  UT_CHECK(!flat.apart({0, 1, 5}, {0, 1, 1})); /* a corner twice */

  Pairs<C> space({{0, 0, 0}, {8, 0, 0}, {0, 8, 0}, {2, 2, 4}, {3, 2, 8}, {2, 3, 8}, {2, 2, 0}, {2, 2, -4}, {0, 0, 8}});
  UT_CHECK(space.apart({0, 1, 2}, {3, 4, 5}));  /* above it */
  UT_CHECK(!space.apart({0, 1, 2}, {6, 4, 5})); /* standing on it with a corner */
  UT_CHECK(!space.apart({0, 1, 2}, {7, 4, 5})); /* through it */
  UT_CHECK(space.apart({0, 1, 2}, {0, 4, 5}));  /* above it, with a shared corner */
  UT_CHECK(space.apart({0, 1, 2}, {0, 1, 8}));  /* a wall on a shared edge */
  UT_CHECK(!space.apart({0, 1, 2}, {0, 6, 4})); /* a shared corner and a contact elsewhere */
}

/* ---- meshes by hand ---- */

template <geom::CoordType C> struct Small {
  Complex<C> k;
  Builder<C> b;
  int faces = 0;

  uint32_t v(const I3 &p)
  {
    const uint32_t key = uint32_t(verts_++);
    return b.vertex(pid(key + 1), pt<C>(p));
  }
  void face(const std::vector<uint32_t> &loop)
  {
    const uint32_t size[1] = {uint32_t(loop.size())};
    b.face(pid(uint64_t(1000 + faces++)), loop, size);
  }
  /** The crossing pairs with these faces listed, and these of them kept; as the old check says. */
  uint32_t crossings(std::initializer_list<int> listed, std::initializer_list<int> kept = {})
  {
    if (!built_) {
      BuildReport rep;
      built_ = b.build(k, rep);
      UT_CHECK(built_);
    }
    TessCache<C> tess;
    tess.build(k);
    FaceGrid grid;
    grid.build(k, tess);
    ValidateFilter flt;
    flt.tess = &tess;
    k.faces.for_each_live([&](uint32_t f) {
      const int n = int(k.face_id(FaceRef(f)).lo) - 1000;
      if (std::count(listed.begin(), listed.end(), n)) {
        flt.faces.append(f);
      }
      if (std::count(kept.begin(), kept.end(), n)) {
        flt.kept.append(f);
      }
    });
    Compared c;
    const ValidationReport rep = compare(k, flt, grid, c);
    UT_CHECK(c.different == 0);
    return rep.count(ValidateCode::FaceIntersection);
  }

private:
  int verts_ = 0;
  bool built_ = false;
};

template <geom::CoordType C> void test_by_hand()
{
  {
    /* triangles on a square, with its corners: whichever diagonal the square has, one of them is one of its two
     * triangles, with all three corners shared, and a side that is no edge of the square */
    Small<C> m;
    const uint32_t a = m.v({0, 0, 0}), b = m.v({8, 0, 0}), c = m.v({8, 8, 0}), d = m.v({0, 8, 0});
    m.face({a, b, c, d});
    m.face({a, b, c});
    m.face({a, b, d});
    UT_CHECK(m.crossings({0}) == 2 && m.crossings({1}) == 2 && m.crossings({2}) == 2 && m.crossings({0, 1, 2}) == 3);
  }
  {
    /* a wall that stands on the diagonal of a square: they share two corners, but the diagonal is no edge of the
     * square. Whichever diagonal its triangles use, one of the two walls stands on it. The walls cross each other too */
    Small<C> m;
    const uint32_t a = m.v({0, 0, 0}), b = m.v({8, 0, 0}), c = m.v({8, 8, 0}), d = m.v({0, 8, 0});
    m.face({a, b, c, d});
    m.face({a, c, m.v({4, 4, 9})});
    m.face({b, d, m.v({4, 4, -9})});
    m.face({a, b, m.v({4, 0, 9})}); /* and one on a real edge */
    UT_CHECK(m.crossings({0}) == 2 && m.crossings({1}) == 2 && m.crossings({2}) == 2 && m.crossings({0, 1, 2}) == 3);
    UT_CHECK(m.crossings({3}) == 0);
  }
  {
    /* one triangle through another; a pair is tested from a face that isn't kept, and only from there */
    Small<C> m;
    m.face({m.v({0, 0, 0}), m.v({8, 0, 0}), m.v({0, 8, 0})});
    m.face({m.v({2, 2, -4}), m.v({3, 2, 8}), m.v({2, 3, 8})});
    UT_CHECK(m.crossings({0, 1}) == 1);
    UT_CHECK(m.crossings({0, 1}, {0}) == 1 && m.crossings({0, 1}, {1}) == 1);
    UT_CHECK(m.crossings({0, 1}, {0, 1}) == 0);
  }
}

/* ---- the work, counted ---- */

/** A sheet of n x n squares with a hill in it, each cut into two triangles. */
bool hill(Complex<double> &k, int n)
{
  Builder<double> b;
  std::vector<uint32_t> keys;
  for (int y = 0; y <= n; y++) {
    for (int x = 0; x <= n; x++) {
      const double dx = x - n / 2.0, dy = y - n / 2.0;
      keys.push_back(b.vertex(pid(keys.size() + 1), {double(x), double(y), n / (1 + 0.1 * (dx * dx + dy * dy))}));
    }
  }
  uint64_t f = 0;
  for (uint32_t y = 0; y < uint32_t(n); y++) {
    for (uint32_t x = 0; x < uint32_t(n); x++) {
      const uint32_t w = uint32_t(n + 1), p = y * w + x;
      b.face(pid(++f, 1), {{keys[p], keys[p + 1], keys[p + w + 1]}});
      b.face(pid(++f, 1), {{keys[p], keys[p + w + 1], keys[p + w]}});
    }
  }
  BuildReport rep;
  RegionReport regions;
  return b.build(k, rep) && build_regions(k, regions);
}

void test_work()
{
  const int n = 24;
  const uint64_t faces = uint64_t(2 * n * n);
  Complex<double> k;
  Journal<double> j;
  UT_CHECK(hill(k, n));
  EditorOptions opt{ValidateMode::Local};
  CrossingWork work;
  opt.crossing_work = &work;
  Editor<double> ed(k, &j, nullptr, opt);
  std::vector<VertRef> verts;
  std::vector<geom::Point<double>> stay, up;
  k.verts.for_each_live([&](uint32_t v) {
    verts.push_back(VertRef(v));
    stay.push_back(k.pos(VertRef(v)));
    up.push_back(k.pos(VertRef(v)) + geom::Point<double>(0.25, 0.5, 1));
  });

  /* everything moves. A face has 12 neighbours at its corners inside the sheet, so 6 pairs a face with each once */
  EXPECT_EDIT(ed, ed.set_positions(verts, up), EditCode::Ok);
  printf("all corners: %llu faces, %llu pairs, %llu full\n", (unsigned long long)work.faces,
         (unsigned long long)work.pairs, (unsigned long long)work.full);
  UT_CHECK(work.faces == faces);
  UT_CHECK(work.pairs > 5 * faces && work.pairs < 9 * faces);
  UT_CHECK(work.full < work.pairs / 10); /* a sheet without folds: the cheap test settles nearly every pair */

  /* all are listed and one moves: the work is that of listing only this one */
  const size_t one = verts.size() / 2;
  work = {};
  std::vector<geom::Point<double>> to = up;
  to[one][2] += 0.125;
  EXPECT_EDIT(ed, ed.set_positions(verts, to), EditCode::Ok);
  const CrossingWork listed_all = work;
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  work = {};
  EXPECT_EDIT(ed, ed.set_positions(std::span(verts).subspan(one, 1), std::span(to).subspan(one, 1)), EditCode::Ok);
  UT_CHECK(listed_all.faces == 6 && work.faces == 6);
  UT_CHECK(listed_all.pairs == work.pairs && listed_all.full == work.full && work.pairs > 0);

  /* none moves */
  work = {};
  EXPECT_EDIT(ed, ed.set_positions(verts, to), EditCode::Ok);
  UT_CHECK(work.faces == 0 && work.pairs == 0);
}

} // namespace

int main(int argc, char **argv)
{
  const int rounds = argc > 1 ? atoi(argv[1]) : 8; /* meshes for each kind of place */
  const uint64_t seed = argc > 2 ? strtoull(argv[2], nullptr, 0) : 20261228;
  topo::register_column_types();
  test_pairs<double>();
  test_pairs<float>();
  test_pairs<geom::Lattice>();
  test_by_hand<double>();
  test_by_hand<float>();
  test_by_hand<geom::Lattice>();
  test_work();
  test_against_reference<double>("double", seed, rounds);
  test_against_reference<float>("float", seed + 100000, rounds);
  test_against_reference<geom::Lattice>("lattice", seed + 200000, rounds);
  return ut_test_end();
}
