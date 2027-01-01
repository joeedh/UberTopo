#pragma once

/* Queries through a FaceBvh (plan 2026-11-24-bvh W6, W7, §4.5, §4.6, §4.8;
 * DEC-020; docs/design/spatial-queries.md).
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
 *  - ordered_hits(p, q, ...): the crossings of the half-open segment [p, q) in
 *    order along it, each with the regions before and after it, which chain.
 *    hits, first_blocking, spans and any_blocking build on them, with an
 *    action per face side (Pass or Block).
 *  - any_within(p, eps): does a face come within eps of p (by cube).
 *  - offset_to_side(f, s, p, ...): a point on face f moved off it to side s,
 *    for segments that start or end on a face.
 *  - batches (§4.11): locate, any_blocking, first_blocking and spans over
 *    arrays, run over the band pool in the Morton order of the first points
 *    and written by input index, so the results are those of single queries.
 *
 * What they don't do: guess. A segment meeting the box of a face without
 * T(f) gives Incomplete; a stale tree gives Stale. On a complex whose faces
 * intersect, sums can still telescope by accident: validation finds those. */

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <functional>
#include <span>
#include <type_traits>

#include "litestl/math/vector.h"
#include "litestl/util/task.h"
#include "litestl/util/vector.h"
#include "ubertopo/geom/segment_tri.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/span.h"

