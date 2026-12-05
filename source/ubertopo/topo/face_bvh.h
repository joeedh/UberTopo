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
 * Where T(f) comes from: a current TessCache (tess_cache.h); in an editor,
 * the editor's EditTess (plan 2026-12-02-uv-generation W1c). FaceBvh makes
 * no T(f) of its own; build(k) without a cache builds a private one.
 *
 * Staleness: the tree keeps the version stamp of every column T(f) reads
 * (tess_stamps, face_tess.h), and is current while all are equal
 * (current()). Not their maximum: undoing a barrier puts old columns back,
 * and a maximum could come back to an old value over other geometry. The
 * geometry store needs no stamp, as an entry that a live edge refers to
 * can't change. pos and .e.vs are whole columns, so moving or adding any
 * vertex makes the tree stale. Region rebuilds don't.
 *
 * Updates (plan 2026-11-26-bvh-stage-b W11a): update() takes the face rows
 * whose cache entries may have changed and rebuilds only the treelets they
 * touch; the caller keeps an OwnerMap (face -> treelets) alongside. The
 * caller must name every face whose entry changed since the tree last read
 * the cache (TessCache::changed_since gives them): update() retakes the
 * stamps, so a face left out stays as it was in a tree that says it is
 * current. Copies share their arrays, and any number of threads may query
 * one. current() reads version stamps, which are computed lazily into
 * mutable fields: call it on one thread, once per batch.
 *
 * For coredcc (DEC-020's adapter rules) one FaceBvh is one tree: bounds()
 * is its box (empty: lo above hi), and an update says whether that box
 * changed (BvhUpdate::bounds_changed). */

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
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::topo {

/** How a coordinate is stored in a block: Lattice by its raw value. */
template <geom::CoordType C> using BlockScalar = std::conditional_t<std::is_same_v<C, geom::Lattice>, int32_t, C>;

/** How FaceBvh::update decides on a full build. */
struct BvhUpdateOptions {
  /** Every face may have changed (a `.g.skeleton_tol` write): build. */
  bool global = false;
  /** More changed faces than this fraction of the live ones (counted once
   * their blocks show which changed): build. There is no threshold on the
   * faces given (given_above, removed in W1c): their T(f) comes from the
   * cache, so their blocks cost little next to a build. */
  double full_above = 0.125;
};

/** What FaceBvh::update did. */
struct BvhUpdate {
  bool refused = false; /* never built, the map of another generation, or the cache not current */
  bool full = false;    /* a full build, which refilled the map */
  /** bounds() changed: coredcc refits this tree (W1c). */
  bool bounds_changed = false;
  spatial::TreeletUpdate treelets;
};

template <geom::CoordType C> class FaceBvh {
public:
  using Scalar = BlockScalar<C>;
  using Block = spatial::Block<Scalar>;

  using Layout = spatial::Treelets<Block>;

  /** Builds over every live face of @p k from @p tess, in treelets of at
   * most @p treelet_blocks blocks. @p tess should be current
   * (TessCache::current); if it isn't, a private cache is built. In
   * parallel; the result doesn't depend on the number of threads. */
  void build(const Complex<C> &k, const TessCache<C> &tess, uint32_t treelet_blocks = Layout::kDefaultBlocks);
  /** The same, and fills @p map (face rows -> treelets) for update(). */
  void build(const Complex<C> &k, const TessCache<C> &tess, uint32_t treelet_blocks, spatial::OwnerMap &map);
  /** Without a cache: builds a private one first (tests, same_as_fresh). */
  void build(const Complex<C> &k, uint32_t treelet_blocks = Layout::kDefaultBlocks);
  void build(const Complex<C> &k, uint32_t treelet_blocks, spatial::OwnerMap &map);
  /** Rebuilds the blocks of the face rows @p faces (any order, repeats
   * allowed; rows without an entry in @p tess lose their blocks) from
   * @p tess, and only the treelets they touch (spatial::Treelets::update),
   * then retakes the stamps. A full build instead, which refills @p map,
   * when @p opt says so. Refused if the tree was never built, @p map is of
   * another generation or @p tess isn't current. */
  BvhUpdate update(const Complex<C> &k, const TessCache<C> &tess, std::span<const uint32_t> faces,
                   spatial::OwnerMap &map, const BvhUpdateOptions &opt = {});
  /** The treelets' quality has degraded since the last full build
   * (spatial::Treelets::degraded); the caller decides whether to build. */
  bool degraded() const
  {
    return tl_.degraded();
  }

  /** True if @p k's columns are those the tree was built from. */
  bool current(const Complex<C> &k) const
  {
    return built_ && stamps_ == tess_stamps(k);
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
  /** The same box in block units (to_double; raw values for Lattice), empty
   * (lo above hi) if there are no blocks: what coredcc reads as this tree's
   * bounds. */
  const spatial::Box &bounds() const
  {
    return tl_.bounds();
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

  /* ---- from blocks: for a test oracle that makes T(f) its own way ---- */

  /** Appends face @p f's blocks, from its corners @p pts and T(f) @p tris
   * (corner indices), to @p out: the triangles paired greedily in their
   * order, each with the first later unpaired one across one of its edges.
   * Without T(f) (@p ok false), one bad block: the box of @p pts. */
  static void append_blocks(uint32_t f, std::span<const geom::Point<C>> pts, std::span<const geom::Triangle> tris,
                            bool ok, litestl::util::Vector<Block> &out);
  /** Builds over @p blocks (every live face's, in face order), @p bad of
   * them bad faces, and takes @p k's stamps: what build() does once it has
   * the blocks. */
  void build_from_blocks(const Complex<C> &k, std::span<const Block> blocks, uint32_t bad, uint32_t treelet_blocks);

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
  TessStamps stamps_{};
  bool built_ = false;
};

extern template class FaceBvh<double>;
extern template class FaceBvh<float>;
extern template class FaceBvh<geom::Lattice>;

} // namespace ubertopo::topo
