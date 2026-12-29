/* The search for the first few crossing faces (topo/first_crossings.h, plan 2026-12-28-crossing-sheets, question 3): it finds
 * what validate() finds, it ends early, and it keeps to its budget. Work is counted, not timed. */

#include "support/crossing_sheets.h"
#include "support/splitmix64.h"
#include "ut_test.h"

#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/first_crossings.h"
#include "ubertopo/topo/triangle_apart.h"
#include "ubertopo/topo/triangle_pair.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <utility>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::CrossingSheets;
using test::I3;

namespace {

using RowPairs = std::set<std::pair<uint32_t, uint32_t>>;

template <geom::CoordType C> FirstCrossings search(const Complex<C> &k, uint32_t most = 4, uint64_t effort = 0)
{
  FirstCrossings s;
  s.most = most;
  s.effort = effort;
  first_crossings<C>(k, s);
  return s;
}
RowPairs rows(const FirstCrossings &s)
{
  RowPairs out;
  for (const FirstCrossings::Pair &p : s.pairs) {
    UT_CHECK(p.face < p.other);
    UT_CHECK(out.insert({p.face, p.other}).second);
  }
  return out;
}
template <geom::CoordType C> RowPairs by_validate(const Complex<C> &k)
{
  const ValidationReport rep = validate(k, ValidateLevel::Global);
  UT_CHECK(rep.total == uint32_t(rep.issues.size())); /* none left out */
  RowPairs out;
  for (const ValidationIssue &i : rep.issues) {
    if (i.code == ValidateCode::FaceIntersection) {
      out.insert(std::minmax(i.index, i.other_face));
    }
  }
  return out;
}

int64_t pick(SplitMix64 &r, int64_t n)
{
  return int64_t(r.next() % uint64_t(n));
}

/** Triangles with corners on a small grid. Within a part they share corners and edges, so all kinds of contact come up:
 * at a corner, along an edge, in one plane, and through each other. */
template <geom::CoordType C> void random_triangles(uint64_t seed, int count, int64_t size, int parts, size_t &crossing, size_t &none)
{
  SplitMix64 r(seed);
  CrossingSheets<C> s;
  std::set<std::pair<int, std::set<I3>>> had;
  while (s.faces < count) {
    I3 p[3];
    for (I3 &x : p) {
      x = {pick(r, size), pick(r, size), pick(r, size)};
    }
    int64_t a[3], b[3];
    for (int i = 0; i < 3; i++) {
      a[i] = p[1][i] - p[0][i];
      b[i] = p[2][i] - p[0][i];
    }
    const bool flat = a[1] * b[2] == a[2] * b[1] && a[2] * b[0] == a[0] * b[2] && a[0] * b[1] == a[1] * b[0];
    const int part = int(pick(r, parts));
    if (!flat && had.insert({part, {p[0], p[1], p[2]}}).second) {
      s.face(part, {{p[0], p[1], p[2]}}, false);
    }
  }
  if (!s.build()) {
    return;
  }
  const RowPairs want = by_validate(s.k);
  const FirstCrossings all = search(s.k, 1000000);
  UT_CHECK(!all.more && !all.gave_up && all.left_out.empty());
  UT_CHECK(rows(all) == want);
  const FirstCrossings few = search(s.k);
  const RowPairs some = rows(few);
  UT_CHECK(some.size() == std::min<size_t>(4, want.size()) && few.more == (want.size() > 4));
  UT_CHECK(std::includes(want.begin(), want.end(), some.begin(), some.end()));
  crossing += want.size();
  none += want.empty();
}

template <geom::CoordType C> void test_against_validate()
{
  size_t crossing = 0, none = 0;
  for (uint64_t seed = 0; seed < 150; seed++) {
    random_triangles<C>(seed, 3 + int(seed % 5), 4 + int64_t(seed % 7), 1 + int(seed % 3), crossing, none);
  }
  for (uint64_t seed = 1000; seed < 1010; seed++) {
    random_triangles<C>(seed, 22, 12, 2, crossing, none);
  }
  UT_CHECK(crossing > 200 && none > 5);
}

template <geom::CoordType C> void row_of_cards(CrossingSheets<C> &s, int n, bool crossed)
{
  for (int i = 0; i < n; i++) {
    const int64_t x = 40 * i;
    s.face(2 * i, {{{x, 0, 0}, {x + 16, 0, 0}, {x + 16, 16, 0}, {x, 16, 0}}}, false);
    const int64_t z = crossed ? -8 : 8;
    s.face(2 * i + 1, {{{x + 4, 8, z}, {x + 12, 8, z}, {x + 12, 8, z + 16}, {x + 4, 8, z + 16}}}, false);
  }
}

/** It ends once enough is known: far from every triangle is looked at. */
void test_early_end()
{
  CrossingSheets<double> s;
  row_of_cards(s, 10000, true);
  if (!s.build()) {
    return;
  }
  const FirstCrossings few = search(s.k);
  UT_CHECK(few.pairs.size() == 4 && few.more && !few.gave_up);
  UT_CHECK(few.triangles == 40000 && few.searched <= 32 * 512);
  UT_CHECK(few.exact <= 32 * 5 * 4);
  const FirstCrossings again = search(s.k);
  UT_CHECK(rows(few) == rows(again) && few.spent == again.spent && few.searched == again.searched);
  const FirstCrossings all = search(s.k, 1000000);
  UT_CHECK(all.pairs.size() == 10000 && !all.more && all.searched == 40000);
}

/** Ordinary boxes: the quick test settles every pair. */
void test_quick_test()
{
  CrossingSheets<double> s;
  for (int i = 0; i < 100; i++) {
    s.box(i, {40 * i, 0, 0}, {40 * i + 16, 16, 16}, false);
  }
  if (!s.build()) {
    return;
  }
  const FirstCrossings r = search(s.k);
  UT_CHECK(r.pairs.empty() && !r.gave_up && r.searched == 1200 && r.tested > 1200 && r.exact == 0);
  UT_CHECK(r.spent * 2 < crossing_effort(r.triangles));
}

/** Slanted sheets close above each other: every box meets every other, and nothing crosses. */
void test_budget()
{
  CrossingSheets<double> s;
  for (int i = 0; i < 300; i++) {
    s.face(i, {{{0, 0, i}, {1024, 0, 1024 + i}, {1024, 1024, 1024 + i}, {0, 1024, i}}}, false);
  }
  if (!s.build()) {
    return;
  }
  const FirstCrossings all = search(s.k, 4, 1000000000);
  UT_CHECK(all.pairs.empty() && !all.gave_up && all.searched == 600);
  const FirstCrossings part = search(s.k, 4, all.spent / 4);
  UT_CHECK(part.pairs.empty() && part.gave_up && part.searched < 600);
  UT_CHECK(part.spent < all.spent / 2);
}

/** Pairs in which a corner of the one lies on the other's plane up to rounding, a little before or behind it. The quick
 * test may not settle those that touch. */
void test_rounding()
{
  SplitMix64 r(7);
  const auto unit = [&] { return double(r.next() >> 11) * 0x1p-53; };
  Builder<double> b;
  const int n = 4000;
  const auto root = ident::derive(ident::tag::TestOnly, std::string_view("rounding"));
  uint32_t v = 0;
  for (int i = 0; i < n; i++) {
    litestl::math::double3 p[2][3]; /* the triangle, and the one that meets it */
    for (auto &corner : p[0]) {
      for (int x = 0; x < 3; x++) {
        corner[x] = unit();
      }
    }
    const double s = 0.1 + 0.4 * unit(), t = 0.1 + 0.4 * unit();
    for (int x = 0; x < 3; x++) {
      const int y = (x + 1) % 3, z = (x + 2) % 3;
      const auto e = [&](int c, int axis) { return p[0][c][axis] - p[0][0][axis]; };
      const double normal = e(1, y) * e(2, z) - e(1, z) * e(2, y);
      p[1][0][x] = p[0][0][x] + s * e(1, x) + t * e(2, x) + (i % 4) * 2e-15 * normal;
      p[1][1][x] = p[1][0][x] + normal + 0.1 * e(1, x);
      p[1][2][x] = p[1][0][x] + normal - 0.1 * e(2, x);
    }
    for (int f = 0; f < 2; f++) {
      uint32_t c[3];
      for (int j = 0; j < 3; j++) {
        c[j] = b.vertex(ident::derive_generator(root, "v", v++), p[f][j]);
      }
      const uint32_t size = 3;
      b.face(ident::derive_generator(root, "f", i, f), c, {&size, 1});
    }
  }
  Complex<double> k;
  BuildReport br;
  const bool built = b.build(k, br);
  UT_CHECK(built);
  if (!built) {
    return;
  }
  std::map<std::pair<uint64_t, uint64_t>, uint32_t> row;
  k.faces.for_each_live([&](uint32_t f) { row[{k.face_id(FaceRef(f)).hi, k.face_id(FaceRef(f)).lo}] = f; });
  Skeleton<double> sk(k);
  int apart = 0, touch = 0, wrong = 0;
  for (int i = 0; i < n; i++) {
    uint32_t f[2];
    std::array<uint32_t, 3> c[2];
    vdetail::QuickTri q[2];
    for (int s = 0; s < 2; s++) {
      const ident::PersistentId id = ident::derive_generator(root, "f", i, s);
      f[s] = row[{id.hi, id.lo}];
      int j = 0;
      k.for_each_loop(FaceRef(f[s]), [&](LoopRef l) {
        k.for_each_coedge(l, [&](CoedgeRef x) {
          c[s][j] = q[s].v[j] = k.start_vert(x).i;
          q[s].side[j] = k.edge_of(x).i;
          for (int a = 0; a < 3; a++) {
            q[s].p[j][a] = sk.pos(q[s].v[j])[a];
          }
          j++;
        });
      });
      q[s].set_normal();
    }
    const bool quick = vdetail::surely_apart(q[0], q[1]);
    const bool exact = vdetail::triangles_cross<double>(k, sk, f[0], c[0], f[1], c[1]);
    apart += quick;
    touch += exact;
    wrong += quick && exact;
  }
  UT_CHECK(wrong == 0);
  UT_CHECK(apart > 500 && touch > 200); /* all kinds come up */
}

/** A triangle that stands on a diagonal of a quad shares two corners with it and no edge, so it touches it. */
void test_on_a_diagonal()
{
  for (const bool other : {false, true}) {
    CrossingSheets<double> s;
    s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}}, false);
    if (other) {
      s.face(0, {{{16, 0, 0}, {0, 16, 0}, {8, 8, 16}}}, false);
    }
    else {
      s.face(0, {{{0, 0, 0}, {16, 16, 0}, {8, 8, 16}}}, false);
    }
    if (s.build()) {
      UT_CHECK(search(s.k).pairs.size() == 1);
    }
  }
}

