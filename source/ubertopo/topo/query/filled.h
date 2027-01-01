#pragma once

/* Which regions of a complex count as solid for overlap (plan 2026-12-24-overlap, "What counts as solid").
 *
 *  - A region stated Solid is, one stated Empty isn't (topo/occupancy.h).
 *  - An unknown region is judged here, for this query only; nothing is stored. It gets a count: 0 outside, and one
 *    more across a face from its front to its back. Count 0 is a cavity, such as a room inside walls. Any other count
 *    is solid: 2 for a solid inside a solid, and an inside-out building has walls of -1 around rooms of 0.
 *  - Where faces disagree about a region, their areas decide. Regions are counted one at a time, always the one with
 *    the largest share of its surface towards regions already counted. So walls come before the room in them, and
 *    outvote a pane or a partition of one face.
 *  - 0 needs more than half of the region's surface, or no vote for another count. So layers that share faces stay
 *    solid: each is said to be 0 by one neighbour at most, unless both look into it.
 *  - A plug in a hole that shares the hole's faces can't be told from a room with a pane, and is taken as empty.
 *    `panes` counts such regions, and `doubtful` the solid ones that might be rooms.
 *  - A face with one region on both sides doesn't count. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

#include "litestl/util/vector.h"
#include "ubertopo/topo/query/shape.h"

namespace ubertopo::topo {

template <geom::CoordType C> struct FilledSolid {
  /** Status Empty: no region counts as solid. */
  Solid<C> solid;
  /** Unknown regions taken as cavities. */
  uint32_t cavities = 0;
  /** Those of them with a face towards the outside. */
  uint32_t panes = 0;
  /** Unknown regions taken as solid, though a quarter of their surface or more says that they are cavities. */
  uint32_t doubtful = 0;
  /** Faces with one region on both sides that isn't solid: they bound nothing. */
  uint32_t loose_faces = 0;
};

