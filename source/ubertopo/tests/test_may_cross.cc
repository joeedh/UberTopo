/* Which faces may cross each other (topo/may_cross.h, plan 2026-12-28-crossing-sheets, stage 2): every kind of pair in
 * the plan's table, and random marks on random meshes, where the crossings come from the slow check of
 * support/crossing_reference.h and what bounds a solid from how the mesh is made. The two validators, and the ways in
 * which the one for edits searches, must agree. Edits are in test_may_cross_edit. */

#include "support/crossing_reference.h"
#include "support/crossing_sheets.h"
#include "support/fin_rooms.h"
#include "support/messy_meshes.h"
#include "ut_test.h"

#include <cstdio>
#include <set>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using test::CrossingSheets;
using test::I3;
using test::NumberPairs;
using test::SplitMix64;

namespace {

using RowPairs = std::set<std::pair<uint32_t, uint32_t>>;

template <geom::CoordType C> struct Bench {
  TessCache<C> tess;
  FaceGrid grid;
  ValidateFilter all; /* every face and edge */

  explicit Bench(const Complex<C> &k)
  {
    tess.build(k);
    grid.build(k, tess);
    all.tess = &tess;
    k.faces.for_each_live([&](uint32_t f) { all.faces.append(f); });
    k.edges.for_each_live([&](uint32_t e) { all.edges.append(e); });
  }
};

bool same(const ValidationReport &a, const ValidationReport &b)
{
  bool ok = a.total == b.total && a.issues.size() == b.issues.size();
  for (int i = 0; ok && i < int(a.issues.size()); i++) {
    const ValidationIssue &x = a.issues[i], &y = b.issues[i];
    ok = x.code == y.code && x.kind == y.kind && x.index == y.index && x.other_face == y.other_face && x.crossing == y.crossing;
  }
  return ok;
}

RowPairs crossings(const ValidationReport &rep)
{
  RowPairs out;
  for (const ValidationIssue &i : rep.issues) {
    if (i.code == ValidateCode::FaceIntersection) {
      UT_CHECK(i.index < i.other_face);
      out.insert({i.index, i.other_face});
    }
  }
  return out;
}

/** What the check for edits says about all of @p k: the same with each way to search, with the issues in one order. */
template <geom::CoordType C> ValidationReport by_filter(const Complex<C> &k, const Bench<C> &b, CrossingRule rule)
{
  ValidationReport first;
  CrossingWork work[3];
  for (const CrossingSearch search : {CrossingSearch::Auto, CrossingSearch::Grid, CrossingSearch::Tree}) {
    ValidateFilter flt = b.all;
    flt.search = search;
    flt.work = &work[int(search)];
    ValidationReport rep;
    validate_global<C>(k, rep, &flt, rule); /* makes a grid of its own */
    ValidationReport with_grid;
    validate_global_grid<C>(k, with_grid, flt, b.grid, rule);
    UT_CHECK(same(rep, with_grid));
    if (search == CrossingSearch::Auto) {
      first = rep;
    }
    UT_CHECK(same(rep, first));
  }
  const CrossingWork &g = work[int(CrossingSearch::Grid)], &t = work[int(CrossingSearch::Tree)];
  UT_CHECK(g.pairs == t.pairs && g.full == t.full); /* what is skipped is skipped on both ways */
  return first;
}

/** Both validators, which must find the same crossings and say the same about each. */
template <geom::CoordType C> RowPairs judged(const Complex<C> &k, CrossingRule rule, ValidationReport *out = nullptr)
{
  ValidationReport full;
  validate_global<C>(k, full, nullptr, rule);
  const Bench<C> b(k);
  const ValidationReport flt = by_filter<C>(k, b, rule);
  const RowPairs want = crossings(full);
  UT_CHECK(crossings(flt) == want);
  UT_CHECK(full.count(ValidateCode::WireCrossesFace) == flt.count(ValidateCode::WireCrossesFace));
  UT_CHECK(full.total == flt.total);
  for (const ValidationIssue &i : full.issues) {
    for (const ValidationIssue &x : flt.issues) {
      if (i.code == ValidateCode::FaceIntersection && x.code == i.code && x.index == i.index && x.other_face == i.other_face) {
        UT_CHECK(x.crossing == i.crossing);
      }
    }
  }
  if (out) {
    *out = full;
  }
  return want;
}

/* ---- the table of the plan ---- */

enum Kind { MarkedSheet, Sheet, MarkedSolid, Solid, KindCount };

constexpr bool is_solid(Kind k)
{
  return k >= MarkedSolid;
}
constexpr bool is_marked(Kind k)
{
  return k == MarkedSheet || k == MarkedSolid;
}

/* How the second one meets the first, whose side at x = 0 reaches from -8 to 8 in y and z. */
enum Meeting { Through, CornerOnIt, FlatOnIt, Apart, MeetingCount };

template <geom::CoordType C> void test_table()
{
  for (int a = 0; a < KindCount; a++) {
    for (int b = 0; b < KindCount; b++) {
      for (int m = 0; m < MeetingCount; m++) {
        if (is_solid(Kind(a)) && m == FlatOnIt) {
          continue; /* the regions of what lies on a solid's wall can't be built (TouchingShell) */
        }
        for (int64_t order = 0; order < 3; order++) {
          CrossingSheets<C> s(order);
          if (is_solid(Kind(a))) {
            s.box(0, {-16, -8, -8}, {0, 8, 8}, is_marked(Kind(a)));
          }
          else {
            s.face(0, {{{0, -8, -8}, {0, 8, -8}, {0, 8, 8}, {0, -8, 8}}}, is_marked(Kind(a)));
          }
          const int second = s.faces;
          const int64_t x = m == Through ? -4 : m == Apart ? 1 : 0;
          if (is_solid(Kind(b))) {
            if (m == CornerOnIt) { /* a tetrahedron, so that nothing but the corner touches */
              const I3 p = {0, 0, 0}, q = {8, 1, 0}, r = {8, 0, 2}, t = {8, -2, -1};
              for (const auto &l : {std::vector<I3>{p, r, q}, std::vector<I3>{p, t, r}, std::vector<I3>{p, q, t}, std::vector<I3>{q, r, t}}) {
                s.face(1, {l}, is_marked(Kind(b)));
              }
            }
            else {
              s.box(1, {x, -3, -3}, {x + 9, 3, 3}, is_marked(Kind(b)));
            }
          }
          else if (m == FlatOnIt) {
            s.face(1, {{{0, -3, -3}, {0, 3, -3}, {0, 3, 3}, {0, -3, 3}}}, is_marked(Kind(b)));
          }
          else {
            s.face(1, {{{x, 0, 0}, {x + 9, 1, 2}, {x + 9, -2, 1}}}, is_marked(Kind(b)));
          }
          if (!s.build()) {
            continue;
          }
          /* the exact check without the rule, and what the rule leaves of it */
          const RowPairs met = judged<C>(s.k, CrossingRule::Never);
          UT_CHECK(met.empty() == (m == Apart));
          ValidationReport rep;
          const RowPairs left = judged<C>(s.k, CrossingRule::Marked, &rep);
          UT_CHECK(left == (a == MarkedSheet && b == MarkedSheet ? RowPairs() : met));
          UT_CHECK(validate(s.k, ValidateLevel::Global).ok() == left.empty());
          UT_CHECK(validate(s.k, ValidateLevel::Global, CrossingRule::Never).ok() == met.empty());
          for (const ValidationIssue &i : rep.issues) {
            const bool first_is_a = [&] {
              for (int n = 0; n < second; n++) {
                if (s[n].i == i.index) {
                  return true;
                }
              }
              return false;
            }();
            const Kind one = Kind(first_is_a ? a : b), two = Kind(first_is_a ? b : a);
            const CrossingNote want = {!is_solid(one) && !is_solid(two), is_marked(one), is_marked(two), false};
            UT_CHECK(i.crossing == want);
          }
        }
      }
    }
  }
}

/** Faces of one sheet: neighbours in a sheet that is rolled up until it runs through itself. */
template <geom::CoordType C> void test_one_sheet()
{
  for (const bool marked : {true, false}) {
    CrossingSheets<C> s;
    const I3 at[6] = {{0, 0, 0}, {10, 0, 0}, {10, 0, 10}, {4, 0, 10}, {4, 0, -4}, {8, 0, -4}};
    for (int i = 0; i < 5; i++) {
      const I3 a = at[i], b = at[i + 1];
      s.face(0, {{a, b, {b[0], 8, b[2]}, {a[0], 8, a[2]}}}, marked);
    }
    if (s.build()) {
      UT_CHECK(judged<C>(s.k, CrossingRule::Never).size() == 1);
      UT_CHECK(judged<C>(s.k, CrossingRule::Marked).size() == (marked ? 0 : 1));
    }
  }
}

/** The mark allows nothing but faces that cross other faces. */
template <geom::CoordType C> void test_other_faults()
{
  {
    CrossingSheets<C> s; /* a loose wire through a marked face, and one that crosses only its plane */
    s.face(0, {{{0, 0, 0}, {8, 0, 0}, {8, 8, 0}, {0, 8, 0}}});
    s.wire(1, {2, 3, -4}, {3, 3, 5});
    s.wire(2, {12, 3, -4}, {13, 3, 5});
    if (s.build()) {
      ValidationReport rep;
      judged<C>(s.k, CrossingRule::Marked, &rep);
      UT_CHECK(rep.total == 1 && rep.count(ValidateCode::WireCrossesFace) == 1);
    }
  }
  {
    CrossingSheets<C> s; /* a face whose own outline crosses itself */
    const int f = s.face(0, {{{0, 0, 0}, {8, 0, 0}, {8, 8, 0}, {0, 8, 0}}});
    if (s.build()) {
      Editor<C> ed(s.k, nullptr);
      ed.options().validate = ValidateMode::None;
      UT_CHECK(ed.set_position(s.corner(0, {8, 8, 0}), test::pt<C>({-4, 2, 0})) == EditCode::Ok);
      UT_CHECK(s.marked(s[f]));
      UT_CHECK(validate(s.k, ValidateLevel::Global).count(ValidateCode::LoopIntersection) > 0);
    }
  }
  for (const bool marked : {true, false}) {
    CrossingSheets<C> s; /* two faces that lie on each other from a common edge: the order round the edge is unknown */
    const uint8_t mark = marked ? face_flags::MayCross : 0;
    s.face(0, {{{0, 0, 0}, {8, 0, 0}, {8, 8, 0}, {0, 8, 0}}}, marked);
    if (s.build()) {
      Editor<C> ed(s.k, &s.j);
      ed.options().validate = ValidateMode::OnCommit;
      const VertRef a = s.corner(0, {0, 0, 0}), b = s.corner(0, {8, 0, 0});
      VertRef c;
      UT_CHECK(ed.begin() == EditCode::Ok);
      EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({4, 4, 0}), test::pid(1, 77), &c), EditCode::Ok);
      EXPECT_EDIT(ed, ed.make_edge(b, c), EditCode::Ok);
      EXPECT_EDIT(ed, ed.make_edge(c, a), EditCode::Ok);
      const VertRef loop[3] = {b, a, c};
      const uint32_t three[1] = {3};
      EXPECT_EDIT(ed, ed.make_face(loop, three, test::pid(2, 77), mark), EditCode::RadialTie);
      ed.rollback();
    }
  }
}