namespace ubertopo::topo {

enum class QueryStatus : uint8_t {
  Ok,
  Incomplete, /* the segment meets the box of a face without T(f) */
  Stale,      /* the tree isn't current (FaceBvh::current) */
  OutOfRange, /* a point leaves the range of vol3_ext */
  Stopped,    /* fn returned false */
};

/** A crossing, or a contact at p (x.kind == Boundary). */
template <geom::CoordType C> struct Crossing {
  FaceRef face;
  uint32_t tri = 0; /* in T(f) */
  geom::SegTri x;
  geom::Point<C> corner[3]; /* the triangle, as T(f) orients it */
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

enum class NearStatus : uint8_t {
  Clear,      /* no face within eps */
  Near,       /* a triangle of T(f) within eps, or perhaps just beyond it */
  Incomplete, /* a face without T(f) may be within eps */
  Stale,      /* the tree isn't current */
  OutOfRange, /* p or eps isn't finite, or eps is negative */
};

const char *near_status_name(NearStatus s);

/** What a segment does at a face side it meets. Pass still changes the region
 * (apertures, virtual faces). */
enum class FaceAction : uint8_t { Pass, Block };

/** A crossing of the half-open segment [p, q), with its place along it. */
struct Hit {
  FaceRef face;
  ident::PersistentId face_id;
  /** The side the segment comes from: 1 if it goes to the front (side 0). */
  uint8_t side = 0;
  uint32_t tri = 0; /* in T(f) */
  /** Lies in (0, 1] and has a relative error below hit_t_rel. */
  double t = 0;
  /** p + t (q - p), in to_double units. */
  litestl::math::double3 pos;
  /** The triangle's unit normal, toward side 0 (rounded). */
  litestl::math::double3 normal;
  RegionRef before, after; /* .f.region[side], .f.region[1 - side] */
};

namespace query_detail {
/** The order ordered hits are sorted in before groups are fixed: t, then
 * (face ID, side, triangle). Distinct crossings of one segment always differ
 * in one of these, so the result doesn't depend on the order of the blocks
 * (plan 2026-11-26-bvh-stage-b W10a). Declared here for its test. */
bool hit_less(const Hit &a, const Hit &b);
} // namespace query_detail

/** t = v_p / (v_p - v_q) from two vol3_value_ext values of opposite sign:
 * two errors of vol3_value_rel, the sum and the quotient. */
inline constexpr double hit_t_rel = 2 * geom::vol3_value_rel + 0x1.0p-52;
/** Neighbours in t order closer than this times t form a group, whose order
 * may be wrong: two t's of one exact point differ by up to 2 hit_t_rel t. The
 * margin covers second-order terms and the rounding of the comparison. */
inline constexpr double hit_group_rel = 2 * hit_t_rel + 0x1.0p-50;

enum class SegmentStatus : uint8_t {
  Ok,
  Blocked,      /* stopped at the first Block hit */
  Inconsistent, /* the regions don't chain, at hit `index`: the complex is invalid */
  WrongStart,   /* the caller's start region isn't the segment's */
  NoStart,      /* no crossing decides the start, and p and q both lie on faces */
  Incomplete,   /* the segment meets the box of a face without T(f) */
  RegionsDirty,
  Stale,
  OutOfRange,
};

const char *segment_status_name(SegmentStatus s);

struct SegmentResult {
  SegmentStatus status = SegmentStatus::Stale;
  /** The region at p, toward q. */
  RegionRef start;
  /** Inconsistent: the hit whose region before breaks the chain, in t order.
   * Blocked: the blocking hit. */
  uint32_t index = 0;
};

struct FirstBlocking {
  SegmentResult result; /* Blocked, or Ok if nothing blocks */
  Hit hit;
  /** The regions the segment is in, from the start up to the hit, or up to q
   * if nothing blocks. */
  litestl::util::Vector<RegionRef, 8> regions;
};

enum class OffsetStatus : uint8_t {
  Ok,
  BadStart, /* p isn't at the face, or the corner is too narrow for the coordinates */
  Incomplete, /* the face has no T(f), or a query met a face without one */
  RegionsDirty,
  Stale,
  OutOfRange,
};

template <geom::CoordType C> class FaceQuery {
public:
  using Point = geom::Point<C>;
  using Block = typename FaceBvh<C>::Block;

  /** On the calling thread: compares stamps and reads regions_dirty. */
  FaceQuery(const Complex<C> &k, const FaceBvh<C> &bvh)
      : k_(k), bvh_(bvh), stale_(!bvh.current(k)), dirty_(k.regions_dirty)
  {
  }
  /** Not from a temporary tree: the query keeps a reference to it. */
  FaceQuery(const Complex<C> &k, FaceBvh<C> &&bvh) = delete;
  bool stale() const
  {
    return stale_;
  }
  const Complex<C> &complex() const
  {
    return k_;
  }

  /** fn(const Crossing<C> &) for each crossing of segment (p, q) and each face
   * triangle that p lies on, in no particular order. Incomplete if the segment
   * meets the box of a face without T(f); every other crossing is still
   * reported, so the status doesn't depend on the order of the blocks. If fn
   * returns bool, false stops at once with Stopped. */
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
    litestl::util::Vector<std::pair<const Block *, uint32_t>, 64> leaves;
    bvh_.treelets().for_each_leaf(st, [&](const Block *first, uint32_t count) { leaves.append({first, count}); });
    /* std::less: the leaves lie in different buffers, where < is unspecified */
    std::sort(leaves.begin(), leaves.end(),
              [](const auto &a, const auto &b) { return std::less<const Block *>()(a.first, b.first); });
    bool incomplete = false;
    constexpr int kAhead = 2;
    for (int i = 0; i < kAhead && i < leaves.size(); i++) {
      spatial::prefetch(leaves[i].first);
    }
    for (int i = 0; i < leaves.size(); i++) {
      if (i + kAhead < leaves.size()) {
        spatial::prefetch(leaves[i + kAhead].first);
      }
      const Block *first = leaves[i].first;
      for (const Block *bp = first; bp < first + leaves[i].second; bp++) {
        const Block &b = *bp;
        const spatial::Box bx = b.box();
        if (!st.meets(bx.lo, bx.hi)) {
          continue;
        }
        if (b.bad()) {
          incomplete = true;
          continue;
        }
        if (!visit_block(b, p, q, fn)) {
          return QueryStatus::Stopped;
        }
      }
    }
    return incomplete ? QueryStatus::Incomplete : QueryStatus::Ok;
  }

  /** The region holding @p p. */
  Located locate(const Point &p) const;

  /** Whether a face comes within @p eps of @p p: a triangle of T(f) meets the
   * closed cube of half-width @p eps about it (plan
   * 2026-12-20-occupancy-at-point, "Near a face"). Errs toward Near: each
   * separating-axis test needs a margin that bounds its rounding. A face
   * without T(f) whose box meets the cube gives Incomplete. */
  NearStatus any_within(const Point &p, double eps) const;

  /** The crossings of [p, q) in order along it (plan §4.8), into @p out:
   *  - by t, then (face ID, side, triangle). A group of neighbours whose order breaks
   *    the chain of regions is reordered into an Eulerian trail; none gives
   *    Inconsistent;
   *  - crossings at q itself (at_end) are left out, whichever way the face
   *    is turned;
   *  - the start is the region before the first crossing, from the first
   *    group's degrees; failing that, locate(p) or locate(q); failing that,
   *    NoStart. A @p start given by the caller must equal it (WrongStart);
   *  - p on a face is fine: no rule looks at the faces at p, and the segment
   *    leaves p toward q. offset_to_side moves such points off the face. */
  SegmentResult ordered_hits(const Point &p,
                             const Point &q,
                             RegionRef start,
                             litestl::util::Vector<Hit, 16> &out) const;

  /** fn(const Hit &) for each hit in order, up to and including the first one
   * that @p action (FaceRef, int side) -> FaceAction blocks: Blocked.
   * Near-first (§4.5): once a crossing blocks, the tree beyond it is
   * skipped, so the chain is checked, and Incomplete and Inconsistent are
   * reported, only up to the block. @p action may be called more than once
   * per face side, and from any thread a batch runs on. */
  template <typename Action, typename Fn>
  SegmentResult hits(const Point &p, const Point &q, RegionRef start, Action &&action, Fn &&fn) const
  {
    litestl::util::Vector<Hit, 16> hs;
    const auto call = [&](FaceRef f, int side) { return FaceAction(action(f, side)); }; /* an object, also for a function */
    using A = decltype(call);
    const Blocker bk{[](const void *a, FaceRef f, int side) { return (*static_cast<const A *>(a))(f, side); }, &call};
    const SegmentResult r = ordered_hits_until(p, q, start, &bk, hs);
    if (r.status == SegmentStatus::Ok || r.status == SegmentStatus::Blocked) {
      for (const Hit &h : hs) {
        fn(h);
      }
    }
    return r;
  }

  /** The first hit that @p action blocks, and the regions before it. */
  template <typename Action>
  FirstBlocking first_blocking(const Point &p, const Point &q, RegionRef start, Action &&action) const
  {
    FirstBlocking out;
    RegionRef last;
    out.result = hits(p, q, start, action, [&](const Hit &h) {
      out.hit = h;
      out.regions.append(h.before);
      last = h.after;
    });
    if (out.result.status == SegmentStatus::Ok) {
      out.regions.append(out.regions.size() ? last : out.result.start);
      out.hit = Hit();
    }
    else if (out.result.status != SegmentStatus::Blocked) {
      out.regions.clear();
    }
    return out;
  }

  /** The regions along [p, q), into @p out, up to the first hit that
   * @p action blocks (Blocked; the last span ends there). */
  template <typename Action>
  SegmentResult spans(const Point &p, const Point &q, RegionRef start, Action &&action, litestl::util::Vector<Span, 8> &out) const
  {
    out.clear();
    const auto &ids = k_.regions.template get<".id">();
    double t0 = 0;
    RegionRef cur;
    FaceRef entry;
    int8_t entry_side = -1;
    SegmentResult r = hits(p, q, start, action, [&](const Hit &h) {
      if (out.size() == 0) {
        cur = h.before;
      }
      out.append(Span{cur, ids[cur.i], t0, h.t, entry, entry_side});
      cur = h.after;
      t0 = h.t;
      entry = h.face;
      entry_side = int8_t(1 - h.side);
    });
    if (r.status == SegmentStatus::Ok) {
      if (out.size() == 0) {
        cur = r.start;
      }
      out.append(Span{cur, ids[cur.i], t0, 1.0, entry, entry_side});
    }
    else if (r.status != SegmentStatus::Blocked) {
      out.clear();
    }
    return r;
  }

  /** Whether @p action blocks a crossing of [p, q): early exit, unordered, no
   * regions (so dirty regions don't matter). Blocked if any crossing blocks;
   * else Incomplete if the segment meets a face without T(f); else Ok. Stale
   * or OutOfRange. */
  template <typename Action> SegmentStatus any_blocking(const Point &p, const Point &q, Action &&action) const
  {
    const QueryStatus st = crossings(p, q, [&](const Crossing<C> &c) {
      if (c.x.kind != geom::SegTriKind::Cross || c.x.at_end) {
        return true;
      }
      return action(c.face, c.x.sign > 0 ? 1 : 0) != FaceAction::Block;
    });
    switch (st) {
      case QueryStatus::Ok: return SegmentStatus::Ok;
      case QueryStatus::Stopped: return SegmentStatus::Blocked;
      case QueryStatus::Incomplete: return SegmentStatus::Incomplete;
      case QueryStatus::Stale: return SegmentStatus::Stale;
      case QueryStatus::OutOfRange: return SegmentStatus::OutOfRange;
    }
    return SegmentStatus::Stale;
  }

  /** @p p, on or near face @p f, moved off it to @p side (plan §4.8): along
   * the dominant axis of the normal of f's triangle nearest to p, by doubling
   * steps from the smallest, to the first point that is strictly on that side
   * of the triangle, is located in .f.region[side], and is within
   * @p max_distance (to_double units) of p. BadStart if there is none, or if
   * p is further than max_distance from f. p itself counts if it qualifies. */
  OffsetStatus offset_to_side(FaceRef f, int side, const Point &p, double max_distance, Point &out) const;

  /* Batches (§4.11): out[i] is the single query on input i. The arrays have
   * one size; an empty @p start means no starts given. @p action is called
   * from several threads at once. Call from the thread that made the
   * FaceQuery, or from a band. */
  /** locate(p[i]). */
  void locate(std::span<const Point> p, std::span<Located> out) const;
  /** any_blocking(p[i], q[i], action). */
  template <typename Action>
  void any_blocking(std::span<const Point> p, std::span<const Point> q, Action &&action, std::span<SegmentStatus> out) const
  {
    assert(q.size() == p.size() && out.size() == p.size());
    run_batch(p, [&](uint32_t i) { out[i] = any_blocking(p[i], q[i], action); });
  }
  /** first_blocking(p[i], q[i], start[i], action). */
  template <typename Action>
  void first_blocking(std::span<const Point> p,
                      std::span<const Point> q,
                      std::span<const RegionRef> start,
                      Action &&action,
                      std::span<FirstBlocking> out) const
  {
    assert(q.size() == p.size() && out.size() == p.size() && (start.empty() || start.size() == p.size()));
    run_batch(p, [&](uint32_t i) { out[i] = first_blocking(p[i], q[i], start.empty() ? RegionRef() : start[i], action); });
  }
  /** spans(p[i], q[i], start[i], action, out[i]), with its result in result[i]. */
  template <typename Action>
  void spans(std::span<const Point> p,
             std::span<const Point> q,
             std::span<const RegionRef> start,
             Action &&action,
             std::span<SegmentResult> result,
             std::span<litestl::util::Vector<Span, 8>> out) const
  {
    assert(q.size() == p.size() && result.size() == p.size() && out.size() == p.size() &&
           (start.empty() || start.size() == p.size()));
    run_batch(p, [&](uint32_t i) { result[i] = spans(p[i], q[i], start.empty() ? RegionRef() : start[i], action, out[i]); });
  }

  /** Queries a batch runs per chunk: enough that a band's neighbouring
   * queries share lines, few enough to balance the bands. */
  static constexpr int kBatchChunk = 32;
  /** The order a batch runs in: by the Morton code of @p p (21 bits per axis
   * over the tree's box, points outside it clamped), ties by index. */
  void batch_order(std::span<const Point> p, litestl::util::Vector<uint32_t> &order) const;

private:
  template <typename Fn> void run_batch(std::span<const Point> p, Fn &&fn) const
  {
    litestl::util::Vector<uint32_t> order;
    batch_order(p, order);
    litestl::task::parallel_for_chunks(litestl::util::IndexRange(0, int(order.size())), kBatchChunk,
                                       [&](int, litestl::util::IndexRange r) {
                                         for (const int k : r) {
                                           fn(order[k]);
                                         }
                                       });
  }

  /** A type-erased action, so that the hits code stays out of line. */
  struct Blocker {
    FaceAction (*fn)(const void *action, FaceRef f, int side);
    const void *action;
  };
  /** ordered_hits; with @p bk, near-first and up to the first block. */
  SegmentResult ordered_hits_until(const Point &p, const Point &q, RegionRef start, const Blocker *bk, litestl::util::Vector<Hit, 16> &out) const;

  /** fn(const Crossing<C> &) for the triangles of block @p b that segment
   * (p, q) meets; false if fn returned false. */
  template <typename Fn> bool visit_block(const Block &b, const Point &p, const Point &q, Fn &fn) const
  {
    Point c[4];
    for (int j = 0; j < b.count + 2; j++) {
      c[j] = FaceBvh<C>::point(b, j);
    }
    for (int t = 0; t < b.count; t++) {
      Crossing<C> x;
      if (t == 0) {
        x.corner[0] = c[0], x.corner[1] = c[1], x.corner[2] = c[2];
      }
      else {
        x.corner[0] = c[2], x.corner[1] = c[1], x.corner[2] = c[3];
      }
      x.x = geom::segment_tri<C>(p, q, x.corner[0], x.corner[1], x.corner[2]);
      if (x.x.kind == geom::SegTriKind::Miss) {
        continue;
      }
      x.face = FaceRef(b.face);
      x.tri = b.tri[t];
      if constexpr (std::is_same_v<std::invoke_result_t<Fn &, const Crossing<C> &>, bool>) {
        if (!fn(static_cast<const Crossing<C> &>(x))) {
          return false;
        }
      }
      else {
        fn(static_cast<const Crossing<C> &>(x));
      }
    }
    return true;
  }

  /** crossings, near-first: blocks the segment enters after @p cutoff are
   * skipped, and fn may lower it. A face without T(f) isn't an error here:
   * bad(t) gets the parameter at which the segment may first meet it. */
  template <typename Fn, typename Bad>
  QueryStatus crossings_near(const Point &p, const Point &q, const double &cutoff, Fn &&fn, Bad &&bad) const
  {
    using T = geom::CoordTraits<C>;
    if (!T::ext_ok(p) || !T::ext_ok(q)) {
      return QueryStatus::OutOfRange;
    }
    const double pd[3] = {T::to_double(p[0]), T::to_double(p[1]), T::to_double(p[2])};
    const double qd[3] = {T::to_double(q[0]), T::to_double(q[1]), T::to_double(q[2])};
    const spatial::SegmentTest st(pd, qd);
    /* leaves are tested kPending at a time, in near order, so that their
     * blocks' loads overlap; the cutoff then lags by at most that many */
    constexpr int kPending = 8;
    std::pair<const Block *, uint32_t> pending[kPending];
    int np = 0;
    const auto flush = [&] {
      for (int k = 0; k < np; k++) {
        for (const Block *bp = pending[k].first; bp < pending[k].first + pending[k].second; bp++) {
          const Block &b = *bp;
          const spatial::Box bx = b.box();
          double t;
          if (!st.meets_at(bx.lo, bx.hi, t) || t > cutoff) {
            continue;
          }
          if (b.bad()) {
            bad(t);
            continue;
          }
          visit_block(b, p, q, fn);
        }
      }
      np = 0;
    };
    bvh_.treelets().for_each_leaf_near(st, cutoff, [&](const Block *first, uint32_t count) {
      for (const Block *bp = first; bp < first + count; bp++) {
        spatial::prefetch(bp);
      }
      pending[np] = {first, count};
      if (++np == kPending) {
        flush();
      }
    });
    flush();
    return QueryStatus::Ok;
  }

  /** The start from the first group's degrees, else locate. */
  SegmentStatus find_start(const Point &p, const Point &q, const Hit *g, uint32_t n, bool no_hits, RegionRef &out, uint32_t &index) const;

  const Complex<C> &k_;
  const FaceBvh<C> &bvh_;
  bool stale_, dirty_;
};

/** One query: FaceQuery(k, bvh).locate(p). */
template <geom::CoordType C> Located locate(const Complex<C> &k, const FaceBvh<C> &bvh, const geom::Point<C> &p)
{
  return FaceQuery<C>(k, bvh).locate(p);
}

/* The members defined out of line are instantiated, member by member, in
 * locate.cc and hits.cc for double, float and Lattice. */

} // namespace ubertopo::topo
