/* How the checks for crossing faces leave out the pairs that may cross (plan 2026-12-28-crossing-sheets, stage 4): the
 * faces that may cross lie in a tree of their own, which none of them asks. Counts of the work, in place of times; the
 * reports and their order against a plain loop over all pairs; and the list of permitted pairs, AllowedCrossings. */

#include "support/crossing_reference.h"
#include "support/crossing_sheets.h"
#include "support/splitmix64.h"
#include "ut_test.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using test::CrossingSheets;
using test::I3;
using litestl::test::SplitMix64;

namespace {

using RowPair = std::pair<uint32_t, uint32_t>;
using RowPairs = std::vector<RowPair>;

/** The filter of an edit that touched every face and edge of a complex, or some faces. */
template <geom::CoordType C> struct Bench {
  TessCache<C> tess;
  FaceGrid grid;
  ValidateFilter all;

  explicit Bench(const Complex<C> &k)
  {
    tess.build(k);
    grid.build(k, tess);
    all.tess = &tess;
    k.faces.for_each_live([&](uint32_t f) { all.faces.append(f); });
    k.edges.for_each_live([&](uint32_t e) { all.edges.append(e); });
  }
  ValidationReport check(const Complex<C> &k, ValidateFilter flt, CrossingSearch search, CrossingWork *work = nullptr) const
  {
    flt.search = search;
    flt.work = work;
    ValidationReport rep;
    validate_global_grid<C>(k, rep, flt, grid);
    return rep;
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

bool nothing_tested(const CrossingWork &w)
{
  return w.pairs == 0 && w.full == 0;
}
bool nothing_found(const CrossingWork &w)
{
  return nothing_tested(w) && w.faces == 0 && w.trees == 0 && w.candidates == 0;
}

/** Cards of one size with their middles in a cube, each a part of its own. */
template <geom::CoordType C> void add_cards(CrossingSheets<C> &s, SplitMix64 &r, int n, int64_t cube, int marked_percent, int64_t x = 0)
{
  for (int i = 0; i < n; i++) {
    const auto any = [&](int64_t most) { return r.range(int(-most), int(most)); };
    const I3 m = {x + int64_t(r.below(uint64_t(cube))), int64_t(r.below(uint64_t(cube))), int64_t(r.below(uint64_t(cube)))};
    I3 a, b;
    bool wide = false; /* else the two lie along each other */
    while (!wide) {
      a = {any(12), any(12), any(12)};
      b = {any(12), any(12), any(12)};
      const int64_t n0 = a[1] * b[2] - a[2] * b[1], n1 = a[2] * b[0] - a[0] * b[2], n2 = a[0] * b[1] - a[1] * b[0];
      wide = n0 * n0 + n1 * n1 + n2 * n2 > 2000;
    }
    const auto at = [&](int u, int v) { return I3{m[0] + u * a[0] + v * b[0], m[1] + u * a[1] + v * b[1], m[2] + u * a[2] + v * b[2]}; };
    s.face(s.faces, {{at(-1, -1), at(1, -1), at(1, 1), at(-1, 1)}}, int(r.below(100)) < marked_percent);
  }
}

/* ---- the work ---- */

/** However dense the marked cards lie, no pair of them is found. */
void test_no_pairs()
{
  for (const int64_t cube : {200, 30}) {
    CrossingSheets<double> s;
    SplitMix64 r(1);
    add_cards(s, r, 600, cube, 100);
    if (!s.build()) {
      return;
    }
    const Bench<double> b(s.k);

    CrossingWork full;
    ValidationReport rep;
    validate_global<double>(s.k, rep, nullptr, CrossingRule::Marked, nullptr, &full);
    UT_CHECK(rep.ok() && nothing_found(full));

    CrossingWork all;
    const ValidationReport by_all = b.check(s.k, b.all, CrossingSearch::Auto, &all);
    UT_CHECK(by_all.ok() && nothing_found(all));

    /* a 16th of them: still without the grid, as no tree has to be built */
    ValidateFilter some = b.all, one = b.all;
    some.faces.resize(600 / 16);
    one.faces.resize(1);
    CrossingWork few, small;
    const ValidationReport by_some = b.check(s.k, some, CrossingSearch::Auto, &few);
    UT_CHECK(by_some.ok() && nothing_found(few));
    /* one: by the grid, which finds the others, but none is tested */
    const ValidationReport by_one = b.check(s.k, one, CrossingSearch::Auto, &small);
    UT_CHECK(by_one.ok() && nothing_tested(small) && small.faces == 1 && small.trees == 0);

    /* the same with the permission off, so that the counters are known to count */
    CrossingWork never;
    ValidationReport strict;
    validate_global<double>(s.k, strict, nullptr, CrossingRule::Never, nullptr, &never);
    UT_CHECK(!strict.ok() && never.faces == 600 && never.pairs >= strict.total && never.full > 0);
  }
}

/** A part of a marked mesh has the grid if it is small: under 64 triangles, or in a mesh of more than 64 faces for each of
 * them. With the trees no face is searched for, so `faces` says which it was. */
void test_small_part()
{
  for (const int cards : {4096, 4097}) {
    CrossingSheets<double> s;
    SplitMix64 r(8);
    add_cards(s, r, cards, 200, 100);
    if (!s.build()) {
      return;
    }
    const Bench<double> b(s.k);
    for (const int n : {33, 32, 31}) {
      ValidateFilter part = b.all;
      part.faces.resize(n);
      CrossingWork work;
      const ValidationReport rep = b.check(s.k, part, CrossingSearch::Auto, &work);
      const bool tree = n == 33 || (n == 32 && cards == 4096);
      UT_CHECK(rep.ok() && nothing_tested(work) && work.trees == 0 && work.faces == (tree ? 0u : uint32_t(n)));
    }
  }
}

/** Marked cards and solids that stand apart: each asks the solids only, and nothing is near. */
void test_beside_solids()
{
  CrossingSheets<double> s;
  SplitMix64 r(2);
  add_cards(s, r, 400, 40, 100);
  for (int i = 0; i < 20; i++) {
    s.box(5000 + i, {500 + 20 * i, 0, 0}, {510 + 20 * i, 10, 10}, i % 2 == 0);
  }
  if (!s.build()) {
    return;
  }
  const Bench<double> b(s.k);
  CrossingWork full;
  ValidationReport rep;
  validate_global<double>(s.k, rep, nullptr, CrossingRule::Marked, nullptr, &full);
  /* the sides of one box are neighbours: 12 pairs of its 15 share an edge */
  UT_CHECK(rep.ok() && full.faces == 520 && full.pairs == 20 * 12);

  /* 800 triangles of cards and 240 of boxes */
  ValidateFilter cards = b.all;
  cards.faces.clear();
  s.k.faces.for_each_live([&](uint32_t f) {
    if (may_cross<double>(s.k, FaceRef(f))) {
      cards.faces.append(f);
    }
  });
  UT_CHECK(cards.faces.size() == 400);
  CrossingWork all, only_cards, few;
  const ValidationReport by_all = b.check(s.k, b.all, CrossingSearch::Auto, &all);
  UT_CHECK(by_all.ok() && all.trees == 2 && all.faces == 520 && all.pairs > 0);
  const ValidationReport by_cards = b.check(s.k, cards, CrossingSearch::Auto, &only_cards);
  UT_CHECK(by_cards.ok() && only_cards.trees == 1 && only_cards.faces == 400 && nothing_tested(only_cards));
  /* 60 cards have 120 triangles, half as many as the boxes; 59 are too few */
  for (const int n : {60, 59}) {
    cards.faces.resize(n);
    few = {};
    const ValidationReport by_few = b.check(s.k, cards, CrossingSearch::Auto, &few);
    UT_CHECK(by_few.ok() && nothing_tested(few) && few.trees == (n == 60 ? 1u : 0u));
  }
}

/* ---- the reports ---- */

/** What crosses in @p k, by the slow check. The caller sees to it that there are at most 256. */
template <geom::CoordType C> RowPairs met_in(const Complex<C> &k, const Bench<C> &b)
{
  ValidationReport rep;
  test::crossing_reference::crossings_by_reference<C>(k, rep, b.all, b.grid);
  UT_CHECK(rep.issues.size() == rep.total);
  RowPairs out;
  for (const ValidationIssue &i : rep.issues) {
    if (i.code == ValidateCode::FaceIntersection) {
      out.push_back({i.index, i.other_face});
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

/** The unfiltered check reports the pairs of @p met that aren't allowed, in ascending order and cut off at the cap, and lists
 * the others, whatever the length of the list. @p wires: how many wires go through a face. */
template <geom::CoordType C> void check_full(const Complex<C> &k, const RowPairs &met, uint32_t wires)
{
  RowPairs refused, allowed;
  for (const RowPair &p : met) {
    const bool may = may_cross<C>(k, FaceRef(p.first)) && may_cross<C>(k, FaceRef(p.second));
    (may ? allowed : refused).push_back(p);
  }
  ValidationReport plain;
  validate_global<C>(k, plain);
  UT_CHECK(plain.total == refused.size() + wires);
  UT_CHECK(plain.issues.size() == std::min(plain.total, ValidationReport::kCap));
  for (size_t i = 0; i < std::min(refused.size(), size_t(plain.issues.size())); i++) {
    const ValidationIssue &x = plain.issues[int(i)];
    UT_CHECK(x.code == ValidateCode::FaceIntersection && x.index == refused[i].first && x.other_face == refused[i].second);
    UT_CHECK(x.crossing == crossing_note<C>(k, FaceRef(x.index), FaceRef(x.other_face)));
  }
  for (const size_t most : {size_t(256), allowed.size() + 1, allowed.size(), allowed.size() - 1, allowed.size() / 2, size_t(0)}) {
    if (most > allowed.size() + 256) {
      continue; /* none allowed, less one */
    }
    AllowedCrossings list;
    list.most = uint32_t(most);
    ValidationReport with_list;
    validate_global<C>(k, with_list, nullptr, CrossingRule::Marked, &list);
    UT_CHECK(same(with_list, plain));
    UT_CHECK(list.more == (allowed.size() > most));
    UT_CHECK(list.pairs == RowPairs(allowed.begin(), allowed.begin() + std::ptrdiff_t(std::min(most, allowed.size()))));
  }
}

/** @p tree has the issues of @p grid in their order, and nothing else but wires. An unlisted wire is checked if it is near a
 * listed face, and the grid sees only cells that the wire goes through, the tree its whole box. So the tree can find an old
 * fault further along such a wire. */
bool same_but_wires(const ValidationReport &tree, const ValidationReport &grid)
{
  int at = 0;
  for (const ValidationIssue &x : tree.issues) {
    const ValidationIssue *y = at < int(grid.issues.size()) ? &grid.issues[at] : nullptr;
    if (y && x.code == y->code && x.index == y->index && x.other_face == y->other_face && x.crossing == y->crossing) {
      at++;
    }
    else if (x.code != ValidateCode::WireCrossesFace) {
      return false;
    }
  }
  return at == int(grid.issues.size());
}

/** The check for edits, on random parts of the mesh: the trees say the same as the grid, which finds permitted pairs and
 * drops them. */
template <geom::CoordType C> void check_filtered(const Complex<C> &k, const Bench<C> &b, SplitMix64 &r)
{
  for (const int percent : {100, 60, 25, 3}) {
    ValidateFilter flt = b.all;
    flt.faces.clear();
    flt.edges.clear(); /* so that wires are found from the faces only */
    for (const uint32_t f : b.all.faces) {
      if (int(r.below(100)) < percent) {
        flt.faces.append(f);
        if (r.below(8) == 0) {
          flt.kept.append(f);
        }
      }
    }
    CrossingWork grid, tree;
    const ValidationReport want = b.check(k, flt, CrossingSearch::Grid, &grid);
    const ValidationReport got = b.check(k, flt, CrossingSearch::Tree, &tree);
    const ValidationReport by_rule = b.check(k, flt, CrossingSearch::Auto);
    UT_CHECK(same_but_wires(got, want) && (percent < 100 || same(got, want)));
    UT_CHECK(same(by_rule, want) || same(by_rule, got));
    UT_CHECK(grid.pairs == tree.pairs && grid.full == tree.full);
  }
}

struct Seen {
  size_t refused = 0, allowed = 0, sleeping = 0;
  uint32_t wires = 0;
};

/** Marked and unmarked cards, solids of which some have the mark, and wires, all through each other. */
template <geom::CoordType C> void test_random(const char *name)
{
  Seen seen;
  for (int round = 0; round < 24; round++) {
    SplitMix64 r(700 + uint64_t(round));
    CrossingSheets<C> s(round);
    const int percents[6] = {50, 90, 10, 100, 0, 50};
    add_cards(s, r, 60, 70, percents[round % 6]);
    if (round % 2) {
      for (int i = 0; i < 4; i++) { /* apart from each other, so that their regions are right */
        const int64_t y = int64_t(r.below(50));
        s.box(2000 + i, {18 * i, y, y}, {18 * i + 9, y + 9, y + 9}, r.coin());
      }
    }
    if (round % 3) {
      for (int i = 0; i < 8; i++) {
        const auto c = [&] { return int64_t(r.below(70)); };
        const I3 from = {c(), c(), c()}, to = {c(), c(), c()};
        s.wire(3000 + i, from, {to[0], to[1], from[2] == to[2] ? to[2] + 1 : to[2]});
      }
    }
    if (!s.build()) {
      continue;
    }
    const Bench<C> b(s.k);
    const RowPairs met = met_in<C>(s.k, b);
    /* a wire is reported once, with the first face that it meets */
    const ValidationReport grid = b.check(s.k, b.all, CrossingSearch::Grid);
    const uint32_t wires = grid.count(ValidateCode::WireCrossesFace);
    check_full<C>(s.k, met, wires);
    check_filtered<C>(s.k, b, r);
    seen.wires += wires;
    for (const RowPair &p : met) {
      const bool may = may_cross<C>(s.k, FaceRef(p.first)) && may_cross<C>(s.k, FaceRef(p.second));
      seen.allowed += may;
      seen.refused += !may;
      seen.sleeping += s.marked(FaceRef(p.first)) && s.marked(FaceRef(p.second)) && !may;
    }
  }
  UT_CHECK(seen.refused > 0 && seen.allowed > 0 && seen.sleeping > 0 && seen.wires > 0);
  printf("%s: %zu pairs refused, %zu of them with a sleeping mark, %zu allowed, %u wires\n", name, seen.refused, seen.sleeping,
         seen.allowed, seen.wires);
}

/** @p nx walls, each through all of @p ny others. By number, what crosses is known without a check. */
void add_walls(CrossingSheets<double> &s, int nx, int ny, const std::function<bool(int)> &marked)
{
  for (int i = 0; i < nx; i++) {
    s.face(i, {{{4 * i + 2, 0, 0}, {4 * i + 2, 4 * ny, 0}, {4 * i + 2, 4 * ny, 4}, {4 * i + 2, 0, 4}}}, marked(i));
  }
  for (int i = 0; i < ny; i++) {
    s.face(nx + i, {{{0, 4 * i + 2, 1}, {4 * nx, 4 * i + 2, 1}, {4 * nx, 4 * i + 2, 3}, {0, 4 * i + 2, 3}}}, marked(nx + i));
  }
}

RowPairs met_by_walls(const CrossingSheets<double> &s, int nx, int ny)
{
  std::vector<uint32_t> row;
  for (int i = 0; i < nx + ny; i++) {
    row.push_back(s[i].i);
  }
  RowPairs met;
  for (int i = 0; i < nx; i++) {
    for (int j = 0; j < ny; j++) {
      met.push_back(std::minmax(row[size_t(i)], row[size_t(nx + j)]));
    }
  }
  std::sort(met.begin(), met.end());
  return met;
}

/** More faults than a report holds: the same ones are left out. */
void test_cap()
{
  for (const int unmarked : {40, 20, 7, 1}) { /* of 40: 400 pairs, and fewer */
    CrossingSheets<double> s(unmarked);
    add_walls(s, 20, 20, [&](int i) { return i * 7 % 40 >= unmarked; });
    if (s.build()) {
      check_full<double>(s.k, met_by_walls(s, 20, 20), 0);
      SplitMix64 r(3);
      check_filtered<double>(s.k, Bench<double>(s.k), r);
    }
  }
}

/** The list is full with 256 pairs, and one more ends the search. */
void test_list()
{
  for (const int ny : {16, 17, 64}) {
    CrossingSheets<double> s;
    add_walls(s, 16, ny, [](int) { return true; });
    if (!s.build()) {
      return;
    }
    const uint32_t faces = uint32_t(16 + ny);
    AllowedCrossings list;
    CrossingWork work;
    ValidationReport rep;
    validate_global<double>(s.k, rep, nullptr, CrossingRule::Marked, &list, &work);
    UT_CHECK(rep.ok() && list.pairs.size() == 256 && list.more == (ny > 16));
    UT_CHECK(nothing_found(work)); /* the search for faults has no part in it */
    UT_CHECK(list.tested == (ny > 16 ? 257u : 256u)); /* here every pair of boxes that meet crosses */
    UT_CHECK(ny == 16 ? list.searched == faces : list.searched <= faces);
  }
  /* 3000 cards in a heap: a few faces have all the pairs that are wanted */
  CrossingSheets<double> s;
  SplitMix64 r(4);
  add_cards(s, r, 3000, 40, 100);
  if (s.build()) {
    AllowedCrossings list;
    ValidationReport rep;
    validate_global<double>(s.k, rep, nullptr, CrossingRule::Marked, &list);
    UT_CHECK(rep.ok() && list.pairs.size() == 256 && list.more);
    printf("a heap of 3000 cards: %u faces searched, %llu pairs tested\n", list.searched, (unsigned long long)list.tested);
    UT_CHECK(list.searched < 30 && list.tested < 5000);
  }
}

/* ---- few faces, and odd ones ---- */

void test_few()
{
  /* which of the walls have the mark: all, none, one, all but one */
  for (int which = 0; which < 4; which++) {
    CrossingSheets<double> s(which);
    add_walls(s, 5, 5, [&](int i) { return which == 0 || (which == 2 && i == 3) || (which == 3 && i != 3); });
    if (!s.build()) {
      continue;
    }
    check_full<double>(s.k, met_by_walls(s, 5, 5), 0);
    SplitMix64 r(5);
    const Bench<double> b(s.k);
    check_filtered<double>(s.k, b, r);
    CrossingWork full, tree;
    ValidationReport rep;
    validate_global<double>(s.k, rep, nullptr, CrossingRule::Marked, nullptr, &full);
    UT_CHECK(rep.total == (which == 0 ? 0u : which == 3 ? 5u : 25u));
    UT_CHECK(full.faces == (which == 0 ? 0u : 10u));
    b.check(s.k, b.all, CrossingSearch::Tree, &tree);
    UT_CHECK(tree.trees == (which == 0 ? 0u : which == 1 ? 1u : 2u));
  }
  {
    CrossingSheets<double> s; /* no faces, with a wire and without */
    for (const bool wire : {false, true}) {
      if (wire) {
        s.wire(1, {0, 0, 0}, {5, 0, 0});
      }
      if (!s.build()) {
        return;
      }
      const Bench<double> b(s.k);
      AllowedCrossings list;
      ValidationReport rep;
      validate_global<double>(s.k, rep, nullptr, CrossingRule::Marked, &list);
      UT_CHECK(rep.ok() && list.pairs.empty() && !list.more);
      for (const CrossingSearch search : {CrossingSearch::Auto, CrossingSearch::Grid, CrossingSearch::Tree}) {
        const ValidationReport flt = b.check(s.k, b.all, search);
        UT_CHECK(flt.ok());
      }
      s = CrossingSheets<double>();
    }
  }
}

#ifdef NDEBUG
/** A face with a corner that is nowhere has no box. The others are checked as if it weren't there. No operation lets such a
 * corner in, and builds with assertions stop at it (litestl's predicates check their input), so this is for the others. */
void test_no_box()
{
  for (const bool marked : {false, true}) {
    CrossingSheets<double> s;
    add_walls(s, 3, 3, [](int i) { return i != 0; });
    const int lost = s.face(100, {{{0, 0, 2}, {12, 0, 2}, {12, 12, 2}, {0, 12, 2}}}, marked);
    if (!s.build()) {
      return;
    }
    s.k.verts.get<"pos">().set(s.corner(100, {0, 0, 2}).i, geom::Point<double>(NAN, NAN, NAN));
    const Bench<double> b(s.k);
    ValidateFilter others = b.all;
    others.faces.clear();
    for (const uint32_t f : b.all.faces) {
      if (f != s[lost].i) {
        others.faces.append(f);
      }
    }
    const ValidationReport want = b.check(s.k, others, CrossingSearch::Grid), got = b.check(s.k, others, CrossingSearch::Tree);
    UT_CHECK(want.total == 3 && same(got, want));
    /* the face itself is a fault before anything is searched */
    ValidationReport full;
    validate_global<double>(s.k, full);
    UT_CHECK(full.total == 1 && full.count(ValidateCode::LoopIntersection) == 1);
  }
}
#endif

/** A wire through a marked sheet, in a mesh where no other face would ask for marked ones. */
void test_wires()
{
  for (const bool solid : {false, true}) {
    CrossingSheets<double> s;
    add_walls(s, 10, 10, [](int) { return true; });
    s.wire(100, {1, 5, 2}, {3, 5, 2});   /* through the first wall */
    s.wire(101, {1, 5, 9}, {3, 5, 9});   /* over it */
    s.wire(102, {90, 5, 9}, {93, 5, 9}); /* far away */
    if (solid) {
      s.box(200, {60, 0, 0}, {70, 9, 9});
    }
    if (!s.build()) {
      return;
    }
    const Bench<double> b(s.k);
    ValidationReport full;
    validate_global<double>(s.k, full);
    UT_CHECK(full.total == 1 && full.count(ValidateCode::WireCrossesFace) == 1 && full.issues[0].other_face == s[0].i);
    ValidateFilter near = b.all; /* the wall alone; the wires aren't listed */
    near.faces.clear();
    near.faces.append(s[0].i);
    near.edges.clear();
    for (const CrossingSearch search : {CrossingSearch::Grid, CrossingSearch::Tree}) {
      const ValidationReport got = b.check(s.k, near, search);
      UT_CHECK(same(got, full));
    }
  }
}

/* ---- through the editor ---- */

struct Moves {
  CrossingSheets<double> s;
  std::optional<Editor<double>> ed;
  CrossingWork work;

  bool start()
  {
    if (!s.build()) {
      return false;
    }
    EditorOptions opt{ValidateMode::Local};
    opt.crossing_work = &work;
    ed.emplace(s.k, &s.j, nullptr, opt);
    return true;
  }
  /** Moves the corners of the faces that @p which holds for by @p by, and counts the work. */
  EditCode move(const std::function<bool(FaceRef)> &which, const I3 &by)
  {
    std::vector<VertRef> verts;
    std::vector<geom::Point<double>> to;
    s.k.verts.for_each_live([&](uint32_t v) {
      bool in = false;
      s.k.for_each_edge_at(VertRef(v), [&](EdgeRef e) { s.k.for_each_radial(e, [&](CoedgeRef c) { in = in || which(s.k.face_of(c)); }); });
      if (in) {
        verts.push_back(VertRef(v));
        to.push_back(s.k.pos(VertRef(v)) + test::pt<double>(by));
      }
    });
    work = {};
    return ed->set_positions(verts, to);
  }
};

/** Undo and redo give the same hashes. */
void check_undo(Moves &m, const ident::PersistentId &before)
{
  const ident::PersistentId after = content_hash(m.s.k);
  UT_CHECK(!(after == before));
  EXPECT_EDIT(*m.ed, m.ed->undo(), EditCode::Ok);
  UT_CHECK(content_hash(m.s.k) == before);
  EXPECT_EDIT(*m.ed, m.ed->redo(), EditCode::Ok);
  UT_CHECK(content_hash(m.s.k) == after);
}

void test_moves()
{
  /* marked cards from x = -12 to 72 and a wall beyond them: a sheet or a solid, with other faces behind it. Then cards or
   * the wall's side move so far that they meet */
  for (const bool solid : {false, true}) {
    for (const bool cards_move : {true, false}) {
      Moves m;
      SplitMix64 r(6);
      add_cards(m.s, r, 150, 60, 100);
      if (solid) {
        m.s.box(1000, {200, -100, -100}, {210, 100, 100}, true);
      }
      else {
        m.s.face(1000, {{{200, -100, -100}, {200, 100, -100}, {200, 100, 100}, {200, -100, 100}}}, false);
      }
      add_cards(m.s, r, 200, 4000, 0, 400);
      if (!m.start()) {
        return;
      }
      const Complex<double> &k = m.s.k;
      const auto moved = [&](FaceRef f) { return may_cross<double>(k, f) == cards_move; };
      const ident::PersistentId start = content_hash(k);

      /* apart, and nothing is refused, though the cards run through each other */
      const EditCode near = m.move(moved, {cards_move ? 100 : -100, 0, 0});
      UT_CHECK(near == EditCode::Ok);
      UT_CHECK(m.work.trees == (cards_move ? 1u : 2u));
      UT_CHECK(!cards_move || nothing_tested(m.work));
      check_undo(m, start);

      const test::Before<double> before(k, m.s.j);
      const EditCode through = m.move(moved, {cards_move ? 60 : -60, 0, 0});
      UT_CHECK(through == EditCode::Invalid && m.work.trees == (cards_move ? 1u : 2u) && m.work.full > 0);
      const ValidationReport &rep = m.ed->report().validation;
      UT_CHECK(rep.total > 0 && rep.count(ValidateCode::FaceIntersection) == rep.issues.size());
      for (const ValidationIssue &i : rep.issues) {
        const bool a = may_cross<double>(k, FaceRef(i.index)), b = may_cross<double>(k, FaceRef(i.other_face));
        UT_CHECK(a != b && i.crossing.bound_nothing == !solid);
      }
      UT_CHECK(test::Before<double>(k, m.s.j) == before);

      /* everything together */
      const ident::PersistentId here = content_hash(k);
      const EditCode all = m.move([](FaceRef) { return true; }, {1, 2, 3});
      UT_CHECK(all == EditCode::Ok && m.work.trees == 2);
      check_undo(m, here);
    }
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_no_pairs();
  test_small_part();
  test_beside_solids();
  test_random<double>("double");
  test_random<float>("float");
  test_random<geom::Lattice>("lattice");
  test_cap();
  test_list();
  test_few();
#ifdef NDEBUG
  test_no_box();
#endif
  test_wires();
  test_moves();
  return ut_test_end();
}
