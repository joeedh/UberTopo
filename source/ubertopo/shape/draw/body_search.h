#pragma once

/* Finds the triangles of one body that are near something, for picking (docs/plans/2026-12-24-generated-output.md,
 * section 5).
 *
 * - It has the triangles of the faces that a PlacedMesh draws, and no others.
 * - Everything is in the body's own space, in steps of 2^-13 m, so it is exact, and every placement of the body can use
 *   the same one.
 * - It holds the points itself. The body can go. */

#include "ubertopo/shape/body/body.h"
#include "ubertopo/topo/face_bvh.h"

namespace ubertopo::shape {

class BodySearch {
public:
  using Tree = topo::FaceBvh<geom::Lattice>;

  void build(const Body &body);
  /** Around the triangles. Empty (lo above hi) if there are none. */
  const spatial::Box &bounds() const
  {
    return tree_.bounds();
  }
  /** Calls @p fn(uint32_t row, const double3 (&corners)[3]) for the triangles in the boxes that @p meets(const
   * spatial::Box &) accepts, which may be too many. `row` is the face's row in the body. The corners go round as they
   * do in the body, also where the face is drawn the other way round (TurnedFaces). Equal bodies yield the triangles in
   * the same order, which differs from row order. */
  template <typename Meets, typename Fn> void for_each_triangle(Meets &&meets, Fn &&fn) const
  {
    using litestl::math::double3;
    tree_.treelets().traverse([&](const spatial::Node &n, int child) { return meets(n.box(child)); },
                              [&](const Tree::Block *blocks, uint32_t count) {
                                for (const Tree::Block *b = blocks; b < blocks + count; b++) {
                                  const auto at = [&](int i) { return double3(b->x[i], b->y[i], b->z[i]); };
                                  const double3 first[3] = {at(0), at(1), at(2)};
                                  fn(b->face, first);
                                  if (b->count == 2) {
                                    const double3 second[3] = {at(2), at(1), at(3)};
                                    fn(b->face, second);
                                  }
                                }
                              });
  }
  int64_t bytes() const
  {
    return int64_t(sizeof(*this)) + int64_t(tree_.bytes());
  }

private:
  Tree tree_;
};

} // namespace ubertopo::shape
