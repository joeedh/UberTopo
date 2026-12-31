#pragma once

/* A tree over the boxes of triangles, built for one search through a large
 * part of a mesh and then thrown away. The check for crossing faces
 * (validate_grid.cc) uses it in place of the editor's lasting FaceGrid when
 * enough of the mesh is listed (plan 2026-12-28-faster-set-positions, stage 3).
 *
 *  - It holds the triangles that it is given and nothing else, each named by
 *    its face and its index in the face's T(f). It doesn't know the mesh, so
 *    two trees over different faces can stand side by side.
 *  - Every inner node has two halves of its entries, split along the axis on
 *    which their middles spread furthest. So the depth is that of a balanced
 *    tree however the triangles lie, and narrow bands in one place don't fall
 *    together as they do in a cell of the grid.
 *  - Boxes are doubles, and compared as they are given. Every coordinate type
 *    converts to double exactly (float, and Lattice within its 2^30), so a box
 *    made with to_double3 needs no rounding outwards at any distance from the
 *    origin.
 *  - The middle of a box is the sum of two halves, which can't overflow.
 *  - The tree is the same on every compiler: entries with the same middle are
 *    ordered by face and triangle, and a leaf's entries are sorted. */

#include <cstdint>
#include <utility>
#include <vector>

#include "ubertopo/topo/face_grid.h"

namespace ubertopo::topo {

class TriangleTree {
public:
  using Box = FaceGrid::Box;
  struct Entry {
    Box box;
    uint32_t face = NONE;
    uint32_t tri = NONE;
  };

  void reserve(size_t triangles)
  {
    entries_.reserve(triangles);
  }
  /** Adds triangle @p tri of face @p face, once each. A box that isn't finite
   * is left out, as the grid leaves out its face. */
  void add(const Box &b, uint32_t face, uint32_t tri);
  /** Makes the tree of what was added: O(n log n). */
  void build();

  size_t size() const
  {
    return entries_.size();
  }

  /** fn(face, tri) for every triangle whose box meets @p b, but for those of
   * face @p except (NONE: all). Each is reported once, in an order that depends
   * only on what was added. Returns how many triangles were in the leaves that
   * @p b meets. */
  template <typename F> uint64_t query(const Box &b, uint32_t except, F &&fn) const
  {
    if (nodes_.empty()) {
      return 0;
    }
    uint64_t looked_at = 0;
    uint32_t stack[kMaxDepth]; /* one node a level waits here */
    int waiting = 0;
    stack[waiting++] = 0;
    while (waiting) {
      const uint32_t i = stack[--waiting];
      const Node &n = nodes_[i];
      if ((n.only_face == except && except != NONE) || !b.overlaps(n.box)) {
        continue;
      }
      if (n.count == 0) {
        stack[waiting++] = n.at;
        stack[waiting++] = i + 1;
        continue;
      }
      for (uint32_t j = n.at; j < n.at + n.count; j++) {
        const Entry &x = entries_[j];
        if (x.face != except && b.overlaps(x.box)) {
          fn(x.face, x.tri);
        }
      }
      looked_at += n.count;
    }
    return looked_at;
  }

  /** fn(entry, entry) for every two triangles whose boxes meet, once each, in an order that depends only on what was
   * added. For all triangles of a mesh this is faster than a query for each. */
  template <typename F> void pairs(F &&fn) const
  {
    std::vector<std::pair<uint32_t, uint32_t>> waiting; /* two nodes to compare, or one with itself */
    if (!nodes_.empty()) {
      waiting.push_back({0, 0});
    }
    while (!waiting.empty()) {
      const auto [i, j] = waiting.back();
      waiting.pop_back();
      const Node &a = nodes_[i], &b = nodes_[j];
      if (!a.box.overlaps(b.box)) {
        continue;
      }
      if (a.count && b.count) {
        for (uint32_t p = a.at; p < a.at + a.count; p++) {
          for (uint32_t q = i == j ? p + 1 : b.at; q < b.at + b.count; q++) {
            if (entries_[p].box.overlaps(entries_[q].box)) {
              fn(entries_[p], entries_[q]);
            }
          }
        }
      }
      else if (i == j) {
        waiting.push_back({i + 1, a.at});
        waiting.push_back({a.at, a.at});
        waiting.push_back({i + 1, i + 1});
      }
      else {
        /* Only one is split. The other comes first then, so it is split next, unless it is a leaf. */
        const auto [split, other] = a.count == 0 ? std::pair(i, j) : std::pair(j, i);
        waiting.push_back({other, nodes_[split].at});
        waiting.push_back({other, split + 1});
      }
    }
  }

private:
  static constexpr uint32_t kLeaf = 4;
  static constexpr int kMaxDepth = 40; /* halving 2^32 entries, and room */

  struct Node {
    Box box;
    uint32_t at = 0;           /* a leaf's first entry; else the second child (the first is the next node) */
    uint32_t count = 0;        /* a leaf's entries; 0: an inner node */
    uint32_t only_face = NONE; /* the face, if all entries are of one */
  };

  std::vector<Entry> entries_;
  std::vector<Node> nodes_;

  void split(uint32_t from, uint32_t to);
};

} // namespace ubertopo::topo
