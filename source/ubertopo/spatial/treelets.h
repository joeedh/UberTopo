#pragma once

/* Treelets: a box tree cut into pieces that can be replaced one at a time
 * (plan 2026-11-26-bvh-stage-b W10, §3.1).
 *
 * What it is:
 *  - a treelet is a subtree of a built BoxTree with at most max_blocks
 *    blocks, stored contiguously in a shared buffer: its nodes (128 B each),
 *    then its blocks, on a 128-byte boundary. Node references inside it are
 *    local: a child node is an index into its nodes, a leaf a range of its
 *    blocks. Every treelet has a root node (node 0), whose children are the
 *    subtrees or leaves it groups;
 *  - a table of treelets (buffer, offset, counts, the exact box of the
 *    blocks), and a top BoxTree over those boxes with one treelet per leaf,
 *    whose leaf positions name treelet IDs (top().order());
 *  - at each top-tree leaf position, a Ref: the treelet's nodes and blocks.
 *    Traversals read the top tree's nodes, then Refs, then treelets, and
 *    never the table: the table is for building and updating. A top-tree
 *    lane is then one treelet's box, so near-first order between treelets
 *    comes from the top tree itself;
 *  - bounds(): the exact box of every block.
 * What it guarantees: every block of the cut tree is in exactly one treelet;
 * no treelet holds more than max_blocks; each node's box of a child contains
 * what lies below it, so traversals find every block whose box a segment
 * meets, as the cut tree's would. The cut depends only on the tree, so a
 * build stays deterministic and independent of the band count.
 * What it doesn't: change after build (W11 adds updates in new buffers).
 * Copies share every buffer. */

#include <cstdint>
#include <span>

#include "litestl/util/rc_buffer.h"
#include "litestl/util/vector.h"
#include "ubertopo/spatial/box.h"
#include "ubertopo/spatial/tree.h"

