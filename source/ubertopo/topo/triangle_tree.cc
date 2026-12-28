/* The tree over triangles' boxes (triangle_tree.h). */

#include "ubertopo/topo/triangle_tree.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::topo {

namespace {

using Entry = TriangleTree::Entry;

double middle(const TriangleTree::Box &b, int axis)
{
  return b.lo[axis] / 2 + b.hi[axis] / 2;
}

bool by_name(const Entry &a, const Entry &b)
{
  return a.face != b.face ? a.face < b.face : a.tri < b.tri;
}

} // namespace

void TriangleTree::add(const Box &b, uint32_t face, uint32_t tri)
{
  for (int i = 0; i < 3; i++) {
    if (!std::isfinite(b.lo[i]) || !std::isfinite(b.hi[i])) {
      return;
    }
  }
  entries_.push_back({b, face, tri});
}

void TriangleTree::build()
{
  nodes_.clear();
  if (!entries_.empty()) {
    nodes_.reserve(entries_.size()); /* a leaf has two entries or more, but for a tree of one */
    split(0, uint32_t(entries_.size()));
  }
}

void TriangleTree::split(uint32_t from, uint32_t to)
{
  const size_t here = nodes_.size();
  Node n;
  n.box = entries_[from].box;
  n.only_face = entries_[from].face;
  double lo[3], hi[3]; /* of the entries' middles */
  for (int i = 0; i < 3; i++) {
    lo[i] = hi[i] = middle(n.box, i);
  }
  for (uint32_t j = from + 1; j < to; j++) {
    const Entry &x = entries_[j];
    if (x.face != n.only_face) {
      n.only_face = NONE;
    }
    for (int i = 0; i < 3; i++) {
      n.box.lo[i] = std::min(n.box.lo[i], x.box.lo[i]);
      n.box.hi[i] = std::max(n.box.hi[i], x.box.hi[i]);
      const double m = middle(x.box, i);
      lo[i] = std::min(lo[i], m);
      hi[i] = std::max(hi[i], m);
    }
  }
  if (to - from <= kLeaf) {
    std::sort(entries_.begin() + from, entries_.begin() + to, by_name);
    n.at = from;
    n.count = to - from;
    nodes_.push_back(n);
    return;
  }
  nodes_.push_back(n);
  int axis = 0;
  for (int i = 1; i < 3; i++) {
    if (hi[i] / 2 - lo[i] / 2 > hi[axis] / 2 - lo[axis] / 2) {
      axis = i;
    }
  }
  const uint32_t half = from + (to - from) / 2;
  std::nth_element(entries_.begin() + from, entries_.begin() + half, entries_.begin() + to,
                   [axis](const Entry &a, const Entry &b) {
                     const double p = middle(a.box, axis), q = middle(b.box, axis);
                     return p != q ? p < q : by_name(a, b);
                   });
  split(from, half);
  nodes_[here].at = uint32_t(nodes_.size());
  split(half, to);
}

} // namespace ubertopo::topo
