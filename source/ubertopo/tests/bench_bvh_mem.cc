/* bench_bvh_mem: what the face BVH's queries read, and what other node
 * layouts would read (plan docs/plans/2026-11-24-bvh.md W9). Reported, not
 * gated; run by hand, with an optional model-name prefix. `double`.
 *
 * Workloads, per model: 10^4 locate points (each a segment to just outside
 * the tree's box), 5000 segments between random points across the model, the
 * same a twentieth as long, and first_blocking with every face blocking.
 *
 *  1. The tree as built: per query the nodes visited, leaves met, blocks
 *     tested, and the cache and TLB misses of a model of one core
 *     (support/cache_sim.h; hardware counters need administrator rights),
 *     with the queries in input order and in a batch's Morton order. Misses
 *     are counted on a second pass over the same queries, so they are those
 *     of a warm cache, not first touches.
 *  2. Time on one thread in both orders; batches on every band; near-first
 *     first_blocking against the whole segment's ordered hits. Times are the
 *     fastest of 5 runs, the least disturbed by other work.
 *  3. Node layouts over the same blocks: a binary SAH tree collapsed to 4 and
 *     6 children, as float nodes (128 B and 192 B) and as quantised 64 B
 *     nodes. Traversal only: time, nodes, leaves, blocks in the leaves met
 *     (more where quantised boxes are looser), modelled misses.
 *  4. A float copy of each block as a first filter for `double`: modelled
 *     line reads and misses with it, for a filter that rejects what the
 *     block's box rejects and for one that rejects every miss. */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

#include "gen/bench_models.h"
#include "litestl/util/task.h"
#include "support/cache_sim.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/geom/segment_tri.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/face_query.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::bench;
using ubertopo::test::CacheSim;
using ubertopo::test::MemCounts;

