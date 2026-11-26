#pragma once

/* Queries through a FaceBvh (plan 2026-11-24-bvh W6, §4.5, §4.6; DEC-020;
 * docs/design/spatial-queries.md).
 *
 * FaceQuery is made once per batch, on one thread: it compares the tree's
 * stamps with the complex (current() writes mutable fields) and reads
 * whether regions are dirty. After that its queries are const and any number
 * of threads may run them, as long as nobody writes the complex.
 *
 *  - crossings(p, q, fn): every crossing of the segment with T(f) of a face,
 *    exact and without degenerate cases (geom/segment_tri.h), so one segment
 *    decides. Unordered. Reads nothing of the complex.
 *  - locate(p): the region holding p, from the sums of the crossings of one
 *    segment from p out of the tree's box. It reads the faces' regions and
 *    the regions' persistent IDs.
 *
 * What they don't do: guess. A segment meeting the box of a face without
 * T(f) gives Incomplete; a stale tree gives Stale. On a complex whose faces
 * intersect, sums can still telescope by accident: validation finds those. */

#include <algorithm>
#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/geom/segment_tri.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/face_bvh.h"

namespace ubertopo::topo {

enum class QueryStatus : uint8_t {
  Ok,
  Incomplete, /* the segment meets the box of a face without T(f) */
  Stale,      /* the tree isn't current (FaceBvh::current) */
  OutOfRange, /* a point leaves the range of vol3_ext */
};

/** A crossing, or a contact at p (x.kind == Boundary). */
struct Crossing {
  FaceRef face;
  uint32_t tri = 0; /* in T(f) */
  geom::SegTri x;
};

enum class LocateStatus : uint8_t {
  InRegion,     /* region, region_id */
  OnBoundary,   /* touching: every face p lies on, by persistent ID */
  Inconsistent, /* the sums don't telescope: the complex is invalid */
  Incomplete,   /* the segment meets the box of a face without T(f) */
  RegionsDirty, /* Complex::regions_dirty */
  Stale,        /* the tree isn't current */
  OutOfRange,   /* p, or a point beyond the tree's box, leaves the range */
};

struct Located {
  LocateStatus status = LocateStatus::Stale;
  /** Renumbered by every region rebuild; region_id isn't. */
  RegionRef region;
  ident::PersistentId region_id;
  litestl::util::Vector<FaceRef, 2> touching;
};

const char *locate_status_name(LocateStatus s);

template <geom::CoordType C> class FaceQuery {
public:
  using Point = geom::Point<C>;
  using Block = typename FaceBvh<C>::Block;

  /** On the calling thread: compares stamps and reads regions_dirty. */
  FaceQuery(const Complex<C> &k, const FaceBvh<C> &bvh)
      : k_(k), bvh_(bvh), stale_(!bvh.current(k)), dirty_(k.regions_dirty)
  {
  }
  bool stale() const
  {
    return stale_;
  }

  /** fn(const Crossing &) for each crossing of segment (p, q) and each face
   * triangle that p lies on, in no particular order. Incomplete stops at the
   * first face without T(f) whose box the segment meets, after reporting
   * some crossings. */
  template <typename Fn> QueryStatus crossings(const Point &p, const Point &q, Fn &&fn) const
  {
    using T = geom::CoordTraits<C>;
    if (stale_) {
      return QueryStatus::Stale;
    }
    if (!T::ext_ok(p) || !T::ext_ok(q)) {
      return QueryStatus::OutOfRange;
    }
    const double pd[3] = {T::to_double(p[0]), T::to_double(p[1]), T::to_double(p[2])};
    const double qd[3] = {T::to_double(q[0]), T::to_double(q[1]), T::to_double(q[2])};
    const spatial::SegmentTest st(pd, qd);
    /* leaves first, then their blocks in address order (plan §4.5) */
    litestl::util::Vector<uint64_t, 64> leaves;
    bvh_.tree().for_each_leaf(st, [&](uint32_t first, uint32_t count) {
      leaves.append(uint64_t(first) << 32 | count);
    });
    std::sort(leaves.begin(), leaves.end());
    const Block *blocks = bvh_.blocks().data();
    constexpr int kAhead = 2;
    for (int i = 0; i < kAhead && i < leaves.size(); i++) {
      spatial::prefetch(blocks + (leaves[i] >> 32));
    }
    for (int i = 0; i < leaves.size(); i++) {
      if (i + kAhead < leaves.size()) {
        spatial::prefetch(blocks + (leaves[i + kAhead] >> 32));
      }
      const uint32_t first = uint32_t(leaves[i] >> 32), count = uint32_t(leaves[i]);
      for (uint32_t pos = first; pos < first + count; pos++) {
        const Block &b = blocks[pos];
        const spatial::Box bx = b.box();
        if (!st.meets(bx.lo, bx.hi)) {
          continue;
        }
        if (b.bad()) {
          return QueryStatus::Incomplete;
        }
        Point c[4];
        for (int j = 0; j < b.count + 2; j++) {
          c[j] = FaceBvh<C>::point(b, j);
        }
        for (int t = 0; t < b.count; t++) {
          const geom::SegTri x = t == 0 ? geom::segment_tri<C>(p, q, c[0], c[1], c[2]) :
                                          geom::segment_tri<C>(p, q, c[2], c[1], c[3]);
          if (x.kind != geom::SegTriKind::Miss) {
            fn(Crossing{FaceRef(b.face), b.tri[t], x});
          }
        }
      }
    }
    return QueryStatus::Ok;
  }

  /** The region holding @p p. */
  Located locate(const Point &p) const;

private:
  const Complex<C> &k_;
  const FaceBvh<C> &bvh_;
  bool stale_, dirty_;
};

/** One query: FaceQuery(k, bvh).locate(p). */
template <geom::CoordType C> Located locate(const Complex<C> &k, const FaceBvh<C> &bvh, const geom::Point<C> &p)
{
  return FaceQuery<C>(k, bvh).locate(p);
}

extern template class FaceQuery<double>;
extern template class FaceQuery<float>;
extern template class FaceQuery<geom::Lattice>;

} // namespace ubertopo::topo
