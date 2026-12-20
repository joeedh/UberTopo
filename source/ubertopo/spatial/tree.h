#pragma once

/* A static 4-wide box tree (plan 2026-11-24-bvh W5, §4.4; D1).
 *
 * What it guarantees:
 *  - built over boxes, it puts every input box in exactly one leaf. order()
 *    says which input box is at each leaf position, and a leaf covers a
 *    contiguous range of positions, at most kLeafSize long;
 *  - every node's box of a child contains the boxes below it (floats rounded
 *    outward), so a traversal that tests boxes conservatively finds every
 *    leaf whose input box a segment or box meets;
 *  - the tree depends only on the boxes and their order, not on the number
 *    of threads;
 *  - once built it isn't changed. Copies share the nodes, and any number of
 *    threads may traverse one tree.
 * What it doesn't: it knows nothing of what the boxes hold (topo/face_bvh.h
 * puts blocks of triangles in them) and leaves exact tests to its caller.
 *
 * Nodes are 128 bytes: the six bounds of four children as float lanes, then
 * the four children's references and counts. A child is a node (count 0,
 * ref its index), a leaf (count 1..kLeafSize, ref its first position), or
 * empty (count 0, ref kNone, an empty box). Node 0 is the root. A node's
 * child nodes are adjacent. */

#include <cstdint>
#include <span>

#include "litestl/util/rc_buffer.h"
#include "litestl/util/vector.h"
#include "ubertopo/spatial/box.h"

namespace ubertopo::spatial {

struct Node {
  static constexpr uint32_t kNone = 0xffffffffu;
  float lo[3][4], hi[3][4]; /* [axis][child] */
  uint32_t ref[4];
  uint32_t count[4];

  bool is_leaf(int c) const
  {
    return count[c] != 0;
  }
  bool is_node(int c) const
  {
    return count[c] == 0 && ref[c] != kNone;
  }
  /** The box of child @p c, as doubles. */
  Box box(int c) const
  {
    Box b;
    for (int i = 0; i < 3; i++) {
      b.lo[i] = lo[i][c];
      b.hi[i] = hi[i][c];
    }
    return b;
  }
};
static_assert(sizeof(Node) == 128 && sizeof(Aligned<Node, 64>) == 128);

/** The traversal of BoxTree::traverse over any node array with root 0 (a
 * BoxTree's, or a treelet's): meets(node, child) decides, fn(ref, count)
 * gets each leaf met, a node's leaves in child order, then its child nodes,
 * depth first. Returns the nodes visited. */
template <typename Meets, typename Fn> uint32_t traverse_nodes(const Node *nodes, Meets &&meets, Fn &&fn)
{
  /* at most 3 pending children per level: 64 levels of SAH and count splits
   * fit */
  uint32_t stack[256], top = 0, visited = 0;
  stack[top++] = 0;
  while (top) {
    const Node &n = nodes[stack[--top]];
    visited++;
    bool down[4] = {};
    for (int c = 0; c < 4; c++) {
      if ((n.count[c] == 0 && n.ref[c] == Node::kNone) || !meets(n, c)) {
        continue;
      }
      if (n.count[c]) {
        fn(n.ref[c], n.count[c]);
      }
      else {
        down[c] = true;
      }
    }
    for (int c = 3; c >= 0; c--) { /* pushed in reverse: visited in order */
      if (down[c]) {
        stack[top++] = n.ref[c];
      }
    }
  }
  return visited;
}

/** fn(ref, count) for each leaf of the node array @p nodes (root 0) whose box
 * segment @p s meets at a parameter no later than @p cutoff, nearer children
 * first: depth first, with each node's children by where the segment enters
 * them. @p cutoff is read at every step, so fn may lower it; what lies
 * beyond is skipped. */
template <typename Fn> void near_nodes(const Node *nodes, const SegmentTest &s, const double &cutoff, Fn &&fn)
{
  struct Item {
    double t;
    uint32_t ref, count;
  };
  /* each node replaces itself by at most 4 items: 64 levels fit */
  Item stack[256];
  uint32_t top = 0;
  stack[top++] = {0.0, 0, 0};
  while (top) {
    const Item it = stack[--top];
    if (it.t > cutoff) {
      continue;
    }
    if (it.count) {
      fn(it.ref, it.count);
      continue;
    }
    const Node &n = nodes[it.ref];
    Item kids[4];
    int nk = 0;
    for (int c = 0; c < 4; c++) {
      double t;
      const float lo[3] = {n.lo[0][c], n.lo[1][c], n.lo[2][c]}, hi[3] = {n.hi[0][c], n.hi[1][c], n.hi[2][c]};
      if ((n.count[c] == 0 && n.ref[c] == Node::kNone) || !s.meets_at(lo, hi, t) || t > cutoff) {
        continue;
      }
      /* by t, then child order: insertion, farthest first on the stack */
      int j = nk++;
      for (; j > 0 && kids[j - 1].t <= t; j--) {
        kids[j] = kids[j - 1];
      }
      kids[j] = {t, n.ref[c], n.count[c]};
    }
    for (int j = 0; j < nk; j++) {
      stack[top++] = kids[j];
    }
  }
}

/** The same for any distance: entry(node, child) is at most the distance to
 * whatever lies in that child, and cutoff() the distance beyond which nothing
 * is wanted, read at every step. A child is skipped unless
 * entry <= cutoff(), so a NaN skips it. */
template <typename Entry, typename Cutoff, typename Fn>
void near_nodes_by(const Node *nodes, Entry &&entry, Cutoff &&cutoff, Fn &&fn)
{
  struct Item {
    double t;
    uint32_t ref, count;
  };
  Item stack[256]; /* as near_nodes */
  uint32_t top = 0;
  stack[top++] = {0.0, 0, 0};
  while (top) {
    const Item it = stack[--top];
    if (!(it.t <= cutoff())) {
      continue;
    }
    if (it.count) {
      fn(it.ref, it.count);
      continue;
    }
    const Node &n = nodes[it.ref];
    const double limit = cutoff();
    Item kids[4];
    int nk = 0;
    for (int c = 0; c < 4; c++) {
      if (n.count[c] == 0 && n.ref[c] == Node::kNone) {
        continue;
      }
      const double t = entry(n, c);
      if (!(t <= limit)) {
        continue;
      }
      int j = nk++;
      for (; j > 0 && kids[j - 1].t <= t; j--) {
        kids[j] = kids[j - 1];
      }
      kids[j] = {t, n.ref[c], n.count[c]};
    }
    for (int j = 0; j < nk; j++) {
      stack[top++] = kids[j];
    }
  }
}

class BoxTree {
public:
  static constexpr uint32_t kLeafSize = 4;
  static constexpr uint32_t kBins = 16;
  /** Splits are by the SAH down to this depth, by count below it. */
  static constexpr int kMaxSahDepth = 48;