namespace filled_detail {

inline constexpr int32_t kUncounted = INT32_MIN;

/** The counts of every region (see the header comment), and what its surface says. */
template <geom::CoordType C> class Counts {
public:
  struct Votes {
    double all = 0, zero = 0; /* Total surface area, and the area that reports 0. */
    bool outside = false;     /* a face towards the outside */
  };

  Counts(const Complex<C> &k, const TessCache<C> &tess)
  {
    const uint32_t n = k.regions.capacity();
    count_.resize(n);
    std::fill(count_.begin(), count_.end(), kUncounted);
    for (uint32_t f = 0; f < k.faces.capacity(); f++) {
      if (!k.faces.live(f)) {
        continue;
      }
      const uint32_t front = k.region(FaceRef(f), 0).i, back = k.region(FaceRef(f), 1).i;
      if (front == back || front >= n || back >= n) {
        continue;
      }
      const double w = area(k, tess.face(f));
      links_.append({back, front, 1, w});
      links_.append({front, back, -1, w});
    }
    std::stable_sort(links_.begin(), links_.end(), [](const Link &a, const Link &b) { return a.region < b.region; });
    first_.resize(n + 1);
    size_t at = 0;
    for (uint32_t r = 0; r <= n; r++) {
      while (at < size_t(links_.size()) && links_[at].region < r) {
        at++;
      }
      first_[r] = at;
    }
    spread();
  }

  int32_t of(uint32_t r) const
  {
    return count_[r];
  }
  Votes votes(uint32_t r) const
  {
    Votes v;
    for (size_t i = first_[r]; i < first_[r + 1]; i++) {
      const Link &l = links_[i];
      v.all += l.weight;
      v.zero += count_[l.other] != kUncounted && count_[l.other] + l.step == 0 ? l.weight : 0;
      v.outside = v.outside || l.other == 0;
    }
    return v;
  }

private:
  struct Link {
    uint32_t region, other;
    int32_t step; /* the region's count less the other's */
    double weight;
  };
  struct Next {
    double share;
    uint32_t region;
  };

  /** The face's area; a little for a face without any, so that it still has a vote. */
  static double area(const Complex<C> &k, const TessFace<C> &t)
  {
    double sum = 0;
    for (const geom::Triangle &x : t.tris) {
      const litestl::math::double3 p = to_metres<C>(k, t.pts[x[0]]);
      const litestl::math::double3 c = (to_metres<C>(k, t.pts[x[1]]) - p).cross(to_metres<C>(k, t.pts[x[2]]) - p);
      sum += std::sqrt(c.dot(c)) / 2;
    }
    return sum > 0 && std::isfinite(sum) ? sum : 1e-30;
  }

  void spread()
  {
    const uint32_t n = uint32_t(count_.size());
    litestl::util::Vector<double> all, known;
    all.resize(n);
    known.resize(n);
    std::fill(known.begin(), known.end(), 0.0);
    for (uint32_t r = 0; r < n; r++) {
      all[r] = votes(r).all;
    }
    litestl::util::Vector<Next> heap;
    const auto later = [](const Next &a, const Next &b) {
      return a.share != b.share ? a.share < b.share : a.region > b.region;
    };
    const auto counted = [&](uint32_t r) {
      for (size_t i = first_[r]; i < first_[r + 1]; i++) {
        const uint32_t o = links_[i].other;
        if (count_[o] == kUncounted) {
          known[o] += links_[i].weight;
          heap.append({known[o] / all[o], o});
          std::push_heap(heap.begin(), heap.end(), later);
        }
      }
    };
    count_[0] = 0;
    counted(0);
    while (!heap.isEmpty()) {
      std::pop_heap(heap.begin(), heap.end(), later);
      const uint32_t r = heap[int(heap.size()) - 1].region;
      heap.resize(heap.size() - 1);
      if (count_[r] == kUncounted) {
        count_[r] = judge(r);
        counted(r);
      }
    }
  }

  int32_t judge(uint32_t r)
  {
    said_.clear();
    for (size_t i = first_[r]; i < first_[r + 1]; i++) {
      const Link &l = links_[i];
      if (count_[l.other] != kUncounted) {
        said_.append({count_[l.other] + l.step, l.weight});
      }
    }
    std::stable_sort(said_.begin(), said_.end(), [](const Said &a, const Said &b) { return a.count < b.count; });
    int32_t best = 0;
    double most = 0;
    for (size_t i = 0; i < size_t(said_.size());) {
      double sum = 0;
      const int32_t c = said_[i].count;
      for (; i < size_t(said_.size()) && said_[i].count == c; i++) {
        sum += said_[i].weight;
      }
      if (c != 0 && sum > most) {
        most = sum;
        best = c;
      }
    }
    const Votes v = votes(r);
    return v.zero > v.all * 0.5 * (1 + 1e-9) ? 0 : best;
  }

  struct Said {
    int32_t count;
    double weight;
  };
  litestl::util::Vector<Link> links_; /* by region */
  litestl::util::Vector<size_t> first_;
  litestl::util::Vector<int32_t> count_;
  litestl::util::Vector<Said> said_;
};

} // namespace filled_detail

/** The solid regions of @p k, whose regions must be clean (else status RegionsDirty). */
template <geom::CoordType C> FilledSolid<C> filled_solid(const Complex<C> &k, const TessCache<C> &tess)
{
  FilledSolid<C> out;
  out.solid.k = &k;
  out.solid.tess = &tess;
  if (k.regions_dirty) {
    out.solid.status = ShapeStatus::RegionsDirty;
    return out;
  }
  const filled_detail::Counts<C> counts(k, tess);
  for (uint32_t r = 1; r < k.regions.capacity(); r++) {
    if (!k.regions.live(r)) {
      continue;
    }
    const Occupancy o = occupancy(k, RegionRef(r));
    if (o == Occupancy::Unknown) {
      const auto v = counts.votes(r);
      if (counts.of(r) == 0) {
        out.cavities++;
        out.panes += v.outside;
        continue;
      }
      out.doubtful += v.zero >= v.all / 4 && v.zero > 0;
    }
    if (o != Occupancy::Empty) {
      out.solid.regions.append(r);
    }
  }
  const auto solid = [&](uint32_t r) {
    return std::binary_search(out.solid.regions.begin(), out.solid.regions.end(), r);
  };
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    if (k.faces.live(f)) {
      const uint32_t r = k.region(FaceRef(f), 0).i;
      out.loose_faces += r == k.region(FaceRef(f), 1).i && !solid(r);
    }
  }
  out.solid.status = out.solid.regions.isEmpty() ? ShapeStatus::Empty : ShapeStatus::Ok;
  return out;
}

} // namespace ubertopo::topo
