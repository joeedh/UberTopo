/* The box tree and FaceBvh (plan 2026-11-24-bvh W5, §4.3, §4.4, §4.10).
 *  - BoxTree on random integer boxes, flat, coincident, single points and
 *    exponentially spaced ones: every box in one leaf, leaves at most 4 long,
 *    node boxes containing what is below them, siblings adjacent; segments and
 *    boxes against brute force with an exact test; 0 to 5 boxes; the same tree
 *    at 1, 2, 4 and 12 bands; copies share.
 *  - FaceBvh: every triangle of T(f) in exactly one block, with its corners
 *    and winding; faces without T(f) as bad blocks; curved edges; segments
 *    against brute force.
 *  - Staleness: each column of the stamps; region rebuilds; edits, undo,
 *    barriers, compact and the geometry store, checking that a current tree
 *    always equals a fresh one.
 *  - From a TessCache (plan 2026-12-02-uv-generation W1c): every tree here
 *    equals one built as before W1c, from FaceTess face by face
 *    (support/bvh_legacy.h), byte for byte; a stale cache isn't used. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

#include "gen/bench_models.h"
#include "litestl/util/task.h"
#include "support/curve_fixture.h"
#include "support/edit_fixture.h"
#include "support/exact_box.h"
#include "support/bvh_legacy.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_tess.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using spatial::Box;
using spatial::BoxTree;
using spatial::Node;
using test::I3;

namespace {

bool meets(const int64_t p[3], const int64_t q[3], const int64_t lo[3], const int64_t hi[3])
{
  return test::segment_meets_box(p, q, lo, hi);
}

/* The tree's invariants, with box_at(pos) the input box at a leaf position.
 * Returns the number of violations. */
template <typename BoxAt> int check_tree(const BoxTree &t, uint32_t n, BoxAt &&box_at)
{
  int bad = 0;
  if (n == 0) {
    return int(!t.empty());
  }
  std::vector<int> seen(n, 0), order_seen(n, 0);
  for (const uint32_t i : t.order()) {
    bad += i >= n || order_seen[i]++ != 0;
  }
  bad += t.order().size() != n;
  std::vector<int> node_seen(t.node_count(), 0);
  /* the exact box of the subtree under node ni */
  const auto walk = [&](const auto &self, uint32_t ni, int depth) -> Box {
    Box all;
    if (ni >= t.node_count() || node_seen[ni]++ || depth > 200) {
      bad++;
      return all;
    }
    const Node &nd = t.nodes()[ni];
    uint32_t prev = Node::kNone;
    for (int c = 0; c < 4; c++) {
      Box below;
      if (nd.is_leaf(c)) {
        bad += nd.count[c] > BoxTree::kLeafSize || nd.ref[c] + nd.count[c] > n;
        for (uint32_t pos = nd.ref[c]; pos < nd.ref[c] + nd.count[c] && pos < n; pos++) {
          bad += seen[pos]++ != 0;
          below.add(box_at(pos));
        }
      }
      else if (nd.is_node(c)) {
        bad += prev != Node::kNone && nd.ref[c] != prev + 1; /* siblings adjacent */
        prev = nd.ref[c];
        below = self(self, nd.ref[c], depth + 1);
      }
      else {
        bad += !nd.box(c).empty();
        continue;
      }
      bad += !nd.box(c).contains(below);
      all.add(below);
    }
    return all;
  };
  const Box root = walk(walk, 0, 0);
  for (uint32_t pos = 0; pos < n; pos++) {
    bad += seen[pos] != 1;
  }
  for (const int s : node_seen) {
    bad += s != 1;
  }
  bad += root.lo[0] != t.bounds().lo[0] || root.hi[2] != t.bounds().hi[2];
  return bad;
}

struct IBox {
  int64_t lo[3], hi[3];
  Box box() const
  {
    Box b;
    for (int i = 0; i < 3; i++) {
      b.lo[i] = double(lo[i]);
      b.hi[i] = double(hi[i]);
    }
    return b;
  }
};

