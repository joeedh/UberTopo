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
 *     block's box rejects and for one that rejects every miss.
 *  5. Treelet sizes (plan 2026-11-26-bvh-stage-b W10): 32, 96 and 224
 *     blocks, and one treelet holding everything, as the tree was before
 *     treelets: memory, build time, modelled reads and query times.
 * Sections 1 to 4 use the default size. The replays read what the treelet
 * traversals read: top-tree nodes, each treelet's Ref and nodes, then the
 * blocks. */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

#include "gen/bench_models.h"
#include "litestl/util/task.h"
#include "support/bvh_layouts.h"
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

/* The traversal of Treelets::traverse, its reads sent to each simulator
 * given: top-tree nodes, then for each treelet reached its Ref and its
 * nodes. leaf(id, first, count) gets each leaf met. Returns the nodes
 * visited. */
template <typename Meets, typename Leaf>
uint32_t trav_built(const FaceBvh<double> &bvh, CacheSim *const *sims, int nsims, Meets &&meets, Leaf &&leaf)
{
  const auto &tl = bvh.treelets();
  if (tl.empty()) {
    return 0;
  }
  const auto read = [&](const void *p, size_t n) {
    for (int i = 0; i < nsims; i++) {
      if (sims[i]) {
        sims[i]->read(p, n);
      }
    }
  };
  const auto m = [&](const spatial::Node &n, int ch) {
    if (ch == 0) {
      read(&n, sizeof(n));
    }
    return meets(n, ch);
  };
  uint32_t visited = 0;
  visited += spatial::traverse_nodes(tl.top().nodes(), m, [&](uint32_t first, uint32_t count) {
    for (uint32_t p = first; p < first + count; p++) {
      const auto &r = tl.ref_at(p);
      read(&r, sizeof(r));
      const uint32_t id = tl.top().order()[p]; /* for the bench's positions only: not read */
      visited += spatial::traverse_nodes(r.nodes, m, [&](uint32_t f, uint32_t n) { leaf(id, r.blocks + f, n); });
    }
  });
  return visited;
}

bool meets_lane(const SegmentTest &st, const spatial::Node &n, int ch)
{
  const float lo[3] = {n.lo[0][ch], n.lo[1][ch], n.lo[2][ch]}, hi[3] = {n.hi[0][ch], n.hi[1][ch], n.hi[2][ch]};
  return st.meets(lo, hi);
}

/* the reads of FaceQuery::crossings: every leaf met, then its blocks in
 * address order */