namespace ubertopo::spatial {

struct TreeletEntry {
  uint32_t buffer = 0;
  uint32_t nodes = 0, blocks = 0;
  uint32_t pad = 0;
  uint64_t offset = 0; /* bytes into the buffer, a multiple of 128 */
  Box box;             /* the exact box of the blocks */
};

/** 128 bytes of a treelet buffer. */
struct Line128 {
  unsigned char b[128];
};
using TreeletBuffer = litestl::util::RcBuffer<Aligned<Line128, 128>>;

template <typename B> class Treelets {
public:
  /** The default size: plan 2026-11-26-bvh-stage-b §3.1, measured in W10. */
  static constexpr uint32_t kDefaultBlocks = 96;

  /** Cuts @p tree, built over the boxes of @p blocks in their order (input
   * box i is block i), into treelets of at most @p max_blocks blocks (at
   * least BoxTree::kLeafSize). */
  void build(const BoxTree &tree, std::span<const B> blocks, uint32_t max_blocks);

  bool empty() const
  {
    return count_ == 0;
  }
  uint32_t treelet_count() const
  {
    return count_;
  }
  uint32_t block_count() const
  {
    return blocks_;
  }
  /** The exact box of every block (empty if there are none). */
  const Box &bounds() const
  {
    return bounds_;
  }
  const TreeletEntry &entry(uint32_t id) const
  {
    return table_.data()[id];
  }
  const Node *nodes(uint32_t id) const
  {
    const TreeletEntry &e = entry(id);
    return reinterpret_cast<const Node *>(base(e));
  }
  const B *blocks(uint32_t id) const
  {
    const TreeletEntry &e = entry(id);
    return reinterpret_cast<const B *>(base(e) + size_t(e.nodes) * sizeof(Node));
  }
  /** The tree over the treelets' boxes, one treelet per leaf. */
  const BoxTree &top() const
  {
    return top_;
  }
  /** Where a treelet's nodes and blocks are. */
  struct Ref {
    const Node *nodes;
    const B *blocks;
  };
  /** The Ref at top-tree leaf position @p pos (of treelet top().order()[pos]). */
  const Ref &ref_at(uint32_t pos) const
  {
    return refs_.data()[pos];
  }

  /** fn(const B &) for every block, treelet by treelet. */
  template <typename Fn> void for_each_block(Fn &&fn) const
  {
    for (uint32_t id = 0; id < count_; id++) {
      const B *b = blocks(id);
      for (uint32_t i = 0; i < entry(id).blocks; i++) {
        fn(b[i]);
      }
    }
  }

  /** meets(node, child) decides for the top tree's nodes and every treelet's;
   * fn(const B *first, uint32_t count) gets each leaf met. Returns the nodes
   * visited, top tree and treelets. */
  template <typename Meets, typename Fn> uint32_t traverse(Meets &&meets, Fn &&fn) const
  {
    /* the lambda adds to visited: += evaluates its right side first (C++17) */
    uint32_t visited = 0;
    visited += top_.traverse(meets, [&](uint32_t first, uint32_t count) {
      for (uint32_t p = first; p < first + count; p++) {
        const Ref &r = ref_at(p);
        visited += traverse_nodes(r.nodes, meets, [&](uint32_t f, uint32_t n) { fn(r.blocks + f, n); });
      }
    });
    return visited;
  }
  /** Each leaf whose box segment @p s meets. */
  template <typename Fn> void for_each_leaf(const SegmentTest &s, Fn &&fn) const
  {
    traverse(
        [&](const Node &n, int c) {
          const float lo[3] = {n.lo[0][c], n.lo[1][c], n.lo[2][c]}, hi[3] = {n.hi[0][c], n.hi[1][c], n.hi[2][c]};
          return s.meets(lo, hi);
        },
        fn);
  }
  /** Each leaf whose box meets the closed box @p bx. */
  template <typename Fn> void for_each_leaf(const Box &bx, Fn &&fn) const
  {
    traverse([&](const Node &n, int c) { return n.box(c).overlaps(bx); }, fn);
  }
  /** Each leaf that segment @p s enters no later than @p cutoff, near-first:
   * the treelets in the top tree's near order (near_nodes), each by
   * near_nodes on its own stack. fn may lower @p cutoff. */
  template <typename Fn> void for_each_leaf_near(const SegmentTest &s, const double &cutoff, Fn &&fn) const
  {
    top_.for_each_leaf_near(s, cutoff, [&](uint32_t first, uint32_t count) {
      for (uint32_t p = first; p < first + count; p++) {
        const Ref &r = ref_at(p);
        near_nodes(r.nodes, s, cutoff, [&](uint32_t f, uint32_t c) { fn(r.blocks + f, c); });
      }
    });
  }

  /** Bytes of the treelet buffers, the table, the top tree's nodes and the
   * Refs. */
  size_t bytes() const;
  /** Same treelets, byte for byte, and the same top tree. */
  bool same_as(const Treelets &o) const;
  /** Test hook: the number of broken invariants (§3.1): counts, the
   * max_blocks bound, local references in range, boxes containing what lies
   * below them (node lanes, treelet boxes, the top tree's leaves), entries
   * inside their buffers and not overlapping, bounds the union of the
   * treelet boxes, depth within 64 per tree, one treelet per top-tree leaf
   * and each Ref that treelet's. */
  int check_invariants(uint32_t max_blocks) const;

private:
  const unsigned char *base(const TreeletEntry &e) const
  {
    return reinterpret_cast<const unsigned char *>(buffers_[int(e.buffer)].data()) + e.offset;
  }

  litestl::util::RcBuffer<TreeletEntry> table_;
  litestl::util::RcBuffer<Ref> refs_;
  uint32_t count_ = 0, blocks_ = 0;
  litestl::util::Vector<TreeletBuffer, 1> buffers_;
  BoxTree top_;
  Box bounds_;
};

} // namespace ubertopo::spatial