std::vector<IBox> random_boxes(SplitMix64 &r, uint32_t n, int kind)
{
  std::vector<IBox> out;
  for (uint32_t j = 0; j < n; j++) {
    IBox b;
    for (int i = 0; i < 3; i++) {
      const int64_t a = r.range(-1000, 1000), e = kind == 1 && i == 2 ? 0 : r.range(0, 60);
      b.lo[i] = a;
      b.hi[i] = a + e;
    }
    if (kind == 2) { /* all the same */
      b = IBox{{3, 4, 5}, {9, 9, 9}};
    }
    if (kind == 3) { /* points */
      b.hi[0] = b.lo[0];
      b.hi[1] = b.lo[1];
      b.hi[2] = b.lo[2];
    }
    if (kind == 4) { /* spaced exponentially: deep in the SAH */
      const int64_t x = int64_t(std::ldexp(1.0, int(j % 40)));
      b = IBox{{x, 0, 0}, {x + 1, 1, 1}};
    }
    out.push_back(b);
  }
  return out;
}

void test_boxes()
{
  SplitMix64 r(3);
  int bad = 0, found = 0, extra = 0;
  for (const uint32_t n : {0u, 1u, 2u, 3u, 4u, 5u, 9u, 17u, 300u, 5000u}) {
    for (int kind = 0; kind < 5; kind++) {
      const std::vector<IBox> ib = random_boxes(r, n, kind);
      std::vector<Box> boxes;
      for (const IBox &b : ib) {
        boxes.push_back(b.box());
      }
      BoxTree t;
      t.build(boxes);
      bad += check_tree(t, n, [&](uint32_t pos) { return boxes[t.order()[pos]]; });
      for (int s = 0; s < 200; s++) {
        int64_t p[3], q[3];
        for (int i = 0; i < 3; i++) {
          p[i] = r.range(-1200, 1200);
          q[i] = r.below(4) ? r.range(-1200, 1200) : p[i]; /* sometimes along an axis, or a point */
        }
        if (kind == 4) {
          p[0] = r.range(0, int64_t(1) << 41);
          p[1] = q[1] = 0;
          p[2] = q[2] = r.range(0, 1);
        }
        const double pd[3] = {double(p[0]), double(p[1]), double(p[2])},
                     qd[3] = {double(q[0]), double(q[1]), double(q[2])};
        std::set<uint32_t> got;
        t.for_each_leaf(spatial::SegmentTest(pd, qd), [&](uint32_t first, uint32_t count) {
          for (uint32_t pos = first; pos < first + count; pos++) {
            got.insert(t.order()[pos]);
          }
        });
        for (uint32_t j = 0; j < n; j++) {
          const bool m = meets(p, q, ib[j].lo, ib[j].hi);
          bad += m && !got.count(j);
          found += m;
          extra += !m && got.count(j);
        }
        /* boxes */
        IBox qb;
        for (int i = 0; i < 3; i++) {
          qb.lo[i] = std::min(p[i], q[i]) / 4;
          qb.hi[i] = std::max(p[i], q[i]) / 4;
        }
        std::set<uint32_t> in;
        t.for_each_leaf(qb.box(), [&](uint32_t first, uint32_t count) {
          for (uint32_t pos = first; pos < first + count; pos++) {
            in.insert(t.order()[pos]);
          }
        });
        for (uint32_t j = 0; j < n; j++) {
          bad += boxes[j].overlaps(qb.box()) && !in.count(j);
        }
      }
    }
  }
  UT_CHECK(bad == 0 && found > 10000);
  UT_CHECK(extra < found); /* the leaves met are a tight superset */
}

/* where rounding decides: corners that floats can't hold (near 2^26), and
 * segments from far away exactly through a corner or along a face */