/** A face with so many triangles that several parts of the search find the same pair. It is listed once. */
void test_once()
{
  for (int order = 0; order < 6; order++) {
    CrossingSheets<double> s(order);
    std::vector<I3> strip;
    for (int i = 0; i <= 1000; i++) {
      strip.push_back({i, 0, 0});
    }
    for (int i = 1000; i >= 0; i--) {
      strip.push_back({i, 16, 0});
    }
    s.face(0, {strip}, false);
    s.face(1, {{{4, 8, -8}, {996, 8, -8}, {996, 8, 8}, {4, 8, 8}}}, false);
    if (s.build()) {
      const FirstCrossings r = search(s.k);
      UT_CHECK(r.pairs.size() == 1 && !r.more && !r.gave_up && r.triangles == 2002);
    }
  }
}

/** Two triangles of one plane on the same side of an edge: they are left out if the edge is named as tied. */
void test_tied()
{
  CrossingSheets<double> s;
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {16, 16, 0}, {0, 16, 0}}}, false);
  s.face(0, {{{0, 0, 0}, {16, 0, 0}, {8, 8, 0}}}, false);
  if (!s.build()) {
    return;
  }
  UT_CHECK(search(s.k).pairs.size() == 1);
  std::vector<uint32_t> tied;
  s.k.edges.for_each_live([&](uint32_t e) {
    int n = 0;
    s.k.for_each_radial(EdgeRef(e), [&](CoedgeRef) { n++; });
    if (n == 2) {
      tied.push_back(e);
    }
  });
  UT_CHECK(tied.size() == 1);
  FirstCrossings r;
  r.tied = tied;
  first_crossings<double>(s.k, r);
  UT_CHECK(r.pairs.empty() && !r.more);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_against_validate<double>();
  test_against_validate<float>();
  test_against_validate<geom::Lattice>();
  test_early_end();
  test_quick_test();
  test_budget();
  test_tied();
  test_rounding();
  test_on_a_diagonal();
  test_once();
  return ut_test_end();
}
