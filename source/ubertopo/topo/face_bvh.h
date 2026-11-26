#pragma once

/* FaceBvh: the box tree over the faces of a complex (plan 2026-11-24-bvh W5,
 * §4.3, §4.4, §4.10; DEC-020).
 *
 * What it holds: T(f) (face_tess.h) of every live face, in blocks of one or
 * two triangles (spatial/block.h), under a static 4-wide tree
 * (spatial/tree.h). A face without T(f) is one bad block, its box. Blocks
 * hold their points, so queries read nothing of the complex. No region or
 * other label is stored: region indices change with every rebuild, so a
 * query reads them from the complex when it reports.
 *
 * Staleness: the tree keeps the version stamp of every column it reads, and
 * is current while all are equal (current()). Not their maximum: undoing a
 * barrier puts old columns back, and a maximum could come back to an old
 * value over other geometry. The geometry store needs no stamp, as an entry
 * that a live edge refers to can't change. pos and .e.vs are whole columns,
 * so moving or adding any vertex makes the tree stale. Region rebuilds
 * don't.
 *
 * Built once and never changed. Copies share their arrays, and any number of
 * threads may query one. current() reads version stamps, which are computed
 * lazily into mutable fields: call it on one thread, once per batch. */

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <type_traits>

#include "litestl/util/rc_buffer.h"
#include "ubertopo/spatial/block.h"
#include "ubertopo/spatial/tree.h"
#include "ubertopo/topo/complex.h"

namespace ubertopo::topo {

/** How a coordinate is stored in a block: Lattice by its raw value. */
template <geom::CoordType C> using BlockScalar = std::conditional_t<std::is_same_v<C, geom::Lattice>, int32_t, C>;

/** The version stamps of the columns a FaceBvh reads, in a fixed order. */
using BvhStamps = std::array<uint64_t, 14>;
template <geom::CoordType C> BvhStamps bvh_stamps(const Complex<C> &k)
{
  const auto &e = k.edges;
  const auto &c = k.coedges;
  return {k.verts.template get<"pos">().version(),
          e.template get<".e.vs">().version(),
          e.template get<".e.curve">().version(),
          e.template get<".e.range">().version(),
          c.template get<".c.e">().version(),
          c.template get<".c.v">().version(),
          c.template get<".c.next">().version(),
          c.template get<".c.flags">().version(),
          k.loops.template get<".l.c">().version(),
          k.loops.template get<".l.next">().version(),
          k.faces.template get<".live">().version(),
          k.faces.template get<".f.l">().version(),
          k.faces.template get<".f.flags">().version(),
          k.global.template get<".g.skeleton_tol">().version()};
}

template <geom::CoordType C> class FaceBvh {
public:
  using Scalar = BlockScalar<C>;
  using Block = spatial::Block<Scalar>;

  /** Builds over every live face of @p k (in parallel; the result doesn't
   * depend on the number of threads). */
  void build(const Complex<C> &k);

  /** True if @p k's columns are those the tree was built from. */
  bool current(const Complex<C> &k) const
  {
    return built_ && stamps_ == bvh_stamps(k);
  }
  const spatial::BoxTree &tree() const
  {
    return tree_;
  }
  /** The blocks, at the tree's leaf positions. */
  std::span<const Block> blocks() const
  {
    return std::span<const Block>(reinterpret_cast<const Block *>(blocks_.data()), count_);
  }
  /** The box of every block's points, as coordinates (empty tree: zeros). */
  geom::Point<C> lo() const
  {
    return point_of(tree_.bounds().lo);
  }
  geom::Point<C> hi() const
  {
    return point_of(tree_.bounds().hi);
  }
  /** Faces without T(f), each a bad block. */
  uint32_t bad_faces() const
  {
    return bad_;
  }
  /** Point @p i of block @p b. */
  static geom::Point<C> point(const Block &b, int i)
  {
    if constexpr (std::is_same_v<C, geom::Lattice>) {
      return geom::Point<C>(geom::Lattice(b.x[i]), geom::Lattice(b.y[i]), geom::Lattice(b.z[i]));
    }
    else {
      return geom::Point<C>(b.x[i], b.y[i], b.z[i]);
    }
  }
  /** Bytes of nodes and blocks. */
  size_t bytes() const
  {
    return size_t(tree_.node_count()) * sizeof(spatial::Node) + size_t(count_) * sizeof(Block);
  }
  /** Same tree and blocks, byte for byte. */
  bool same_as(const FaceBvh &o) const;

private:
  /* the bounds are exact values of block points */
  static geom::Point<C> point_of(const double v[3])
  {
    geom::Point<C> p;
    for (int i = 0; i < 3; i++) {
      const double d = std::isfinite(v[i]) ? v[i] : 0;
      if constexpr (std::is_same_v<C, geom::Lattice>) {
        p[i] = geom::Lattice(int64_t(d));
      }
      else {
        p[i] = C(d);
      }
    }
    return p;
  }

  spatial::BoxTree tree_;
  litestl::util::RcBuffer<spatial::Aligned<Block, Block::kAlign>> blocks_;
  uint32_t count_ = 0, bad_ = 0;
  BvhStamps stamps_{};
  bool built_ = false;
};

extern template class FaceBvh<double>;
extern template class FaceBvh<float>;
extern template class FaceBvh<geom::Lattice>;

} // namespace ubertopo::topo