void test_grazing()
{
  SplitMix64 r(13);
  const int64_t base = int64_t(1) << 26;
  std::vector<IBox> ib;
  std::vector<Box> boxes;
  for (int j = 0; j < 400; j++) {
    IBox b;
    for (int i = 0; i < 3; i++) {
      b.lo[i] = base + 2 * r.range(0, 1 << 11) + 1; /* odd: not a float */
      b.hi[i] = b.lo[i] + 2 * r.range(0, 40);
    }
    ib.push_back(b);
    boxes.push_back(b.box());
  }
  BoxTree t;
  t.build(boxes);
  UT_CHECK(check_tree(t, uint32_t(boxes.size()), [&](uint32_t pos) { return boxes[t.order()[pos]]; }) == 0);
  int bad = 0, hits = 0;
  for (int s = 0; s < 20000; s++) {
    const IBox &x = ib[r.below(ib.size())];
    int64_t c[3], d[3], p[3], q[3];
    const int64_t far = r.range(1 << 8, 1 << 12), near = r.range(1, 4);
    for (int i = 0; i < 3; i++) {
      c[i] = r.below(2) ? x.lo[i] : x.hi[i];
      d[i] = r.range(-9, 9);
    }
    if (s % 3 == 0) {
      d[r.below(3)] = 0; /* along a face's plane */
    }
    for (int i = 0; i < 3; i++) {
      p[i] = c[i] - d[i] * far;
      q[i] = c[i] + d[i] * near;
    }
    if (r.below(2)) {
      std::swap(p, q);
    }
    const double pd[3] = {double(p[0]), double(p[1]), double(p[2])}, qd[3] = {double(q[0]), double(q[1]), double(q[2])};
    std::vector<uint8_t> got(ib.size(), 0);
    t.for_each_leaf(spatial::SegmentTest(pd, qd), [&](uint32_t first, uint32_t count) {
      for (uint32_t pos = first; pos < first + count; pos++) {
        got[t.order()[pos]] = 1;
      }
    });
    for (size_t j = 0; j < ib.size(); j++) {
      const bool m = meets(p, q, ib[j].lo, ib[j].hi);
      hits += m;
      bad += m && !got[j];
    }
  }
  UT_CHECK(bad == 0 && hits >= 20000);
}

/* where q - p rounds: from far away (near 2^60, where doubles are 2^8 apart)
 * to a corner of a box, or just past it, or along a face */
void test_inexact()
{
  SplitMix64 r(17);
  std::vector<IBox> ib;
  std::vector<Box> boxes;
  for (int j = 0; j < 200; j++) {
    IBox b;
    for (int i = 0; i < 3; i++) {
      b.lo[i] = r.range(-1000, 1000);
      b.hi[i] = b.lo[i] + r.range(0, 30);
    }
    ib.push_back(b);
    boxes.push_back(b.box());
  }
  BoxTree t;
  t.build(boxes);
  int bad = 0, hits = 0;
  for (int s = 0; s < 20000; s++) {
    const IBox &x = ib[r.below(ib.size())];
    int64_t p[3], q[3];
    const int free = s % 4 == 0 ? int(r.below(3)) : -1; /* along a face's plane */
    for (int i = 0; i < 3; i++) {
      q[i] = r.below(2) ? x.lo[i] : x.hi[i];
      p[i] = i == free ? q[i] : (r.below(2) ? 1 : -1) * (r.range(1, int64_t(1) << 50) << 10);
    }
    if (r.below(2)) {
      std::swap(p, q);
    }
    const double pd[3] = {double(p[0]), double(p[1]), double(p[2])}, qd[3] = {double(q[0]), double(q[1]), double(q[2])};
    std::vector<uint8_t> got(ib.size(), 0);
    t.for_each_leaf(spatial::SegmentTest(pd, qd), [&](uint32_t first, uint32_t count) {
      for (uint32_t pos = first; pos < first + count; pos++) {
        got[t.order()[pos]] = 1;
      }
    });
    for (size_t j = 0; j < ib.size(); j++) {
      const bool m = meets(p, q, ib[j].lo, ib[j].hi);
      hits += m;
      bad += m && !got[j];
    }
  }
  UT_CHECK(bad == 0 && hits >= 20000);
}

/* The SAH cost of a tree: the sum over children of their box's half area
 * times the boxes below them, over the root's half area. */
double sah_cost(const BoxTree &t)
{
  const auto below = [&](const auto &self, uint32_t ni) -> uint32_t {
    const Node &n = t.nodes()[ni];
    uint32_t total = 0;
    for (int c = 0; c < 4; c++) {
      total += n.is_leaf(c) ? n.count[c] : n.is_node(c) ? self(self, n.ref[c]) : 0;
    }
    return total;
  };
  double cost = 0;
  for (uint32_t ni = 0; ni < t.node_count(); ni++) {
    const Node &n = t.nodes()[ni];
    for (int c = 0; c < 4; c++) {
      if (n.is_leaf(c) || n.is_node(c)) {
        cost += n.box(c).half_area() * (n.is_leaf(c) ? n.count[c] : below(below, n.ref[c]));
      }
    }
  }
  return cost / t.bounds().half_area();
}