namespace {

using P = geom::Point<double>;
using Blk = FaceBvh<double>::Block;
using spatial::Box;
using spatial::SegmentTest;

struct Seg {
  P p, q;
};

struct Counts {
  uint64_t queries = 0, nodes = 0, leaves = 0, blocks = 0, box_pass = 0, tri_hit = 0;
  MemCounts mem;
};

void print_counts(const char *what, const Counts &c)
{
  const double n = double(c.queries);
  printf("    %-22s %6.1f nodes %6.1f leaves %6.1f blocks (%5.1f box, %5.1f tri) | %6.1f lines: L1 %6.1f L2 %5.1f L3 %5.2f "
         "TLB %5.1f STLB %5.2f\n",
         what, c.nodes / n, c.leaves / n, c.blocks / n, c.box_pass / n, c.tri_hit / n, c.mem.lines / n, c.mem.l1 / n,
         c.mem.l2 / n, c.mem.l3 / n, c.mem.tlb / n, c.mem.stlb / n);
}

/* ---- 1. the tree as built, its reads replayed through the model ---- */

/* the reads of FaceQuery::crossings: every leaf met, then its blocks */
void replay_full(const FaceBvh<double> &bvh, const Seg &s, CacheSim &sim, Counts &c)
{
  const double pd[3] = {s.p[0], s.p[1], s.p[2]}, qd[3] = {s.q[0], s.q[1], s.q[2]};
  const SegmentTest st(pd, qd);
  std::vector<uint64_t> leaves;
  c.nodes += bvh.tree().traverse(
      [&](const spatial::Node &n, int ch) {
        if (ch == 0) {
          sim.read(&n, sizeof(n));
        }
        const float lo[3] = {n.lo[0][ch], n.lo[1][ch], n.lo[2][ch]}, hi[3] = {n.hi[0][ch], n.hi[1][ch], n.hi[2][ch]};
        return st.meets(lo, hi);
      },
      [&](uint32_t first, uint32_t count) { leaves.push_back(uint64_t(first) << 32 | count); });
  std::sort(leaves.begin(), leaves.end());
  c.leaves += leaves.size();
  for (const uint64_t l : leaves) {
    for (uint32_t pos = uint32_t(l >> 32); pos < uint32_t(l >> 32) + uint32_t(l); pos++) {
      const Blk &b = bvh.blocks()[pos];
      sim.read(&b, sizeof(Blk));
      c.blocks++;
      const Box bx = b.box();
      if (!st.meets(bx.lo, bx.hi)) {
        continue;
      }
      c.box_pass++;
      for (int t = 0; t < b.count; t++) {
        const int i0 = t == 0 ? 0 : 2, i1 = 1, i2 = t == 0 ? 2 : 3;
        c.tri_hit += geom::segment_tri<double>(s.p, s.q, FaceBvh<double>::point(b, i0), FaceBvh<double>::point(b, i1),
                                               FaceBvh<double>::point(b, i2))
                         .kind != geom::SegTriKind::Miss;
      }
    }
  }
}

/* the reads of near-first first_blocking with every face blocking */
double replay_near(const FaceBvh<double> &bvh, const Seg &s, CacheSim &sim, Counts &c)
{
  const double pd[3] = {s.p[0], s.p[1], s.p[2]}, qd[3] = {s.q[0], s.q[1], s.q[2]};
  const SegmentTest st(pd, qd);
  const spatial::BoxTree &tr = bvh.tree();
  double cutoff = 2.0, tb = INFINITY;
  struct Item {
    double t;
    uint32_t ref, count;
  };
  std::vector<Item> stack = {{0.0, 0, 0}};
  while (!stack.empty()) {
    const Item it = stack.back();
    stack.pop_back();
    if (it.t > cutoff) {
      continue;
    }
    if (it.count) {
      c.leaves++;
      for (uint32_t pos = it.ref; pos < it.ref + it.count; pos++) {
        const Blk &b = bvh.blocks()[pos];
        sim.read(&b, sizeof(Blk));
        c.blocks++;
        const Box bx = b.box();
        double t;
        if (!st.meets_at(bx.lo, bx.hi, t) || t > cutoff) {
          continue;
        }
        c.box_pass++;
        for (int k = 0; k < b.count; k++) {
          const P a = FaceBvh<double>::point(b, k == 0 ? 0 : 2), bb = FaceBvh<double>::point(b, 1),
                  cc = FaceBvh<double>::point(b, k == 0 ? 2 : 3);
          const geom::SegTri x = geom::segment_tri<double>(s.p, s.q, a, bb, cc);
          if (x.kind == geom::SegTriKind::Miss) {
            continue;
          }
          c.tri_hit++;
          if (x.kind != geom::SegTriKind::Cross || x.at_end) {
            continue;
          }
          const double vp = geom::vol3_value_ext<double>(a, bb, cc, s.p), vq = geom::vol3_value_ext<double>(a, bb, cc, s.q);
          const double th = std::min(1.0, vp / (vp - vq));
          if (th < tb) {
            tb = th;
            cutoff = std::min(cutoff, tb * (1 + 8 * hit_group_rel));
          }
        }
      }
      continue;
    }
    const spatial::Node &n = tr.nodes()[it.ref];
    sim.read(&n, sizeof(n));
    c.nodes++;
    Item kids[4];
    int nk = 0;
    for (int ch = 0; ch < 4; ch++) {
      double t;
      const float lo[3] = {n.lo[0][ch], n.lo[1][ch], n.lo[2][ch]}, hi[3] = {n.hi[0][ch], n.hi[1][ch], n.hi[2][ch]};
      if ((n.count[ch] == 0 && n.ref[ch] == spatial::Node::kNone) || !st.meets_at(lo, hi, t) || t > cutoff) {
        continue;
      }
      int j = nk++;
      for (; j > 0 && kids[j - 1].t <= t; j--) {
        kids[j] = kids[j - 1];
      }
      kids[j] = {t, n.ref[ch], n.count[ch]};
    }
    for (int j = 0; j < nk; j++) {
      stack.push_back(kids[j]);
    }
  }
  return tb;
}

/* ---- 3. other node layouts ---- */

struct BinNode {
  Box box;
  int32_t left = -1, right = -1; /* children, or -1 for a leaf */
  uint32_t first = 0, count = 0; /* a leaf's items, in `items` */
};

/* a binary tree by binned SAH, 16 bins, leaves of at most 4 */
struct BinTree {
  std::vector<BinNode> nodes;
  std::vector<uint32_t> items;

  void build(const std::vector<Box> &boxes)
  {
    items.resize(boxes.size());
    for (uint32_t i = 0; i < items.size(); i++) {
      items[i] = i;
    }
    std::vector<double> cen(boxes.size() * 3);
    for (size_t i = 0; i < boxes.size(); i++) {
      for (int a = 0; a < 3; a++) {
        cen[3 * i + a] = 0.5 * (boxes[i].lo[a] + boxes[i].hi[a]);
      }
    }
    nodes.reserve(boxes.size() / 2 + 16);
    split(boxes, cen, 0, uint32_t(items.size()));
  }

