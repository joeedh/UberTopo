#pragma once

/* Treelets: a box tree cut into pieces that can be replaced one at a time
 * (plan 2026-11-26-bvh-stage-b W10 and W11a, §3.1 and §3.2).
 *
 * What it is:
 *  - a treelet is a subtree of a built BoxTree with at most max_blocks
 *    blocks, stored contiguously in a shared buffer: its nodes (128 B each),
 *    then its blocks, on a 128-byte boundary. Node references inside it are
 *    local: a child node is an index into its nodes, a leaf a range of its
 *    blocks. Every treelet has a root node (node 0), whose children are the
 *    subtrees or leaves it groups;
 *  - a table of treelets by ID (buffer, offset, counts, the exact box of the
 *    blocks, the sum of the blocks' half areas). An ID with no nodes is free,
 *    and is reused lowest first;
 *  - a top BoxTree over the live treelets' boxes with one treelet per leaf,
 *    and at each leaf position the treelet's ID and a Ref: its nodes and
 *    blocks. Traversals read the top tree's nodes, then Refs, then treelets,
 *    and never the table: the table is for building and updating. A top-tree
 *    lane is then one treelet's box, so near-first order between treelets
 *    comes from the top tree itself;
 *  - bounds(): the exact box of every block.
 * What it guarantees: every block is in exactly one treelet; no treelet holds
 * more than max_blocks; each node's box of a child contains what lies below
 * it, so traversals find every block whose box a segment meets. A build
 * depends only on the tree it cuts, and an update only on the treelets
 * before it and the changes, never on the band count.
 * Updates (update()) replace the treelets that held or gain a changed
 * owner's blocks, writing them into one new buffer; old buffers stay alive
 * while copies use them, and are repacked when dead bytes outweigh live
 * ones. Copies share every buffer, and an update never writes one a copy
 * can see. */

#include <cstdint>
#include <span>

#include "litestl/util/map.h"
#include "litestl/util/rc_buffer.h"
#include "litestl/util/vector.h"
#include "ubertopo/spatial/box.h"
#include "ubertopo/spatial/tree.h"

namespace ubertopo::spatial {

struct TreeletEntry {
  uint32_t buffer = 0;
  uint32_t nodes = 0, blocks = 0; /* both 0: a free ID */
  uint32_t pad = 0;
  uint64_t offset = 0;   /* bytes into the buffer, a multiple of 128 */
  Box box;               /* the exact box of the blocks */
  double block_area = 0; /* the sum of the blocks' half areas (quality) */
  bool free() const
  {
    return nodes == 0;
  }
};

/** 128 bytes of a treelet buffer. */
struct Line128 {
  unsigned char b[128];
};
using TreeletBuffer = litestl::util::RcBuffer<Aligned<Line128, 128>>;

/** Owner (a block's `face`) -> the IDs of the treelets holding its blocks,
 * for the treelets of one generation: one ID inline, a side map for owners in
 * several. Filled by Treelets::fill_map, kept by Treelets::update. */
struct OwnerMap {
  static constexpr uint32_t kNone = 0xffffffffu, kMany = 0xfffffffeu;
  using Ids = litestl::util::Vector<uint32_t, 4>;

  uint64_t generation = 0;
  litestl::util::Vector<uint32_t> first; /* per owner row: an ID, kNone or kMany */
  litestl::util::Map<uint32_t, Ids> many;