/* the splits follow the SAH: a regression guard on boxes in clusters and
 * along a line, with costs measured when the builder was written (W5) */
void test_quality()
{
  SplitMix64 r(19);
  std::vector<Box> clusters, line;
  for (int j = 0; j < 4000; j++) {
    const int64_t cx = j % 3 == 0 ? 0 : j % 3 == 1 ? 50000 : 90000;
    IBox b;
    for (int i = 0; i < 3; i++) {
      b.lo[i] = (i == 0 ? cx : 0) + r.range(0, 2000);
      b.hi[i] = b.lo[i] + r.range(1, 40);
    }
    clusters.push_back(b.box());
    const int64_t x = int64_t(r.below(1 << 20));
    line.push_back(IBox{{x, 0, 0}, {x + r.range(1, 3000), 10, 10}}.box());
  }
  BoxTree a, b;
  a.build(clusters);
  b.build(line);
  /* measured 189.2 and 1360.1; a cost that ignores the counts gives 4516
   * and 14206 */
  UT_CHECK(sah_cost(a) < 199 && sah_cost(b) < 1428);
}

/* the same tree at any number of bands, with parallel binning and subtrees;
 * copies share it */
void test_bands()
{
  SplitMix64 r(5);
  std::vector<Box> boxes;
  for (const IBox &b : random_boxes(r, 70000, 0)) {
    boxes.push_back(b.box());
  }
  BoxTree t[4];
  const int bands[4] = {1, 2, 4, 12};
  for (int i = 0; i < 4; i++) {
    litestl::task::ScopedBandCount sc(bands[i]);
    t[i].build(boxes);
  }
  UT_CHECK(t[0].node_count() > 5000);
  for (int i = 1; i < 4; i++) {
    UT_CHECK(t[i].same_as(t[0]));
  }
  UT_CHECK(check_tree(t[0], uint32_t(boxes.size()), [&](uint32_t pos) { return boxes[t[0].order()[pos]]; }) == 0);
  const BoxTree copy = t[0];
  UT_CHECK(copy.id() == t[0].id() && copy.same_as(t[0]));
  /* a box far beyond the floats: its node box still contains it */
  std::vector<Box> huge(3);
  for (int i = 0; i < 3; i++) {
    huge[0].lo[i] = huge[0].hi[i] = 1e300;
    huge[1].lo[i] = -1e300;
    huge[1].hi[i] = 1e-300;
    huge[2].lo[i] = huge[2].hi[i] = 0.1;
  }
  BoxTree h;
  h.build(huge);
  UT_CHECK(check_tree(h, 3, [&](uint32_t pos) { return huge[h.order()[pos]]; }) == 0);
}

/* ---- FaceBvh ---- */

template <geom::CoordType C> double unit()
{
  return geom::CoordTraits<C>::to_double(test::pt<C>({1, 0, 0})[0]);
}

/* the corners of a block's triangle i equal those of T(f)'s triangle, up to
 * rotation */
template <geom::CoordType C>
bool same_triangle(const typename FaceBvh<C>::Block &b, int i, const FaceTess<C> &tess, uint32_t t)
{
  const int at[2][3] = {{0, 1, 2}, {2, 1, 0 + 3}};
  geom::Point<C> c[3];
  for (int j = 0; j < 3; j++) {
    c[j] = FaceBvh<C>::point(b, at[i][j]);
  }
  for (int rot = 0; rot < 3; rot++) {
    bool same = true;
    for (int j = 0; j < 3; j++) {
      same = same && geom::lex_compare<C>(c[(j + rot) % 3], tess.corner(tess.triangles()[t], j)) == 0;
    }
    if (same) {
      return true;
    }
  }
  return false;
}

/* every T(f) triangle in one block, faces without T(f) as bad blocks, and
 * the tree's invariants. Returns the number of violations; *pairs counts
 * blocks of two triangles */
