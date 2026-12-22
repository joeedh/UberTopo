#pragma once

/* Dual traversals of two box trees, nearest box pairs first (plan
 * 2026-12-22-clearance-overlap-thickness, stage 0).
 *
 * near_pairs(a, b, cutoff, fn) visits pairs of leaves, one of each tree, in
 * the order of a lower bound of the distance between their boxes. A pair
 * whose bound is above cutoff() is skipped; cutoff() is read at every step,
 * so fn may lower it. What it guarantees: every pair of leaves whose boxes
 * are no farther apart than the final cutoff() is visited, unless fn stops
 * the traversal. The least bound of the pairs it didn't visit (skipped, or
 * left when fn stopped) is reported, so a caller can say how near the rest
 * could be.
 *
 * The trees are node sources (NodeSource below): a BoxTree, or the treelets
 * of a FaceBvh (a top tree over treelets). Their boxes are scaled by a power
 * of two, so a Lattice tree, which holds raw values, is read in metres
 * exactly. Box distances are rounded down. */

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/spatial/box.h"
#include "ubertopo/spatial/tree.h"
#include "ubertopo/spatial/treelets.h"

namespace ubertopo::spatial {

/** A node to open, or a leaf (count > 0), of a node source. */
struct NearItem {
  Box box;
  const Node *nodes = nullptr;
  const void *payload = nullptr; /* the source's: a treelet's blocks */
  uint32_t ref = 0, count = 0;
  uint8_t level = 0; /* the source's: top tree or treelet */

  bool leaf() const
  {
    return count != 0;
  }
};

/** A lower bound of the distance between closed boxes @p a and @p b: each
 * gap has one rounding, the sum of squares and the root a few more, so the
 * result is scaled down by 2^-49. */
inline double box_distance_below(const Box &a, const Box &b)
{
  double s = 0;
  for (int i = 0; i < 3; i++) {
    const double g = std::max({0.0, b.lo[i] - a.hi[i], a.lo[i] - b.hi[i]});
    s += g * g;
  }
  return std::sqrt(s) * (1 - 0x1p-49);
}

/** Lane @p c of node @p n, times @p scale (a power of two: exact). */
inline Box lane_box(const Node &n, int c, double scale)
{
  Box b;
  for (int i = 0; i < 3; i++) {
    b.lo[i] = double(n.lo[i][c]) * scale;
    b.hi[i] = double(n.hi[i][c]) * scale;
  }
  return b;
}

inline Box scaled(const Box &b, double scale)
{
  Box o;
  for (int i = 0; i < 3; i++) {
    o.lo[i] = b.lo[i] * scale;
    o.hi[i] = b.hi[i] * scale;
  }
  return o;
}

/** A tree read by near_pairs: root() gives the first item (false if the tree
 * is empty), expand() calls fn(item) for each child of a node item. */
template <typename S>
concept NodeSource = requires(const S &s, NearItem &out, const NearItem &it) {
  { s.root(out) } -> std::same_as<bool>;
  s.expand(it, [](const NearItem &) {});
};

/** A BoxTree; a leaf's ref and count are positions in order(). */
struct BoxTreeSource {
  const BoxTree *tree = nullptr;
  double scale = 1;