  /** The treelets of owner @p o, ascending, into @p out (cleared). */
  void get(uint32_t o, Ids &out) const;
  /** Sets owner @p o's treelets to @p ids (ascending, unique). */
  void set(uint32_t o, std::span<const uint32_t> ids);
  void clear();
  /** The same generation and the same treelets for every owner. */
  bool same_as(const OwnerMap &m) const;
};

/** A new generation for a treelet set: process-wide and increasing, so a
 * map can't match another set's. */
uint64_t next_treelet_generation();

/** What an update did (tests and benches read it). */
struct TreeletUpdate {
  bool refused = false;               /* the map is of another generation: nothing done */
  bool over = false;                  /* more changed owners than max_changed: nothing done */
  uint32_t owners = 0, unchanged = 0; /* given, and dropped as equal to what is stored */
  uint32_t rebuilt = 0;               /* treelets rebuilt, merged ones included */
  uint32_t splits = 0;                /* extra treelets from cutting one over max_blocks */
  uint32_t merges = 0, dropped = 0, added = 0;
  bool refit = false;     /* the top tree was refit, not rebuilt */
  bool compacted = false; /* every treelet was repacked into one buffer */
  /** The treelets whose box changed, ascending IDs: rebuilt ones whose box
   * differs, added ones and dropped ones. The top tree's refit or rebuild
   * took these (plan 2026-12-02-uv-generation W1c). */
  litestl::util::Vector<uint32_t> moved;
  /** bounds() changed: the signal coredcc reads, for which one tree is one
   * primitive. */
  bool bounds_changed = false;
};

template <typename B> class Treelets {
public:
  /** The default size: plan 2026-11-26-bvh-stage-b §3.1, measured in W10. */
  static constexpr uint32_t kDefaultBlocks = 96;
  /** Placement keeps an owner in an old treelet while that treelet's half
   * area grows by at most this factor (§3.2). */
  static constexpr double kGrow = 2.0;
  /** More buffers than this, or more dead bytes than live: compact. */
  static constexpr uint32_t kMaxBuffers = 256;
  /** quality() above this times quality_at_build(): degraded(). */
  static constexpr double kDegraded = 1.5;

  /** Cuts @p tree, built over the boxes of @p blocks in their order (input
   * box i is block i), into treelets of at most @p max_blocks blocks (at
   * least BoxTree::kLeafSize). */
  void build(const BoxTree &tree, std::span<const B> blocks, uint32_t max_blocks);

  /** One owner's blocks after an edit: none if the owner is gone. */
  struct Change {
    uint32_t owner;
    std::span<const B> blocks;
  };
  /** Replaces the blocks of each changed owner (unique owners, in any
   * order) by its new ones (§3.2): an owner whose new blocks equal its stored
   * ones, compared sorted by tri[0], is dropped; the others leave their
   * treelets and are placed, owner by owner in ascending order, into one of
   * their old treelets if its box grows by at most kGrow, else into the one
   * the top tree's least growth leads to; small treelets are merged; every
   * treelet that changed is rebuilt (BoxTree::build_serial, then the cut), in
   * parallel; the top tree is refit if the set of treelets stayed the same,
   * else rebuilt. @p map must be of this generation and is kept up to date;
   * otherwise nothing is done and the result says refused. If more than
   * @p max_changed owners remain once the unchanged ones are dropped, nothing
   * is done and the result says over: the caller builds instead. */
  TreeletUpdate update(std::span<const Change> changes, OwnerMap &map, uint32_t max_blocks,
                       uint32_t max_changed = 0xffffffffu);
  /** Fills @p map from the treelets, for owners below @p owners. */
  void fill_map(OwnerMap &map, uint32_t owners) const;
  /** Appends owner @p o's stored blocks, treelet by treelet, to @p out. */
  void owner_blocks(uint32_t o, const OwnerMap &map, litestl::util::Vector<B> &out) const;

  bool empty() const
  {
    return live_ == 0;
  }
  /** Live treelets. */
  uint32_t treelet_count() const
  {
    return live_;
  }
  /** IDs in the table, free ones included. */
  uint32_t id_count() const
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
    return reinterpret_cast<const Node *>(base(entry(id)));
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
  /** The Ref at top-tree leaf position @p pos. */
  const Ref &ref_at(uint32_t pos) const
  {
    return refs_.data()[pos];
  }
  /** The treelet ID at top-tree leaf position @p pos. */
  uint32_t id_at(uint32_t pos) const
  {
    return leaf_id_.data()[pos];
  }
  /** Grows with every build and update; OwnerMap carries it. */
  uint64_t generation() const
  {
    return generation_;
  }
  /** R of §3.2: (Σ over top-tree nodes of half area × blocks below + Σ over
   * treelets of half area × blocks) / Σ of block half areas. Lower is
   * better; it doesn't change with scale. */
  double quality() const
  {
    return r_;
  }
  double quality_at_build() const
  {
    return r0_;
  }
  /** quality() has grown past kDegraded times its value at build. The
   * caller decides whether to rebuild. */
  bool degraded() const
  {
    return r_ > kDegraded * r0_;
  }
  uint32_t buffer_count() const
  {
    return uint32_t(buffers_.size());
  }
  /** Bytes of live treelets, and of the buffers' other bytes. */
  uint64_t live_bytes() const;
  uint64_t dead_bytes() const;

  /** fn(const B &) for every block, treelet by treelet in ID order. */
  template <typename Fn> void for_each_block(Fn &&fn) const
  {
    for (uint32_t id = 0; id < count_; id++) {
      const TreeletEntry &e = entry(id);
      if (e.free()) {
        continue;
      }
      const B *b = blocks(id);
      for (uint32_t i = 0; i < e.blocks; i++) {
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

  /** fn(const B *first, uint32_t count) for each leaf no farther than
   * cutoff(), near-first, by any distance (near_nodes_by): the treelets in
   * the top tree's near order, each on its own stack. */
  template <typename Entry, typename Cutoff, typename Fn>
  void traverse_near(Entry &&entry, Cutoff &&cutoff, Fn &&fn) const
  {
    if (empty()) {
      return;
    }
    near_nodes_by(top_.nodes(), entry, cutoff, [&](uint32_t first, uint32_t count) {
      for (uint32_t p = first; p < first + count; p++) {
        const Ref &r = ref_at(p);
        near_nodes_by(r.nodes, entry, cutoff, [&](uint32_t f, uint32_t c) { fn(r.blocks + f, c); });
      }
    });
  }

  /** Bytes of the buffers, the table, the top tree's nodes and the Refs. */
  size_t bytes() const;
  /** Same treelets, byte for byte, the same IDs and the same top tree. */
  bool same_as(const Treelets &o) const;
  /** Test hook: the number of broken invariants (§3.1): counts, the
   * max_blocks bound, local references in range, boxes containing what lies
   * below them (node lanes, treelet boxes, the top tree's leaves), live
   * entries inside their buffers and not overlapping, free IDs exactly the
   * free list, live byte counts, bounds the union of the treelet boxes,
   * depth within 64 per treelet (the top tree's, like every BoxTree's, is
   * checked as it is built), one live treelet per top-tree leaf and each Ref
   * that treelet's. */
  int check_invariants(uint32_t max_blocks) const;

private:
  /* a treelet to be: a whole subtree, or lanes of one node grouped */
  struct Group {
    uint32_t whole = Node::kNone; /* a node of the cut tree */
    uint32_t parent = 0;          /* else: lanes of this node */
    uint8_t lanes[4] = {};
    uint8_t nlanes = 0;
    uint32_t nodes = 0, blocks = 0;
  };
  static uint64_t group_bytes(uint32_t nodes, uint32_t blocks)
  {
    return (uint64_t(nodes) * sizeof(Node) + uint64_t(blocks) * sizeof(B) + 127) / 128 * 128;
  }
  /** The cut of §3.1 into @p groups. */
  static void cut(const BoxTree &tree, uint32_t max_blocks, litestl::util::Vector<Group> &groups);
  /** Writes group @p g of @p tree (over @p blocks) at @p at; sets @p e's
   * counts, box and block area. */
  static void write(const BoxTree &tree, std::span<const B> blocks, const Group &g, unsigned char *at, TreeletEntry &e);

  /** The top tree over every live treelet, leaf IDs and Refs. */
  void rebuild_top();
  /** The top tree refit for the treelets @p changed (whose boxes and
   * addresses changed), and their Refs. */
  void refit_top(std::span<const uint32_t> changed);
  void make_refs();
  /** Counts, bounds and quality, from the table and the top tree. */
  void measure();
  /** The live treelet that the top tree's least growth leads to for a box
   * @p b (kNone if there are none). */
  uint32_t descend(const Box &b) const;
  /** Repacks the live treelets among the @p n entries of @p tab into one
   * new buffer. */
  void compact(TreeletEntry *tab, uint32_t n);

  const unsigned char *base(const TreeletEntry &e) const
  {
    return reinterpret_cast<const unsigned char *>(buffers_[int(e.buffer)].data()) + e.offset;
  }

  litestl::util::RcBuffer<TreeletEntry> table_;
  uint32_t count_ = 0, live_ = 0, blocks_ = 0;
  litestl::util::Vector<uint32_t> free_; /* descending: the lowest is last */
  litestl::util::Vector<TreeletBuffer, 1> buffers_;
  litestl::util::Vector<uint64_t, 1> live_bytes_; /* per buffer */
  BoxTree top_;
  litestl::util::RcBuffer<uint32_t> top_input_; /* top tree input -> ID */
  litestl::util::RcBuffer<uint32_t> leaf_id_;   /* leaf position -> ID */
  litestl::util::RcBuffer<uint32_t> pos_of_;    /* ID -> leaf position, as of the last rebuild_top */
  litestl::util::RcBuffer<Ref> refs_;           /* leaf position -> Ref */
  Box bounds_;
  uint64_t generation_ = 0;
  double r_ = 0, r0_ = 0;
};

} // namespace ubertopo::spatial