/* copies of every block, treelet by treelet */
template <geom::CoordType C> std::vector<typename FaceBvh<C>::Block> all_blocks(const FaceBvh<C> &b)
{
  std::vector<typename FaceBvh<C>::Block> out;
  b.for_each_block([&](const typename FaceBvh<C>::Block &x) { out.push_back(x); });
  return out;
}

template <geom::CoordType C> int check_bvh(const Complex<C> &k, const FaceBvh<C> &b, int *pairs = nullptr)
{
  int bad = 0;
  std::map<std::pair<uint32_t, uint32_t>, int> where; /* (face, triangle) -> block */
  std::map<uint32_t, int> bad_block;
  const auto blocks = all_blocks(b);
  for (int i = 0; i < int(blocks.size()); i++) {
    const auto &x = blocks[size_t(i)];
    if (x.bad()) {
      bad += bad_block.count(x.face) != 0;
      bad_block[x.face] = i;
      continue;
    }
    for (int j = 0; j < x.count; j++) {
      bad += where.count({x.face, x.tri[j]}) != 0;
      where[{x.face, x.tri[j]}] = i;
    }
    if (pairs) {
      *pairs += x.count == 2;
    }
  }
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  uint32_t failed = 0;
  size_t tris = 0;
  k.faces.for_each_live([&](uint32_t f) {
    if (tess.build(k, FaceRef(f), sk) != topo::TessStatus::Ok) {
      failed++;
      auto it = bad_block.find(f);
      if (it == bad_block.end()) {
        bad++;
        return;
      }
      const Box bx = blocks[size_t(it->second)].box();
      for (const auto &p : tess.points().pts) {
        const auto d = geom::to_double3<C>(p);
        Box pb;
        const double q[3] = {d[0], d[1], d[2]};
        pb.add(q);
        bad += !bx.contains(pb);
      }
      return;
    }
    tris += tess.triangles().size();
    for (uint32_t t = 0; t < tess.triangles().size(); t++) {
      auto it = where.find({f, t});
      if (it == where.end()) {
        bad++;
        continue;
      }
      const auto &x = blocks[size_t(it->second)];
      bad += !same_triangle<C>(x, x.tri[0] == t ? 0 : 1, tess, t);
      const Box bx = x.box(); /* the box the tree holds covers the triangle */
      for (int j = 0; j < 3; j++) {
        const auto d = geom::to_double3<C>(tess.corner(tess.triangles()[t], j));
        Box pb;
        const double q[3] = {d[0], d[1], d[2]};
        pb.add(q);
        bad += !bx.contains(pb);
      }
    }
  });
  bad += failed != b.bad_faces() || failed != bad_block.size() || tris != where.size();
  bad += b.treelets().check_invariants(b.treelet_blocks());
  bad += blocks.size() != b.block_count();
  return bad;
}

/* random segments, in grid units, around the model, against the blocks'
 * exact boxes */
template <geom::CoordType C> int check_segments(const FaceBvh<C> &b, SplitMix64 &r, int n)
{
  const double u = unit<C>();
  const Box all = b.treelets().bounds();
  std::vector<const typename FaceBvh<C>::Block *> blocks;
  std::map<const typename FaceBvh<C>::Block *, size_t> index;
  b.for_each_block([&](const typename FaceBvh<C>::Block &x) {
    index[&x] = blocks.size();
    blocks.push_back(&x);
  });
  std::vector<std::array<int64_t, 6>> ib;
  for (const auto *xp : blocks) {
    const auto &x = *xp;
    const Box bx = x.box();
    std::array<int64_t, 6> a;
    for (int i = 0; i < 3; i++) {
      a[size_t(i)] = std::llround(bx.lo[i] / u);
      a[size_t(i + 3)] = std::llround(bx.hi[i] / u);
    }
    ib.push_back(a);
  }
  int bad = 0, met = 0;
  for (int s = 0; s < n; s++) {
    int64_t p[3], q[3];
    for (int i = 0; i < 3; i++) {
      const int64_t lo = std::llround(all.lo[i] / u) - 10, hi = std::llround(all.hi[i] / u) + 10;
      p[i] = r.range(lo, hi);
      q[i] = r.below(3) ? r.range(lo, hi) : p[i];
    }
    const double pd[3] = {double(p[0]) * u, double(p[1]) * u, double(p[2]) * u},
                 qd[3] = {double(q[0]) * u, double(q[1]) * u, double(q[2]) * u};
    std::vector<uint8_t> got(blocks.size(), 0);
    b.treelets().for_each_leaf(spatial::SegmentTest(pd, qd), [&](const typename FaceBvh<C>::Block *first, uint32_t count) {
      for (uint32_t i = 0; i < count; i++) {
        got[index.at(first + i)] = 1;
      }
    });
    for (size_t j = 0; j < blocks.size(); j++) {
      const bool m = meets(p, q, ib[j].data(), ib[j].data() + 3);
      met += m;
      bad += m && !got[j];
    }
  }
  return met > n ? bad : bad + 1; /* and enough met */
}