/** Faces that are new have no regions, and so count as bounding nothing until the regions are built. */
template <geom::CoordType C> void test_new_faces()
{
  CrossingSheets<C> s;
  s.box(0, {0, 0, 0}, {8, 8, 8});
  s.face(1, {{{4, 2, 2}, {12, 2, 2}, {12, 6, 2}, {4, 6, 2}}});
  if (!s.build(false)) {
    return;
  }
  UT_CHECK(judged<C>(s.k, CrossingRule::Marked).empty());
  UT_CHECK(judged<C>(s.k, CrossingRule::Never).size() == 1);
  RegionReport rr;
  UT_CHECK(build_regions(s.k, rr));
  UT_CHECK(judged<C>(s.k, CrossingRule::Marked).size() == 1);
}

/* ---- random marks ---- */

struct Counts {
  int meshes = 0;
  size_t crossings = 0, allowed = 0, by_tree = 0;
};

template <geom::CoordType C> RowPairs by_reference(const Complex<C> &k)
{
  const Bench<C> b(k);
  ValidationReport rep;
  test::crossing_reference::crossings_by_reference<C>(k, rep, b.all, b.grid);
  UT_CHECK(rep.issues.size() == rep.total); /* else some are missing in the list */
  return crossings(rep);
}

/** @p sheet: by row, whether the face bounds nothing. */
template <geom::CoordType C>
void check_random(const Complex<C> &k, const std::vector<uint8_t> &sheet, Counts &n)
{
  const RowPairs met = by_reference<C>(k);
  RowPairs want;
  for (const auto &[f, g] : met) {
    const auto may = [&](uint32_t x) { return sheet[x] && (k.face_flags(FaceRef(x)) & face_flags::MayCross); };
    if (!(may(f) && may(g))) {
      want.insert({f, g});
    }
  }
  UT_CHECK(judged<C>(k, CrossingRule::Never) == met);
  UT_CHECK(judged<C>(k, CrossingRule::Marked) == want);
  n.meshes++;
  n.crossings += met.size();
  n.allowed += met.size() - want.size();
}