void replay_full(const FaceBvh<double> &bvh, const Seg &s, CacheSim &sim, Counts &c)
{
  const double pd[3] = {s.p[0], s.p[1], s.p[2]}, qd[3] = {s.q[0], s.q[1], s.q[2]};
  const SegmentTest st(pd, qd);
  std::vector<std::pair<const Blk *, uint32_t>> leaves;
  CacheSim *sims[1] = {&sim};
  c.nodes += trav_built(
      bvh, sims, 1, [&](const spatial::Node &n, int ch) { return meets_lane(st, n, ch); },
      [&](uint32_t, const Blk *first, uint32_t count) { leaves.push_back({first, count}); });
  std::sort(leaves.begin(), leaves.end());
  c.leaves += leaves.size();
  for (const auto &l : leaves) {
    for (const Blk *bp = l.first; bp < l.first + l.second; bp++) {
      const Blk &b = *bp;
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

/* spatial::near_nodes over one node array, its node reads sent to @p sim */
template <typename Leaf>
void near_sim(const spatial::Node *nodes, const SegmentTest &st, const double &cutoff, CacheSim &sim, Counts &c, Leaf &&leaf)
{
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
      leaf(it.ref, it.count);
      continue;
    }
    const spatial::Node &n = nodes[it.ref];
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
}

/* the reads of near-first first_blocking with every face blocking, as
 * Treelets::for_each_leaf_near makes them */
double replay_near(const FaceBvh<double> &bvh, const Seg &s, CacheSim &sim, Counts &c)
{
  const double pd[3] = {s.p[0], s.p[1], s.p[2]}, qd[3] = {s.q[0], s.q[1], s.q[2]};
  const SegmentTest st(pd, qd);
  const auto &tl = bvh.treelets();
  double cutoff = 2.0, tb = INFINITY;
  if (tl.empty()) {
    return tb;
  }
  const auto blocks = [&](const Blk *first, uint32_t count) {
    c.leaves++;
    for (const Blk *bp = first; bp < first + count; bp++) {
      const Blk &b = *bp;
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
  };
  near_sim(tl.top().nodes(), st, cutoff, sim, c, [&](uint32_t first, uint32_t count) {
    for (uint32_t p = first; p < first + count; p++) {
      const auto &r = tl.ref_at(p);
      sim.read(&r, sizeof(r));
      near_sim(r.nodes, st, cutoff, sim, c, [&](uint32_t f, uint32_t cnt) { blocks(r.blocks + f, cnt); });
    }
  });
  return tb;
}

/* the position of each treelet's first block in for_each_block order */
std::vector<uint32_t> treelet_starts(const FaceBvh<double> &bvh)
{
  std::vector<uint32_t> start;
  uint32_t at = 0;
  for (uint32_t id = 0; id < bvh.treelets().treelet_count(); id++) {
    start.push_back(at);
    at += bvh.treelets().entry(id).blocks;
  }
  return start;
}

/* nodes of every treelet and of the top tree */
uint32_t node_total(const FaceBvh<double> &bvh)
{
  uint32_t n = bvh.treelets().top().node_count();
  for (uint32_t id = 0; id < bvh.treelets().treelet_count(); id++) {
    n += bvh.treelets().entry(id).nodes;
  }
  return n;
}

/* ---- 3. other node layouts: support/bvh_layouts.h ---- */

using namespace ubertopo::test::layouts;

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

/* 5. treelet sizes (plan 2026-11-26-bvh-stage-b W10): the same complex cut
 * at each size, and at one treelet (the flat tree as it was), with the
 * queries in Morton order */
void treelet_sizes(const Complex<double> &k, const std::vector<Workload> &work, const std::vector<std::vector<uint32_t>> &orders)
{
  printf("  5. treelet sizes, queries in Morton order; modelled reads per query, warm; times the fastest of 5\n");
  const auto time_us = [](size_t n, auto &&run) {
    double best = INFINITY;
    for (int rep = 0; rep < 5; rep++) {
      const auto t0 = Clock::now();
      run();
      best = std::min(best, ms_since(t0) * 1000 / double(n));
    }
    return best;
  };
  for (const uint32_t size : {32u, 96u, 224u, 1u << 30}) {
    FaceBvh<double> bvh;
    double build = INFINITY;
    for (int rep = 0; rep < 3; rep++) {
      const auto t0 = Clock::now();
      bvh.build(k, size);
      build = std::min(build, ms_since(t0));
    }
    const FaceQuery<double> fq(k, bvh);
    char label[32];
    if (size == (1u << 30)) {
      snprintf(label, sizeof label, "one treelet");
    }
    else {
      snprintf(label, sizeof label, "%u blocks", size);
    }
    const uint32_t nt = bvh.treelets().treelet_count();
    printf("    %-11s %u treelets (%.1f blocks each), %u nodes (top tree %u), %.1f MB, build %.0f ms\n", label, nt,
           double(bvh.block_count()) / nt, node_total(bvh), bvh.treelets().top().node_count(),
           double(bvh.bytes()) / (1 << 20), build);
    for (size_t wi = 0; wi < work.size(); wi++) {
      const std::vector<Seg> &segs = work[wi].segs;
      const std::vector<uint32_t> &order = orders[wi];
      for (const bool near : {false, true}) {
        if (near && wi != 1) {
          continue;
        }
        CacheSim sim;
        Counts c, warm;
        for (const uint32_t i : order) {
          near ? (void)replay_near(bvh, segs[i], sim, warm) : replay_full(bvh, segs[i], sim, warm);
        }
        sim.reset_counts();
        for (const uint32_t i : order) {
          near ? (void)replay_near(bvh, segs[i], sim, c) : replay_full(bvh, segs[i], sim, c);
          c.queries++;
        }
        c.mem = sim.counts();
        char what[64];
        snprintf(what, sizeof what, "%s%s", work[wi].name, near ? ", near-first" : "");
        print_counts(what, c);
      }
    }
    /* time */
    const std::vector<Seg> &loc = work[0].segs;
    std::vector<Located> lo(loc.size());
    const double t_loc = time_us(loc.size(), [&] {
      for (const uint32_t i : orders[0]) {
        lo[i] = fq.locate(loc[i].p);
      }
    });
    double t_oh[2], t_fb = 0, t_sp = 0;
    const auto all_block = [](FaceRef, int) { return FaceAction::Block; };
    const auto pass = [](FaceRef, int) { return FaceAction::Pass; };
    for (int wi = 1; wi < 3; wi++) {
      const std::vector<Seg> &segs = work[size_t(wi)].segs;
      litestl::util::Vector<Hit, 16> hs;
      t_oh[wi - 1] = time_us(segs.size(), [&] {
        for (const uint32_t i : orders[size_t(wi)]) {
          fq.ordered_hits(segs[i].p, segs[i].q, RegionRef(), hs);
        }
      });
      if (wi == 1) {
        t_fb = time_us(segs.size(), [&] {
          for (const uint32_t i : orders[1]) {
            fq.first_blocking(segs[i].p, segs[i].q, RegionRef(), all_block);
          }
        });
        litestl::util::Vector<Span, 8> v;
        t_sp = time_us(segs.size(), [&] {
          for (const uint32_t i : orders[1]) {
            fq.spans(segs[i].p, segs[i].q, RegionRef(), pass, v);
          }
        });
      }
    }
    printf("    %-11s time: locate %.2f us, ordered_hits across %.2f, 1/20 %.2f, first_blocking (all block) %.2f, "
           "spans across %.2f\n",
           label, t_loc, t_oh[0], t_oh[1], t_fb, t_sp);
  }
}

void report(const char *name, const Complex<double> &k)
{
  FaceBvh<double> bvh;
  bvh.build(k);
  const FaceQuery<double> fq(k, bvh);
  printf("%s: %u faces, %u blocks, %u treelets of up to %u, %u nodes, %.1f MB\n", name, k.faces.live_count(),
         bvh.block_count(), bvh.treelets().treelet_count(), bvh.treelet_blocks(), node_total(bvh),
         double(bvh.bytes()) / (1 << 20));
  const std::vector<uint32_t> start = treelet_starts(bvh);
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
    /* blocks by position in for_each_block order */
    std::vector<Box> boxes;
    std::vector<const Blk *> ptrs;
    bvh.for_each_block([&](const Blk &b) {
      boxes.push_back(b.box());
      ptrs.push_back(&b);
    });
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
        const std::vector<const Blk *> *ptrs;
        uintptr_t operator()(uint32_t pos) const
        {
          return reinterpret_cast<uintptr_t>((*ptrs)[pos]);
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
            CacheSim *sims[1] = {sim};
            c.nodes += trav_built(
                bvh, sims, 1, [&](const spatial::Node &n, int ch) { return meets_lane(st, n, ch); },
                [&](uint32_t id, const Blk *first, uint32_t count) {
                  c.leaves++;
                  c.blocks += count;
                  leaf(start[id] + uint32_t(first - bvh.treelets().blocks(id)), count);
                });
          },
          Built{&ptrs});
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
        /* (block, (count, position of the first in for_each_block order)) */
        std::vector<std::pair<const Blk *, std::pair<uint32_t, uint32_t>>> leaves;
        CacheSim *sims[3] = {&none, &by_box, &by_tri};
        trav_built(
            bvh, sims, 3, [&](const spatial::Node &n, int ch) { return meets_lane(st, n, ch); },
            [&](uint32_t id, const Blk *first, uint32_t count) {
              leaves.push_back({first, {count, start[id] + uint32_t(first - bvh.treelets().blocks(id))}});
            });
        std::sort(leaves.begin(), leaves.end());
        for (const auto &l : leaves) {
          for (uint32_t j = 0; j < l.second.first; j++) {
            const uint32_t pos = l.second.second + j;
            const Blk &b = l.first[j];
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

  /* 5. treelet sizes */
  {
    std::vector<std::vector<uint32_t>> orders;
    for (const Workload &w : work) {
      orders.push_back(morton(w.segs));
    }
    treelet_sizes(k, work, orders);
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