/* built from a cache, @p b equals the tree built as before W1c */
template <geom::CoordType C> bool same_as_legacy(const Complex<C> &k, const FaceBvh<C> &b)
{
  return b.same_as(test::legacy_face_bvh<C>(k, b.treelet_blocks()));
}

template <geom::CoordType C> void test_models()
{
  /* rooms, and a terrain of projected quads */
  for (int model = 0; model < 2; model++) {
    test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("bvh")));
    if (model == 0) {
      test::gen::GridOpts g;
      g.nx = 6;
      g.ny = 5;
      g.windows = 1;
      test::gen::room_grid(m, {0, 0, 0}, g);
    }
    else {
      m.policy.allow_projectable_faces = true;
      SplitMix64 r(7);
      std::vector<int64_t> h(21 * 21);
      for (int64_t &z : h) {
        z = int64_t(r.below(40));
      }
      for (int j = 0; j < 20; j++) {
        for (int i = 0; i < 20; i++) {
          const auto p = [&](int a, int b) { return I3{a * 100, b * 100, h[size_t(b) * 21 + a]}; };
          m.face({{p(i, j), p(i + 1, j), p(i + 1, j + 1), p(i, j + 1)}}, m.outside(), m.outside());
        }
      }
    }
    Complex<C> k;
    BuildReport br;
    RegionReport rr;
    UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
    /* at several treelet sizes, the smallest a leaf, the largest one treelet */
    for (const uint32_t size : {4u, 32u, 96u, 224u, 1u << 30}) {
      FaceBvh<C> b;
      b.build(k, size);
      int pairs = 0;
      UT_CHECK(check_bvh<C>(k, b, &pairs) == 0);
      UT_CHECK(pairs > int(b.block_count()) / 2 && b.bad_faces() == 0 && b.current(k));
      UT_CHECK(size != (1u << 30) || b.treelets().treelet_count() == 1);
      UT_CHECK(same_as_legacy<C>(k, b));
      {
        TessCache<C> tc;
        tc.build(k);
        FaceBvh<C> from;
        from.build(k, tc, size);
        UT_CHECK(from.same_as(b));
      }
      SplitMix64 r(11);
      UT_CHECK(check_segments<C>(b, r, 300) == 0);
      /* at any number of bands */
      for (const int n : {1, 2, 12}) {
        litestl::task::ScopedBandCount sc(n);
        FaceBvh<C> c;
        c.build(k, size);
        UT_CHECK(c.same_as(b));
      }
      const FaceBvh<C> copy = b;
      UT_CHECK(copy.treelets().top().id() == b.treelets().top().id() && copy.same_as(b));
    }
  }
}