  bool root(NearItem &out) const
  {
    if (!tree || tree->empty()) {
      return false;
    }
    out = NearItem();
    out.box = scaled(tree->bounds(), scale);
    out.nodes = tree->nodes();
    return true;
  }
  template <typename Fn> void expand(const NearItem &it, Fn &&fn) const
  {
    const Node &n = it.nodes[it.ref];
    for (int c = 0; c < 4; c++) {
      if (n.count[c] == 0 && n.ref[c] == Node::kNone) {
        continue;
      }
      NearItem ch;
      ch.box = lane_box(n, c, scale);
      ch.nodes = it.nodes;
      ch.ref = n.ref[c];
      ch.count = n.count[c];
      fn(ch);
    }
  }
};

/** Treelets<B>; a leaf is count blocks from (const B *)payload + ref. */
template <typename B> struct TreeletSource {
  const Treelets<B> *tl = nullptr;
  double scale = 1;

  const B *blocks(const NearItem &leaf) const
  {
    return static_cast<const B *>(leaf.payload) + leaf.ref;
  }
  bool root(NearItem &out) const
  {
    if (!tl || tl->empty()) {
      return false;
    }
    out = NearItem();
    out.box = scaled(tl->bounds(), scale);
    out.nodes = tl->top().nodes();
    out.level = 0;
    return true;
  }
  template <typename Fn> void expand(const NearItem &it, Fn &&fn) const
  {
    const Node &n = it.nodes[it.ref];
    for (int c = 0; c < 4; c++) {
      if (n.count[c] == 0 && n.ref[c] == Node::kNone) {
        continue;
      }
      if (it.level == 0 && n.count[c]) {
        /* a top-tree leaf: its treelets, each by its root node */
        for (uint32_t p = n.ref[c]; p < n.ref[c] + n.count[c]; p++) {
          const auto &r = tl->ref_at(p);
          NearItem ch;
          ch.box = scaled(tl->entry(tl->id_at(p)).box, scale);
          ch.nodes = r.nodes;
          ch.payload = r.blocks;
          ch.level = 1;
          fn(ch);
        }
        continue;
      }
      NearItem ch;
      ch.box = lane_box(n, c, scale);
      ch.nodes = it.nodes;
      ch.payload = it.payload;
      ch.ref = n.ref[c];
      ch.count = it.level == 0 ? 0 : n.count[c];
      ch.level = it.level;
      fn(ch);
    }
  }
};

static_assert(NodeSource<BoxTreeSource>);

/** What near_pairs did. */
struct NearPairs {
  /** The least lower bound of the pairs not visited: skipped as beyond the
   * cutoff, or left when fn stopped. Infinite if there were none. */
  double unvisited = INFINITY;
  bool stopped = false; /* fn returned false */
  uint32_t leaf_pairs = 0, node_pairs = 0;
};

/** Visits leaf pairs of @p a and @p b nearest first (see the header
 * comment): fn(const NearItem &leaf_a, const NearItem &leaf_b, double lower)
 * returns false to stop. cutoff() is the bound beyond which nothing is
 * wanted; a pair is skipped unless its lower bound is at most cutoff(). Ties
 * are visited in the order they were found, so the order is deterministic. */
template <NodeSource SA, NodeSource SB, typename Cutoff, typename Fn>
NearPairs near_pairs(const SA &a, const SB &b, Cutoff &&cutoff, Fn &&fn)
{
  struct Pair {
    double lower;
    uint64_t seq;
    NearItem x, y;
  };
  NearPairs out;
  NearItem ra, rb;
  if (!a.root(ra) || !b.root(rb)) {
    return out;
  }
  litestl::util::Vector<Pair> heap;
  uint64_t seq = 0;
  /* a min-heap on (lower, seq) */
  const auto later = [](const Pair &p, const Pair &q) {
    return p.lower > q.lower || (p.lower == q.lower && p.seq > q.seq);
  };
  const auto push = [&](const NearItem &x, const NearItem &y) {
    const double lower = box_distance_below(x.box, y.box);
    if (!(lower <= cutoff())) {
      out.unvisited = std::min(out.unvisited, lower);
      return;
    }
    heap.append({lower, seq++, x, y});
    std::push_heap(heap.begin(), heap.end(), later);
  };
  push(ra, rb);
  while (!heap.isEmpty()) {
    std::pop_heap(heap.begin(), heap.end(), later);
    const Pair top = heap.pop_back();
    if (!(top.lower <= cutoff())) {
      /* so is everything left */
      out.unvisited = std::min(out.unvisited, top.lower);
      break;
    }
    if (top.x.leaf() && top.y.leaf()) {
      out.leaf_pairs++;
      if (!fn(top.x, top.y, top.lower)) {
        out.stopped = true;
        if (!heap.isEmpty()) {
          out.unvisited = std::min(out.unvisited, heap[0].lower);
        }
        break;
      }
      continue;
    }
    out.node_pairs++;
    /* open the node with the larger box, or the one that isn't a leaf */
    const bool open_x = !top.x.leaf() && (top.y.leaf() || top.x.box.half_area() >= top.y.box.half_area());
    if (open_x) {
      a.expand(top.x, [&](const NearItem &c) { push(c, top.y); });
    }
    else {
      b.expand(top.y, [&](const NearItem &c) { push(top.x, c); });
    }
  }
  return out;
}

} // namespace ubertopo::spatial