  int32_t split(const std::vector<Box> &boxes, const std::vector<double> &cen, uint32_t first, uint32_t count)
  {
    const int32_t me = int32_t(nodes.size());
    nodes.emplace_back();
    Box all, cb;
    for (uint32_t i = first; i < first + count; i++) {
      all.add(boxes[items[i]]);
      cb.add(&cen[3 * items[i]]);
    }
    nodes[me].box = all;
    if (count <= 4) {
      nodes[me].first = first;
      nodes[me].count = count;
      return me;
    }
    constexpr int kB = 16;
    double best = INFINITY;
    int best_a = -1, best_s = 0;
    for (int a = 0; a < 3; a++) {
      const double ext = cb.hi[a] - cb.lo[a];
      if (!(ext > 0)) {
        continue;
      }
      Box bb[kB];
      uint32_t bn[kB] = {};
      for (uint32_t i = first; i < first + count; i++) {
        const int k = std::min(kB - 1, int((cen[3 * items[i] + a] - cb.lo[a]) / ext * kB));
        bb[k].add(boxes[items[i]]);
        bn[k]++;
      }
      Box left[kB];
      uint32_t ln[kB];
      Box acc;
      uint32_t an = 0;
      for (int k = 0; k < kB; k++) {
        acc.add(bb[k]);
        an += bn[k];
        left[k] = acc;
        ln[k] = an;
      }
      acc = Box();
      an = 0;
      for (int k = kB - 1; k > 0; k--) {
        acc.add(bb[k]);
        an += bn[k];
        const double cost = left[k - 1].half_area() * ln[k - 1] + acc.half_area() * an;
        if (ln[k - 1] && an && cost < best) {
          best = cost;
          best_a = a;
          best_s = k;
        }
      }
    }
    uint32_t mid;
    if (best_a < 0) {
      mid = first + count / 2; /* all centroids equal */
    }
    else {
      const double ext = cb.hi[best_a] - cb.lo[best_a];
      const auto it = std::partition(items.begin() + first, items.begin() + first + count, [&](uint32_t i) {
        return std::min(kB - 1, int((cen[3 * i + best_a] - cb.lo[best_a]) / ext * kB)) < best_s;
      });
      mid = uint32_t(it - items.begin());
    }
    const int32_t l = split(boxes, cen, first, mid - first);
    const int32_t r = split(boxes, cen, mid, first + count - mid);
    nodes[me].left = l;
    nodes[me].right = r;
    return me;
  }
};

/* a wide tree from the binary one: each node's children are found by
 * opening the largest-area inner child until there are W */
template <int W> struct WideTree {
  struct WNode {
    Box box[W];
    uint32_t ref[W] = {};   /* node index, or first block position */
    uint32_t count[W] = {}; /* 0 node, else leaf block count; empty: ref ~0 */
  };
  std::vector<WNode> nodes;
  std::vector<uint32_t> block; /* block position -> block of the built tree */

  void build(const BinTree &bt)
  {
    nodes.emplace_back();
    std::vector<std::pair<uint32_t, int32_t>> todo = {{0, 0}}; /* (wide node, binary node) */
    while (!todo.empty()) {
      const auto [w, b] = todo.back();
      todo.pop_back();
      std::vector<int32_t> kids;
      if (bt.nodes[b].left < 0) {
        kids.push_back(b); /* a leaf as the root */
      }
      else {
        kids = {bt.nodes[b].left, bt.nodes[b].right};
      }
      while (int(kids.size()) < W) {
        int best = -1;
        for (int i = 0; i < int(kids.size()); i++) {
          if (bt.nodes[kids[i]].left >= 0 &&
              (best < 0 || bt.nodes[kids[i]].box.half_area() > bt.nodes[kids[best]].box.half_area())) {
            best = i;
          }
        }
        if (best < 0) {
          break;
        }
        const int32_t open = kids[best];
        kids[best] = bt.nodes[open].left;
        kids.push_back(bt.nodes[open].right);
      }
      /* leaves first, their blocks adjacent; then the inner children, adjacent */
      std::stable_partition(kids.begin(), kids.end(), [&](int32_t k) { return bt.nodes[k].left < 0; });
      for (int c = 0; c < W; c++) {
        nodes[w].ref[c] = ~0u;
      }
      for (int c = 0; c < int(kids.size()); c++) {
        const BinNode &k = bt.nodes[kids[c]];
        nodes[w].box[c] = k.box;
        if (k.left < 0) {
          nodes[w].ref[c] = uint32_t(block.size());
          nodes[w].count[c] = k.count;
          for (uint32_t i = k.first; i < k.first + k.count; i++) {
            block.push_back(bt.items[i]);
          }
        }
        else {
          nodes[w].ref[c] = uint32_t(nodes.size());
          nodes.emplace_back();
          todo.push_back({nodes[w].ref[c], kids[c]});
        }
      }
    }
  }
};

/* float nodes: W children's bounds as float lanes, refs and counts */
template <int W> struct FloatNode {
  float lo[3][W], hi[3][W];
  uint32_t ref[W], count[W];
};

/* quantised 64 B nodes: an origin and a power-of-two step per axis, 8 bits
 * per bound, the first child node and first block, 4 bits of kind per child
 * (0 empty, 1-4 a leaf's blocks, 15 a node). Children of a kind are adjacent,
 * so their references are the bases plus a count. */
template <int W> struct QuantNode {
  float org[3];
  int8_t step[3];
  uint8_t qlo[3][W], qhi[3][W];
  uint32_t node_base, block_base;
  uint8_t kind[(W + 1) / 2];

  int kind_of(int c) const
  {
    return (kind[c / 2] >> (4 * (c % 2))) & 15;
  }
};
static_assert(sizeof(QuantNode<4>) <= 64 && sizeof(QuantNode<6>) <= 64);

template <int W> struct Layouts {
  std::vector<spatial::Aligned<FloatNode<W>, 64>> f;
  std::vector<spatial::Aligned<QuantNode<W>, 64>> q;

  void build(const WideTree<W> &t)
  {
    f.resize(t.nodes.size());
    q.resize(t.nodes.size());
    for (size_t n = 0; n < t.nodes.size(); n++) {
      const auto &w = t.nodes[n];
      FloatNode<W> &fn = f[n].v;
      QuantNode<W> &qn = q[n].v;
      std::memset(&qn, 0, sizeof(qn));
      Box all;
      for (int c = 0; c < W; c++) {
        fn.ref[c] = w.ref[c];
        fn.count[c] = w.count[c];
        const bool empty = w.ref[c] == ~0u;
        for (int a = 0; a < 3; a++) {
          fn.lo[a][c] = empty ? INFINITY : spatial::float_below(w.box[c].lo[a]);
          fn.hi[a][c] = empty ? -INFINITY : spatial::float_above(w.box[c].hi[a]);
        }
        if (!empty) {
          all.add(w.box[c]);
        }
      }
      bool first_node = true, first_leaf = true;
      for (int c = 0; c < W; c++) {
        if (w.ref[c] == ~0u) {
          continue;
        }
        const int kind = w.count[c] ? int(w.count[c]) : 15;
        qn.kind[c / 2] |= uint8_t(kind << (4 * (c % 2)));
        if (kind == 15 && first_node) {
          qn.node_base = w.ref[c];
          first_node = false;
        }
        if (kind != 15 && first_leaf) {
          qn.block_base = w.ref[c];
          first_leaf = false;
        }
      }
      for (int a = 0; a < 3; a++) {
        qn.org[a] = spatial::float_below(all.lo[a]);
        const double ext = all.hi[a] - double(qn.org[a]);
        int e = ext > 0 ? int(std::ceil(std::log2(ext / 255))) : -126;
        while (std::ldexp(255.0, e) < ext) {
          e++;
        }
        e = std::max(e, -126);
        qn.step[a] = int8_t(e);
        for (int c = 0; c < W; c++) {
          if (w.ref[c] == ~0u) {
            qn.qlo[a][c] = 255;
            qn.qhi[a][c] = 0;
            continue;
          }
          int lo = int(std::floor(std::ldexp(w.box[c].lo[a] - double(qn.org[a]), -e)));
          int hi = int(std::ceil(std::ldexp(w.box[c].hi[a] - double(qn.org[a]), -e)));
          lo = std::clamp(lo, 0, 255);
          hi = std::clamp(hi, 0, 255);
          /* conservative as decoded: widen until it is */
          while (lo > 0 && double(qn.org[a]) + std::ldexp(double(lo), e) > w.box[c].lo[a]) {
            lo--;
          }
          while (hi < 255 && double(qn.org[a]) + std::ldexp(double(hi), e) < w.box[c].hi[a]) {
            hi++;
          }
          qn.qlo[a][c] = uint8_t(lo);
          qn.qhi[a][c] = uint8_t(hi);
        }
      }
    }
  }
};

struct TravCounts {
  uint64_t nodes = 0, leaves = 0, blocks = 0;
};

/* leaves of a float layout the segment meets */
template <int W, typename Fn>
void trav_float(const std::vector<spatial::Aligned<FloatNode<W>, 64>> &f, const SegmentTest &st, CacheSim *sim, TravCounts &c, Fn &&leaf)
{
  uint32_t stack[512], top = 0;
  stack[top++] = 0;
  while (top) {
    const FloatNode<W> &n = f[stack[--top]].v;
    if (sim) {
      sim->read(&n, sizeof(n));
    }
    c.nodes++;
    for (int ch = W - 1; ch >= 0; ch--) {
      if (n.ref[ch] == ~0u) {
        continue;
      }
      const float lo[3] = {n.lo[0][ch], n.lo[1][ch], n.lo[2][ch]}, hi[3] = {n.hi[0][ch], n.hi[1][ch], n.hi[2][ch]};
      if (!st.meets(lo, hi)) {
        continue;
      }
      if (n.count[ch]) {
        c.leaves++;
        c.blocks += n.count[ch];
        leaf(n.ref[ch], n.count[ch]);
      }
      else {
        stack[top++] = n.ref[ch];
      }
    }
  }
}

template <int W, typename Fn>
void trav_quant(const std::vector<spatial::Aligned<QuantNode<W>, 64>> &q, const SegmentTest &st, CacheSim *sim, TravCounts &c, Fn &&leaf)
{
  uint32_t stack[512], top = 0;
  stack[top++] = 0;
  while (top) {
    const QuantNode<W> &n = q[stack[--top]].v;
    if (sim) {
      sim->read(&n, sizeof(n));
    }
    c.nodes++;
    double org[3], step[3];
    for (int a = 0; a < 3; a++) {
      org[a] = n.org[a];
      step[a] = std::ldexp(1.0, n.step[a]);
    }
    uint32_t nodes_seen = 0, blocks_seen = 0;
    for (int ch = 0; ch < W; ch++) {
      const int kind = n.kind_of(ch);
      if (kind == 0) {
        continue;
      }
      double lo[3], hi[3];
      for (int a = 0; a < 3; a++) {
        lo[a] = org[a] + n.qlo[a][ch] * step[a];
        hi[a] = org[a] + n.qhi[a][ch] * step[a];
      }
      const bool meets = st.meets(lo, hi);
      if (kind == 15) {
        if (meets) {
          stack[top++] = n.node_base + nodes_seen;
        }
        nodes_seen++;
      }
      else {
        if (meets) {
          c.leaves++;
          c.blocks += uint32_t(kind);
          leaf(n.block_base + blocks_seen, uint32_t(kind));
        }
        blocks_seen += uint32_t(kind);
      }
    }
  }
}

/* ---- the report ---- */

std::vector<P> random_points(const FaceBvh<double> &bvh, uint64_t seed, int n)
{
  litestl::test::SplitMix64 r(seed);
  const P lo = bvh.lo(), hi = bvh.hi();
  std::vector<P> out;
  for (int i = 0; i < n; i++) {
    P p;
    for (int a = 0; a < 3; a++) {
      p[a] = lo[a] + (hi[a] - lo[a]) * (double(r.below(1 << 20)) + 0.5) / (1 << 20);
    }
    out.push_back(p);
  }
  return out;
}

struct Workload {
  const char *name;
  std::vector<Seg> segs;
};

void report(const char *name, const Complex<double> &k)
{
  FaceBvh<double> bvh;
  bvh.build(k);
  const FaceQuery<double> fq(k, bvh);
  printf("%s: %u faces, %zu blocks, %u nodes, %.1f MB\n", name, k.faces.live_count(), bvh.blocks().size(),
         bvh.tree().node_count(), double(bvh.bytes()) / (1 << 20));
  const std::vector<P> pts = random_points(bvh, 7, 10000);
  std::vector<Workload> work(3);
  work[0].name = "locate";
  work[1].name = "across";
  work[2].name = "1/20";
  for (const P &p : pts) {
    P q;
    if (geom::exit_point<double>(p, bvh.lo(), bvh.hi(), q)) {
      work[0].segs.push_back({p, q});
    }
  }
  for (size_t i = 0; i + 1 < pts.size(); i += 2) {
    P q;
    for (int a = 0; a < 3; a++) {
      q[a] = pts[i][a] + 0.05 * (pts[i + 1][a] - pts[i][a]);
    }
    work[1].segs.push_back({pts[i], pts[i + 1]});
    work[2].segs.push_back({pts[i], q});
  }
  /* the Morton order of each workload's segments */
  const auto morton = [&](const std::vector<Seg> &segs) {
    std::vector<P> p;
    for (const Seg &s : segs) {
      p.push_back(s.p);
    }
    litestl::util::Vector<uint32_t> order;
    fq.batch_order(std::span<const P>(p.data(), p.size()), order);
    return std::vector<uint32_t>(order.begin(), order.end());
  };
  const auto identity = [](size_t n) {
    std::vector<uint32_t> o(n);
    for (uint32_t i = 0; i < n; i++) {
      o[i] = i;
    }
    return o;
  };

  /* 1. the tree as built */
  printf("  1. the tree as built, per query (model of one core: 48 KB L1, 3 MB L2, 18 MB L3)\n");
  for (const Workload &w : work) {
    for (const bool sorted : {false, true}) {
      const std::vector<uint32_t> order = sorted ? morton(w.segs) : identity(w.segs.size());
      CacheSim sim;
      Counts c, warmup;
      for (const uint32_t i : order) {
        replay_full(bvh, w.segs[i], sim, warmup);
      }
      sim.reset_counts();
      for (const uint32_t i : order) {
        replay_full(bvh, w.segs[i], sim, c);
        c.queries++;
      }
      c.mem = sim.counts();
      char label[64];
      snprintf(label, sizeof label, "%s, %s", w.name, sorted ? "Morton" : "input");
      print_counts(label, c);
    }
  }
  {
    int mismatch = 0;
    for (const bool sorted : {false, true}) {
      const std::vector<uint32_t> order = sorted ? morton(work[1].segs) : identity(work[1].segs.size());
      CacheSim sim;
      Counts c, warmup;
      const auto all_block = [](FaceRef, int) { return FaceAction::Block; };
      for (const uint32_t i : order) {
        replay_near(bvh, work[1].segs[i], sim, warmup);
      }
      sim.reset_counts();
      for (const uint32_t i : order) {
        const double tb = replay_near(bvh, work[1].segs[i], sim, c);
        c.queries++;
        if (!sorted) {
          const FirstBlocking fb = fq.first_blocking(work[1].segs[i].p, work[1].segs[i].q, RegionRef(), all_block);
          mismatch += fb.result.status == SegmentStatus::Blocked ? fb.hit.t != tb : tb != INFINITY;
        }
      }
      c.mem = sim.counts();
      print_counts(sorted ? "near-first, Morton" : "near-first, input", c);
    }
    printf("    (near-first replay against first_blocking: %d of %zu differ)\n", mismatch, work[1].segs.size());
  }

  /* 2. time */
  printf("  2. time\n");
  {
    /* the fastest of 5: the least disturbed by other work on the machine */
    const auto time_us = [](size_t n, auto &&run) {
      double best = INFINITY;
      for (int rep = 0; rep < 5; rep++) {
        const auto t0 = Clock::now();
        run();
        best = std::min(best, ms_since(t0) * 1000 / double(n));
      }
      return best;
    };
    std::vector<P> lp(pts.begin(), pts.end());
    const std::vector<uint32_t> lm = [&] {
      litestl::util::Vector<uint32_t> o;
      fq.batch_order(std::span<const P>(lp.data(), lp.size()), o);
      return std::vector<uint32_t>(o.begin(), o.end());
    }();
    std::vector<Located> lo(lp.size());
    const double l_in = time_us(lp.size(), [&] {
      for (size_t i = 0; i < lp.size(); i++) {
        lo[i] = fq.locate(lp[i]);
      }
    });
    const double l_mo = time_us(lp.size(), [&] {
      for (const uint32_t i : lm) {
        lo[i] = fq.locate(lp[i]);
      }
    });
    double l_b1, l_b;
    {
      litestl::task::ScopedBandCount one(1);
      l_b1 = time_us(lp.size(), [&] { fq.locate(std::span<const P>(lp.data(), lp.size()), std::span<Located>(lo.data(), lo.size())); });
    }
    l_b = time_us(lp.size(), [&] { fq.locate(std::span<const P>(lp.data(), lp.size()), std::span<Located>(lo.data(), lo.size())); });
    printf("    locate:  %.2f us input order, %.2f Morton; batch %.2f on one band, %.3f on all\n", l_in, l_mo, l_b1, l_b);
    const auto all_block = [](FaceRef, int) { return FaceAction::Block; };
    for (int wi = 1; wi < 3; wi++) {
      const std::vector<Seg> &segs = work[wi].segs;
      std::vector<P> sp, sq;
      for (const Seg &s : segs) {
        sp.push_back(s.p);
        sq.push_back(s.q);
      }
      const std::vector<uint32_t> om = morton(segs);
      litestl::util::Vector<Hit, 16> hs;
      const double oh_in = time_us(segs.size(), [&] {
        for (const Seg &s : segs) {
          fq.ordered_hits(s.p, s.q, RegionRef(), hs);
        }
      });
      const double oh_mo = time_us(segs.size(), [&] {
        for (const uint32_t i : om) {
          fq.ordered_hits(segs[i].p, segs[i].q, RegionRef(), hs);
        }
      });
      const double fb_near = time_us(segs.size(), [&] {
        for (const Seg &s : segs) {
          fq.first_blocking(s.p, s.q, RegionRef(), all_block);
        }
      });
      std::vector<FirstBlocking> fbs(segs.size());
      const double fb_b = time_us(segs.size(), [&] {
        fq.first_blocking(std::span<const P>(sp.data(), sp.size()), std::span<const P>(sq.data(), sq.size()),
                          std::span<const RegionRef>(), all_block, std::span<FirstBlocking>(fbs.data(), fbs.size()));
      });
      std::vector<SegmentResult> srs(segs.size());
      std::vector<litestl::util::Vector<Span, 8>> sps(segs.size());
      const auto pass = [](FaceRef, int) { return FaceAction::Pass; };
      const double sp_one = time_us(segs.size(), [&] {
        litestl::util::Vector<Span, 8> v;
        for (const Seg &s : segs) {
          fq.spans(s.p, s.q, RegionRef(), pass, v);
        }
      });
      const double sp_b = time_us(segs.size(), [&] {
        fq.spans(std::span<const P>(sp.data(), sp.size()), std::span<const P>(sq.data(), sq.size()), std::span<const RegionRef>(),
                 pass, std::span<SegmentResult>(srs.data(), srs.size()),
                 std::span<litestl::util::Vector<Span, 8>>(sps.data(), sps.size()));
      });
      printf("    %-7s ordered_hits %.2f us input, %.2f Morton | first_blocking, all block: %.2f near-first, batch %.3f "
             "on all | spans %.2f, batch %.3f on all\n",
             work[wi].name, oh_in, oh_mo, fb_near, fb_b, sp_one, sp_b);
    }
  }

  /* 3. node layouts */
  printf("  3. node layouts over the same blocks, traversal only (leaves met, no block tests)\n");
  {
    std::vector<Box> boxes;
    for (const Blk &b : bvh.blocks()) {
      boxes.push_back(b.box());
    }
    const auto t0 = Clock::now();
    BinTree bt;
    bt.build(boxes);
    WideTree<4> w4;
    w4.build(bt);
    WideTree<6> w6;
    w6.build(bt);
    Layouts<4> l4;
    l4.build(w4);
    Layouts<6> l6;
    l6.build(w6);
    printf("    built in %.0f ms (serial, bench code): 4 children %zu nodes (%.1f MB float, %.1f MB quantised), 6 "
           "children %zu nodes (%.1f MB, %.1f MB)\n",
           ms_since(t0), w4.nodes.size(), double(w4.nodes.size() * sizeof(l4.f[0])) / (1 << 20),
           double(w4.nodes.size() * 64) / (1 << 20), w6.nodes.size(), double(w6.nodes.size() * sizeof(l6.f[0])) / (1 << 20),
           double(w6.nodes.size() * 64) / (1 << 20));
    /* simulated block addresses for the layouts' block order */
    const uintptr_t vblocks = uintptr_t(1) << 44;
    for (const Workload &w : work) {
      const std::vector<uint32_t> order = morton(w.segs);
      const auto run = [&](const char *label, auto &&trav, auto &&block_addr) {
        TravCounts c;
        CacheSim sim;
        uint64_t exact = 0;
        for (int pass = 0; pass < 2; pass++) {
          if (pass == 1) { /* count the warm pass */
            c = TravCounts();
            exact = 0;
            sim.reset_counts();
          }
        for (const uint32_t i : order) {
          const Seg &s = w.segs[i];
          const double pd[3] = {s.p[0], s.p[1], s.p[2]}, qd[3] = {s.q[0], s.q[1], s.q[2]};
          const SegmentTest st(pd, qd);
          trav(st, &sim, c, [&](uint32_t first, uint32_t count) {
            for (uint32_t pos = first; pos < first + count; pos++) {
              sim.read(reinterpret_cast<const void *>(block_addr(pos)), sizeof(Blk));
              const Box bx = boxes[block_addr.index(pos)];
              exact += st.meets(bx.lo, bx.hi);
            }
          });
        }
        }
        TravCounts tc;
        std::vector<double> times;
        for (int rep = 0; rep < 5; rep++) {
          const auto t1 = Clock::now();
          uint64_t sink = 0;
          for (const uint32_t i : order) {
            const Seg &s = w.segs[i];
            const double pd[3] = {s.p[0], s.p[1], s.p[2]}, qd[3] = {s.q[0], s.q[1], s.q[2]};
            const SegmentTest st(pd, qd);
            trav(st, nullptr, tc, [&](uint32_t first, uint32_t count) { sink += first + count; });
          }
          times.push_back(ms_since(t1) * 1000 / double(order.size()));
          if (sink == 1) {
            printf(" ");
          }
        }
        const double n = double(order.size());
        const MemCounts &m = sim.counts();
        printf("    %-7s %-17s %.3f us %6.1f nodes %6.1f leaves %6.1f blocks (%5.1f whose box meets) | %6.1f lines: L1 "
               "%6.1f L2 %5.1f L3 %5.2f STLB %5.2f\n",
               w.name, label, *std::min_element(times.begin(), times.end()), c.nodes / n, c.leaves / n, c.blocks / n, exact / n, m.lines / n, m.l1 / n,
               m.l2 / n, m.l3 / n, m.stlb / n);
      };
      struct Built {
        const FaceBvh<double> *bvh;
        uintptr_t operator()(uint32_t pos) const
        {
          return reinterpret_cast<uintptr_t>(&bvh->blocks()[pos]);
        }
        uint32_t index(uint32_t pos) const
        {
          return pos;
        }
      };
      struct Virt {
        const std::vector<uint32_t> *block;
        uintptr_t base;
        uintptr_t operator()(uint32_t pos) const
        {
          return base + uintptr_t(pos) * sizeof(Blk);
        }
        uint32_t index(uint32_t pos) const
        {
          return (*block)[pos];
        }
      };
      run("built (4, 128 B)",
          [&](const SegmentTest &st, CacheSim *sim, TravCounts &c, auto &&leaf) {
            c.nodes += bvh.tree().traverse(
                [&](const spatial::Node &n, int ch) {
                  if (sim && ch == 0) {
                    sim->read(&n, sizeof(n));
                  }
                  const float lo[3] = {n.lo[0][ch], n.lo[1][ch], n.lo[2][ch]}, hi[3] = {n.hi[0][ch], n.hi[1][ch], n.hi[2][ch]};
                  return st.meets(lo, hi);
                },
                [&](uint32_t first, uint32_t count) {
                  c.leaves++;
                  c.blocks += count;
                  leaf(first, count);
                });
          },
          Built{&bvh});
      run("float 4, 128 B",
          [&](const SegmentTest &st, CacheSim *sim, TravCounts &c, auto &&leaf) { trav_float<4>(l4.f, st, sim, c, leaf); },
          Virt{&w4.block, vblocks});
      run("float 6, 192 B",
          [&](const SegmentTest &st, CacheSim *sim, TravCounts &c, auto &&leaf) { trav_float<6>(l6.f, st, sim, c, leaf); },
          Virt{&w6.block, vblocks});
      run("quantised 4, 64 B",
          [&](const SegmentTest &st, CacheSim *sim, TravCounts &c, auto &&leaf) { trav_quant<4>(l4.q, st, sim, c, leaf); },
          Virt{&w4.block, vblocks});
      run("quantised 6, 64 B",
          [&](const SegmentTest &st, CacheSim *sim, TravCounts &c, auto &&leaf) { trav_quant<6>(l6.q, st, sim, c, leaf); },
          Virt{&w6.block, vblocks});
    }
  }

  /* 4. a float filter for double blocks */
  printf("  4. a float copy of each block (64 B) read first; the double block (128 B) only if the filter passes\n");
  {
    const uintptr_t vfloat = uintptr_t(3) << 44;
    for (const Workload &w : work) {
      const std::vector<uint32_t> order = morton(w.segs);
      CacheSim none, by_box, by_tri;
      uint64_t tested = 0, box = 0, tri = 0;
      for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) { /* count the warm pass */
          tested = box = tri = 0;
          none.reset_counts();
          by_box.reset_counts();
          by_tri.reset_counts();
        }
      for (const uint32_t i : order) {
        const Seg &s = w.segs[i];
        const double pd[3] = {s.p[0], s.p[1], s.p[2]}, qd[3] = {s.q[0], s.q[1], s.q[2]};
        const SegmentTest st(pd, qd);
        std::vector<uint64_t> leaves;
        bvh.tree().traverse(
            [&](const spatial::Node &n, int ch) {
              if (ch == 0) {
                none.read(&n, sizeof(n));
                by_box.read(&n, sizeof(n));
                by_tri.read(&n, sizeof(n));
              }
              const float lo[3] = {n.lo[0][ch], n.lo[1][ch], n.lo[2][ch]}, hi[3] = {n.hi[0][ch], n.hi[1][ch], n.hi[2][ch]};
              return st.meets(lo, hi);
            },
            [&](uint32_t first, uint32_t count) { leaves.push_back(uint64_t(first) << 32 | count); });
        std::sort(leaves.begin(), leaves.end());
        for (const uint64_t l : leaves) {
          for (uint32_t pos = uint32_t(l >> 32); pos < uint32_t(l >> 32) + uint32_t(l); pos++) {
            const Blk &b = bvh.blocks()[pos];
            tested++;
            none.read(&b, sizeof(Blk));
            const void *fcopy = reinterpret_cast<const void *>(vfloat + uintptr_t(pos) * 64);
            by_box.read(fcopy, 64);
            by_tri.read(fcopy, 64);
            const Box bx = b.box();
            if (!st.meets(bx.lo, bx.hi)) {
              continue;
            }
            box++;
            by_box.read(&b, sizeof(Blk));
            bool hit = false;
            for (int t = 0; t < b.count; t++) {
              hit = hit || geom::segment_tri<double>(s.p, s.q, FaceBvh<double>::point(b, t == 0 ? 0 : 2),
                                                     FaceBvh<double>::point(b, 1), FaceBvh<double>::point(b, t == 0 ? 2 : 3))
                                   .kind != geom::SegTriKind::Miss;
            }
            tri += hit;
            if (hit) {
              by_tri.read(&b, sizeof(Blk));
            }
          }
        }
      }
      }
      const double n = double(order.size());
      const auto row = [&](const char *label, const CacheSim &sim) {
        const MemCounts &m = sim.counts();
        printf("    %-7s %-24s %6.1f lines: L1 %6.1f L2 %5.1f L3 %5.2f STLB %5.2f\n", w.name, label, m.lines / n, m.l1 / n,
               m.l2 / n, m.l3 / n, m.stlb / n);
      };
      printf("    %-7s %.1f blocks tested, %.1f pass their box, %.1f a triangle\n", w.name, tested / n, box / n, tri / n);
      row("no filter", none);
      row("filter = the box", by_box);
      row("filter = every miss", by_tri);
    }
  }
  fflush(stdout);
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const char *only = argc > 1 ? argv[1] : "";
  const auto run = [&](const char *name, auto &&build) {
    if (strncmp(name, only, strlen(only)) != 0) {
      return;
    }
    Complex<double> k;
    if (!build(k)) {
      printf("%s: build failed\n", name);
      return;
    }
    report(name, k);
  };
  run("city", [](Complex<double> &k) { return build_city(k, 126); });
  run("large city", [](Complex<double> &k) { return build_city(k, 378); });
  run("terrain", [](Complex<double> &k) { return build_terrain(k, 320); });
  run("hall", [](Complex<double> &k) { return build_hall(k, 40); });
  return 0;
}