/* empty and tiny complexes, a face without T(f), and curved edges */
template <geom::CoordType C> void test_small()
{
  {
    Complex<C> k;
    FaceBvh<C> b;
    UT_CHECK(!b.current(k));
    b.build(k);
    UT_CHECK(b.current(k) && b.block_count() == 0 && b.empty() && check_bvh<C>(k, b) == 0);
    int leaves = 0;
    const double p[3] = {0, 0, 0};
    b.treelets().for_each_leaf(spatial::SegmentTest(p, p), [&](const auto *, uint32_t) { leaves++; });
    UT_CHECK(leaves == 0);
  }
  for (const int faces : {1, 2}) {
    test::GridBuilder<C> g;
    g.face({{{0, 0, 0}, {4, 0, 0}, {4, 4, 0}}});
    if (faces == 2) {
      g.face({{{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4}}});
    }
    Complex<C> k;
    BuildReport br;
    UT_CHECK(g.b.build(k, br));
    FaceBvh<C> b;
    b.build(k);
    UT_CHECK(b.block_count() == uint32_t(faces) && check_bvh<C>(k, b) == 0 && same_as_legacy<C>(k, b));
  }
  /* a pentagram: no T(f), one bad block */
  {
    test::GridBuilder<C> g;
    g.face({{{59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}, {0, 100, 0}}});
    g.face({{{0, 0, 10}, {4, 0, 10}, {4, 4, 10}}});
    Complex<C> k;
    BuildReport br;
    UT_CHECK(g.b.build(k, br));
    FaceBvh<C> b;
    b.build(k);
    UT_CHECK(b.bad_faces() == 1 && b.block_count() == 2 && check_bvh<C>(k, b) == 0 && same_as_legacy<C>(k, b));
  }
  /* curved edges: a box with an arc on one edge of a strip */
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box({0, 0, 0}, {256, 256, 256}));
    Editor<C> ed(fx.k, &fx.j);
    ed.options().validate = ValidateMode::None;
    VertRef v[4];
    const double xy[4][2] = {{600, 0}, {900, 0}, {900, 40}, {600, 40}};
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(xy[i][0], xy[i][1], 500), test::pid(7800 + uint64_t(i)), &v[i]),
                  EditCode::Ok);
    }
    ed.begin("strip");
    EdgeRef e;
    EXPECT_EDIT(ed, ed.make_edge(v[0], v[1], ident::kNoId, &e), EditCode::Ok);
    for (int i = 1; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 4]), EditCode::Ok);
    }
    const uint32_t sizes[1] = {4};
    EXPECT_EDIT(ed, ed.make_face(v, sizes, test::pid(7900)), EditCode::Ok);
    UT_CHECK(ed.commit() == EditCode::Ok);
    litestl::attr::PoolRef arc;
    double s = 0;
    EXPECT_EDIT(ed, test::arc_carrier(ed, v[0], v[1], 1.2, &arc, &s), EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_edge_curve(e, arc, 0, s), EditCode::Ok);
    FaceBvh<C> b;
    b.build(fx.k);
    UT_CHECK(check_bvh<C>(fx.k, b) == 0 && b.block_count() > 12 + 10 && same_as_legacy<C>(fx.k, b));
    /* a cache made before the arc is stale: the build makes its own */
    {
      TessCache<C> stale;
      stale.build(fx.k);
      UT_CHECK(stale.current(fx.k));
      EXPECT_EDIT(ed, ed.set_edge_curve(e, litestl::attr::PoolRef(), 0, 0), EditCode::Ok);
      UT_CHECK(!stale.current(fx.k));
      FaceBvh<C> c;
      c.build(fx.k, stale);
      UT_CHECK(c.current(fx.k) && same_as_legacy<C>(fx.k, c) && c.block_count() < b.block_count());
    }
  }
}

/* ---- staleness ---- */

/* a tree that says it is current equals a fresh one */
template <geom::CoordType C> bool honest(const FaceBvh<C> &b, const Complex<C> &k, int *current)
{
  if (!b.current(k)) {
    return true;
  }
  (*current)++;
  FaceBvh<C> fresh;
  fresh.build(k);
  return fresh.same_as(b);
}

