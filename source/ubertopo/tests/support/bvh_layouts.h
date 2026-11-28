#pragma once

/* Node layouts for bench_bvh_mem's section 3 (plan 2026-11-24-bvh W9): a
 * binary SAH tree over boxes, collapsed to W children, stored as float nodes
 * and as quantised 64 B nodes, and their traversals, which send node reads
 * to a cache model. Bench code: serial and unoptimised. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "cache_sim.h"
#include "ubertopo/spatial/box.h"
#include "ubertopo/spatial/tree.h"

namespace ubertopo::test::layouts {

using spatial::Box;
using spatial::SegmentTest;
using ubertopo::test::CacheSim;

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

} // namespace ubertopo::test::layouts