  /** Builds over @p boxes, which mustn't be empty boxes, with leaves of at
   * most @p leaf_size (1 to kLeafSize) boxes. In parallel; the result
   * doesn't depend on the number of threads. */
  void build(std::span<const Box> boxes, uint32_t leaf_size = kLeafSize);
  /** The same on the calling thread alone, for builds that are themselves
   * run in parallel (treelet rebuilds, plan 2026-11-26-bvh-stage-b §3.1).
   * The same nodes as build() but numbered depth first, so the same tree
   * except for node indices. */
  void build_serial(std::span<const Box> boxes, uint32_t leaf_size = kLeafSize);

  bool empty() const
  {
    return node_count_ == 0;
  }
  uint32_t node_count() const
  {
    return node_count_;
  }
  /** On 64-byte boundaries. */
  const Node *nodes() const
  {
    return reinterpret_cast<const Node *>(nodes_.data());
  }
  /** The input box at each leaf position. */
  std::span<const uint32_t> order() const
  {
    return std::span<const uint32_t>(order_.data(), order_count_);
  }
  /** The exact box of all input boxes. */
  const Box &bounds() const
  {
    return bounds_;
  }
  /** Identity of the node buffer (copies share it). */
  const void *id() const
  {
    return nodes_.id();
  }
  bool same_as(const BoxTree &o) const;
  /** Refits after the boxes at leaf @p positions moved to @p boxes (one
   * each), in a tree whose leaves hold one box each (build(boxes, 1)): their
   * lanes, and the lanes above them, become the boxes of what they hold,
   * rounded outward to floats as in a build. bounds() becomes @p bounds,
   * which the caller knows exactly. The shape stays. The nodes are copied
   * first, so copies of the tree keep theirs: O(nodes) for the copy, then
   * O(positions × depth). The leaf and parent links are computed at the
   * first refit and kept. */
  void refit(std::span<const uint32_t> positions, std::span<const Box> boxes, const Box &bounds);

  /** fn(first, count) for each leaf whose box segment @p s meets: a node's
   * leaves in child order, then its child nodes, depth first. */
  template <typename Fn> void for_each_leaf(const SegmentTest &s, Fn &&fn) const
  {
    traverse([&](const Node &n, int c) { return s.meets(lane_lo(n, c).v, lane_hi(n, c).v); }, fn);
  }
  /** fn(first, count) for each leaf whose box segment @p s meets at a
   * parameter no later than @p cutoff, nearer children first (near_nodes). */
  template <typename Fn> void for_each_leaf_near(const SegmentTest &s, const double &cutoff, Fn &&fn) const
  {
    if (!empty()) {
      near_nodes(nodes(), s, cutoff, fn);
    }
  }
  /** The same for leaves whose box meets the closed box @p b. */
  template <typename Fn> void for_each_leaf(const Box &b, Fn &&fn) const
  {
    traverse([&](const Node &n, int c) { return n.box(c).overlaps(b); }, fn);
  }
  /** The number of nodes a traversal visited (for benches). */
  template <typename Meets, typename Fn> uint32_t traverse(Meets &&meets, Fn &&fn) const
  {
    return empty() ? 0 : traverse_nodes(nodes(), meets, fn);
  }

private:
  void build_impl(std::span<const Box> boxes, uint32_t leaf_size, bool parallel);

  litestl::util::RcBuffer<Aligned<Node, 64>> nodes_;
  uint32_t node_count_ = 0;
  litestl::util::RcBuffer<uint32_t> order_;
  uint32_t order_count_ = 0;
  /* for refit: the leaf lane of each position, then each node's parent lane */
  litestl::util::RcBuffer<uint32_t> links_;
  Box bounds_;

  struct Lane {
    float v[3];
  };
  static Lane lane_lo(const Node &n, int c)
  {
    return {{n.lo[0][c], n.lo[1][c], n.lo[2][c]}};
  }
  static Lane lane_hi(const Node &n, int c)
  {
    return {{n.hi[0][c], n.hi[1][c], n.hi[2][c]}};
  }
};

} // namespace ubertopo::spatial