template <geom::CoordType C> void test_stale()
{
  test::Fixture<C> fx;
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {8, 8, 8});
  g.box({8, 0, 0}, {16, 8, 8});
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(fx.k, br) && build_regions(fx.k, rr));
  Complex<C> &k = fx.k;
  FaceBvh<C> b;
  b.build(k);
  UT_CHECK(b.current(k));
  /* each column, written in a copy: the copy is current until then */
  int stale = 0;
  for (int col = 0; col < 14; col++) {
    Complex<C> x = k;
    UT_CHECK(b.current(x));
    switch (col) {
      case 0: x.verts.template get<"pos">().set(0, test::pt<C>({1, 2, 3})); break;
      case 1: x.edges.template get<".e.vs">().set(0, x.edges.template get<".e.vs">()[1]); break;
      case 2: x.edges.template get<".e.curve">().set(0, litestl::attr::PoolRef{1, 5}); break;
      case 3: x.edges.template get<".e.range">().set(0, litestl::math::double2(0, 1)); break;
      case 4: x.coedges.template get<".c.e">().set(0, 7); break;
      case 5: x.coedges.template get<".c.v">().set(0, 7); break;
      case 6: x.coedges.template get<".c.next">().set(0, 7); break;
      case 7: x.coedges.template get<".c.flags">().set(0, uint8_t(x.coedges.template get<".c.flags">()[0] ^ 1)); break;
      case 8: x.loops.template get<".l.c">().set(0, 7); break;
      case 9: x.loops.template get<".l.next">().set(0, 1); break;
      case 10: attr::set_bool(x.faces.template get<".live">(), 0, false); break;
      case 11: x.faces.template get<".f.l">().set(0, 1); break;
      case 12: x.faces.template get<".f.flags">().set(0, uint8_t(x.faces.template get<".f.flags">()[0] ^ 1)); break;
      case 13: x.global.template get<".g.skeleton_tol">().set(0, 0x1p-5); break;
    }
    stale += !b.current(x);
  }
  UT_CHECK(stale == 14);
  /* a region rebuild that renames regions leaves it current */
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  EXPECT_EDIT(ed, ed.set_side_hint(FaceRef(0), 0, test::pid(4242)), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_side_hint(FaceRef(0), 1, test::pid(4243)), EditCode::Ok);
  const auto ids = k.regions.template get<".id">().version();
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  UT_CHECK(k.regions.template get<".id">().version() != ids && b.current(k));

  /* a sequence: kill, undo, redo, a barrier, curves, compact. At every step a
   * current tree equals a fresh one */
  int current = 0, liars = 0;
  const auto step = [&] { liars += !honest<C>(b, k, &current); };
  const FaceBvh<C> first = b;
  EXPECT_EDIT(ed, ed.kill_face(FaceRef(3)), EditCode::Ok);
  UT_CHECK(!b.current(k));
  step();
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  step(); /* an undo writes the old values: new stamps, so stale */
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  step();
  b.build(k);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  step();
  UT_CHECK(b.current(k));
  /* a curve on an edge, then another one in a slot the first may have left */
  const EdgeRef e(0);
  const auto vs = k.edge_verts(e);
  litestl::attr::PoolRef a, a2;
  double s = 0, s2 = 0;
  EXPECT_EDIT(ed, test::arc_carrier(ed, vs[0], vs[1], 0.3, &a, &s), EditCode::Ok);
  step();
  UT_CHECK(b.current(k)); /* interning alone changes no column */
  EXPECT_EDIT(ed, ed.set_edge_curve(e, a, 0, s), EditCode::Ok);
  step();
  b.build(k);
  const FaceBvh<C> with_a = b;
  EXPECT_EDIT(ed, ed.set_edge_curve(e, litestl::attr::PoolRef(), 0, 0), EditCode::Ok);
  EXPECT_EDIT(ed, ed.collect_geometry(), EditCode::Ok);
  EXPECT_EDIT(ed, test::arc_carrier(ed, vs[0], vs[1], -0.4, &a2, &s2), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_edge_curve(e, a2, 0, s2), EditCode::Ok);
  step();
  UT_CHECK(!b.current(k));
  for (int i = 0; i < 6; i++) {
    if (ed.undo() == EditCode::Ok) {
      step();
      liars += !honest<C>(with_a, k, &current);
      liars += !honest<C>(first, k, &current);
    }
  }
  /* undoing a barrier puts its snapshot's columns back, stamps and all */
  EXPECT_EDIT(ed, ed.kill_face(FaceRef(2)), EditCode::Ok);
  b.build(k);
  EXPECT_EDIT(ed, ed.compact(), EditCode::Ok);
  step();
  UT_CHECK(!b.current(k));
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  step();
  UT_CHECK(b.current(k));
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  step();
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  step();
  UT_CHECK(liars == 0 && current >= 4);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_boxes();
  test_bands();
  test_grazing();
  test_inexact();
  test_quality();
  test_models<double>();
  test_models<float>();
  test_models<geom::Lattice>();
  test_small<double>();
  test_small<float>();
  test_small<geom::Lattice>();
  test_stale<double>();
  test_stale<geom::Lattice>();
  return ut_test_end();
}