/** Rooms with fins, sheets and solids that run through each other. Then everything moves, in every mode of the editor. */
template <geom::CoordType C> void test_random_rooms(const char *name, bool turned, int rounds)
{
  Counts n;
  for (int round = 0; round < rounds; round++) {
    SplitMix64 r(5000 + uint64_t(round));
    const bool solids = round % 2 == 1;
    test::FinRooms rooms(round & 2, solids);
    rooms.random_sheets(r, 10);
    if (solids) {
      rooms.random_solids(r, 4);
    }
    rooms.random_fronts(r);
    Complex<C> k;
    Journal<C> j;
    RegionReport rr;
    const bool ok = rooms.build(k, uint64_t(round), turned ? test::FinPlace::turn(r) : test::FinPlace{}) && build_regions(k, rr);
    UT_CHECK(ok);
    if (!ok) {
      continue;
    }
    const std::vector<uint32_t> row = rooms.rows(k, uint64_t(round));
    std::vector<uint8_t> sheet(k.faces.capacity(), 0);
    std::vector<FaceRef> marked;
    const uint64_t percent = round % 3 == 0 ? 100 : 60;
    for (size_t f = 0; f < rooms.faces.size(); f++) {
      sheet[row[f]] = rooms.label(f, 0) == rooms.label(f, 1);
      if (r.below(100) < percent) {
        marked.push_back(FaceRef(row[f]));
      }
    }
    Editor<C> ed(k, &j);
    EXPECT_EDIT(ed, ed.set_may_cross(marked, true), EditCode::Ok);
    check_random<C>(k, sheet, n);
    if (turned) {
      continue;
    }
    const RowPairs want = judged<C>(k, CrossingRule::Marked);
    std::vector<VertRef> vs;
    std::vector<geom::Point<C>> to;
    k.verts.for_each_live([&](uint32_t v) {
      vs.push_back(VertRef(v));
      to.push_back(k.pos(VertRef(v)) + test::pt<C>({1, 2, 3}));
    });
    const test::Before<C> before(k, j);
    for (const ValidateMode mode : {ValidateMode::Local, ValidateMode::OnCommit, ValidateMode::Full}) {
      ed.options().validate = mode;
      const EditCode c = ed.set_positions(vs, to);
      UT_CHECK(c == (want.empty() ? EditCode::Ok : EditCode::Invalid));
      if (c == EditCode::Ok) {
        EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
        ed.options().validate = ValidateMode::None;
        UT_CHECK(content_hash(k) == before.content);
      }
      else {
        UT_CHECK(crossings(ed.report().validation) == want);
        UT_CHECK(test::Before<C>(k, j) == before);
      }
    }
  }
  UT_CHECK(n.allowed > 0 && n.allowed < n.crossings);
  printf("%s rooms%s: %d meshes, %zu crossing pairs, %zu of them allowed\n", name, turned ? ", turned" : "", n.meshes,
         n.crossings, n.allowed);
}

