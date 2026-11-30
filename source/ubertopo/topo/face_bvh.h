#pragma once

/* FaceBvh: the box tree over the faces of a complex (plan 2026-11-24-bvh W5,
 * §4.3, §4.4, §4.10; DEC-020).
 *
 * What it holds: T(f) (face_tess.h) of every live face, in blocks of one or
 * two triangles (spatial/block.h), under a 4-wide tree (spatial/tree.h) cut
 * into treelets of at most a given number of blocks, under a top tree
 * (spatial/treelets.h; plan 2026-11-26-bvh-stage-b W10). A face without T(f)
 * is one bad block, its box. Blocks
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
 * Updates (plan 2026-11-26-bvh-stage-b W11a): update() takes the face rows
 * that may have changed and rebuilds only the treelets they touch; the caller
 * keeps an OwnerMap (face -> treelets) alongside. The caller must name every
 * face whose T(f) may have changed: update() retakes the stamps, so a face
 * left out stays as it was in a tree that says it is current. Copies share their arrays, and any number of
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
#include "ubertopo/spatial/treelets.h"
#include "ubertopo/topo/complex.h"

namespace ubertopo::topo {

/** How a coordinate is stored in a block: Lattice by its raw value. */
template <geom::CoordType C> using BlockScalar = std::conditional_t<std::is_same_v<C, geom::Lattice>, int32_t, C>;

/** The version stamps of the columns a FaceBvh reads, in a fixed order. */
using BvhStamps = std::array<uint64_t, 15>;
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
          k.faces.template get<".f.surface">().version(), /* T(f)'s interior points (plan P4c §5.4) */
          k.global.template get<".g.skeleton_tol">().version()};
}

/** How FaceBvh::update decides on a full build. */
struct BvhUpdateOptions {
  /** Every face may have changed (a `.g.skeleton_tol` write): build. */
  bool global = false;
  /** More changed faces than this fraction of the live ones (counted once
   * T(f) shows which changed): build. */
  double full_above = 0.125;
  /** More faces given than this fraction of the live ones: build at once,
   * before making their T(f), which would cost as much as the build. */
  double given_above = 0.5;
};

/** What FaceBvh::update did. */
struct BvhUpdate {
  bool refused = false; /* never built, or the map is of another generation */
  bool full = false;    /* a full build, which refilled the map */
  spatial::TreeletUpdate treelets;
};

template <geom::CoordType C> class FaceBvh {
public:
  using Scalar = BlockScalar<C>;
  using Block = spatial::Block<Scalar>;

  using Layout = spatial::Treelets<Block>;

  /** Builds over every live face of @p k (in parallel; the result doesn't
   * depend on the number of threads), in treelets of at most
   * @p treelet_blocks blocks. */
  void build(const Complex<C> &k, uint32_t treelet_blocks = Layout::kDefaultBlocks);
  /** The same, and fills @p map (face rows -> treelets) for update(). */
  void build(const Complex<C> &k, uint32_t treelet_blocks, spatial::OwnerMap &map);
  /** Rebuilds the blocks of the face rows @p faces (any order, repeats
   * allowed; rows dead or beyond the faces' capacity lose their blocks) and
   * only the treelets they touch (spatial::Treelets::update), then retakes
   * the stamps. A full build instead, which refills @p map, when @p opt says
   * so. The changed faces' edges are flattened on this thread, then T(f) is
   * built in parallel; the result doesn't depend on the band count. Refused
   * if the tree was never built or @p map is of another generation. */
  BvhUpdate update(const Complex<C> &k, std::span<const uint32_t> faces, spatial::OwnerMap &map,
                   const BvhUpdateOptions &opt = {});
  /** The treelets' quality has degraded since the last full build
   * (spatial::Treelets::degraded); the caller decides whether to build. */
  bool degraded() const
  {
    return tl_.degraded();
  }

  /** True if @p k's columns are those the tree was built from. */
  bool current(const Complex<C> &k) const
  {
    return built_ && stamps_ == bvh_stamps(k);
  }
  /** The treelets, their blocks and the top tree, for traversals. */
  const Layout &treelets() const
  {
    return tl_;
  }
  bool empty() const
  {
    return tl_.empty();
  }
  uint32_t block_count() const
  {
    return tl_.block_count();
  }
  uint32_t treelet_blocks() const
  {
    return treelet_blocks_;
  }
  /** fn(const Block &) for every block. */
  template <typename Fn> void for_each_block(Fn &&fn) const
  {
    tl_.for_each_block(fn);
  }
  /** The exact box of every block's points, as coordinates (empty tree:
   * zeros). */
  geom::Point<C> lo() const
  {
    return point_of(tl_.bounds().lo);
  }
  geom::Point<C> hi() const
  {
    return point_of(tl_.bounds().hi);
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
  /** Bytes of the treelets, their table and the top tree. */
  size_t bytes() const
  {
    return tl_.bytes();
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

  Layout tl_;
  uint32_t bad_ = 0, treelet_blocks_ = Layout::kDefaultBlocks;
  BvhStamps stamps_{};
  bool built_ = false;
};

extern template class FaceBvh<double>;
extern template class FaceBvh<float>;
extern template class FaceBvh<geom::Lattice>;

} // namespace ubertopo::topo