/** Clusters with holes, curved edges, projected faces and wires, at places of every size, without regions. */
template <geom::CoordType C> void test_random_messy(const char *name, int rounds)
{
  Counts n;
  test::MessyCounts made;
  for (int p = 0; p < int(test::Place::Count); p++) {
    if (!test::place_fits<C>(test::Place(p))) {
      continue;
    }
    for (int round = 0; round < rounds; round++) {
      SplitMix64 r(9000 + uint64_t(p) * 100 + uint64_t(round));
      test::MessyMesh<C> m(r, test::Place(p), 12, made);
      UT_CHECK(m.ok);
      if (!m.ok || validate(m.k, ValidateLevel::Global).count(ValidateCode::LoopIntersection) > 0) {
        continue;
      }
      std::vector<FaceRef> marked;
      m.k.faces.for_each_live([&](uint32_t f) {
        if (r.below(100) < 70) {
          marked.push_back(FaceRef(f));
        }
      });
      Editor<C> ed(m.k, nullptr);
      EXPECT_EDIT(ed, ed.set_may_cross(marked, true), EditCode::Ok);
      check_random<C>(m.k, std::vector<uint8_t>(m.k.faces.capacity(), 1), n);
    }
  }
  UT_CHECK(n.allowed > 0 && n.allowed < n.crossings);
  UT_CHECK(made.holes > 0 && made.curves > 0 && made.wires > 0);
  printf("%s clusters: %d meshes, %zu crossing pairs, %zu of them allowed\n", name, n.meshes, n.crossings, n.allowed);
}

/** A permitted pair is skipped before its triangles are compared. */
void test_work()
{
  for (const bool marked : {false, true}) {
    CrossingSheets<double> s;
    for (int i = 0; i < 12; i++) {
      s.face(i, {{{0, i, 0}, {40, 11 - i, 0}, {40, 11 - i, 8}, {0, i, 8}}}, marked);
    }
    if (!s.build()) {
      return;
    }
    const Bench<double> b(s.k);
    for (const CrossingSearch search : {CrossingSearch::Grid, CrossingSearch::Tree}) {
      ValidateFilter flt = b.all;
      CrossingWork work;
      flt.search = search;
      flt.work = &work;
      ValidationReport rep;
      validate_global_grid<double>(s.k, rep, flt, b.grid);
      UT_CHECK(rep.total == (marked ? 0u : 66u));
      UT_CHECK((work.pairs == 0) == marked);
    }
  }
}

template <geom::CoordType C> void test_all(const char *name)
{
  test_table<C>();
  test_one_sheet<C>();
  test_other_faults<C>();
  test_new_faces<C>();
  test_random_rooms<C>(name, false, 12);
  test_random_messy<C>(name, 3);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_all<double>("double");
  test_all<float>("float");
  test_all<geom::Lattice>("lattice");
  test_random_rooms<double>("double", true, 8);
  test_work();
  return ut_test_end();
}
