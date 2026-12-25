#pragma once

/* Where overlap() starts its balls (plan 2026-12-24-overlap, "Method", 2 and 3): points just under the surface of one
 * solid that lie inside the other. Only overlap.cc includes this. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/query/overlap.h"

namespace ubertopo::topo::overlap_detail {

using litestl::math::double3;

struct Candidate {
  double3 at;
  double size = 0; /* how wide its stretch is */
};

inline double length(const double3 &v)
{
  return std::sqrt(v.dot(v));
}

/** The unit normal of @p t, out of its solid; false if it has no area. */
inline bool unit_normal(const PlacedSolid::Tri &t, double3 &n)
{
  n = (t.p[1] - t.p[0]).cross(t.p[2] - t.p[0]);
  const double l = length(n);
  if (!(l > 0)) {
    return false;
  }
  n = n * (1 / l);
  return true;
}

/** One triangle moved inward by delta and cut by the other solid. Gives a few candidates for each connected region of
 * the cut that lies inside. Keeps its memory between triangles. */
class Section {
public:
  /** Gives up once work() is over @p limit. */
  explicit Section(uint64_t limit) : limit_(limit)
  {
  }
  /** What the sections cost so far, in the unit of OverlapOptions::max_work. */
  uint64_t work() const
  {
    return work_;
  }
  bool gave_up() const
  {
    return work_ > limit_;
  }

  /** Appends the candidates of @p t: @p near are the triangles of @p o whose boxes meet that of t grown by
   * @p delta. */
  void run(const PlacedSolid::Tri &t, const PlacedSolid &o, std::span<const uint32_t> near, double delta,
           litestl::util::Vector<Candidate> &out)
  {
    double3 n;
    if (!unit_normal(t, n)) {
      return;
    }
    /* a frame in the moved plane, along the longest edge */
    int e = 0;
    double longest = 0;
    for (int i = 0; i < 3; i++) {
      const double l = length(t.p[(i + 1) % 3] - t.p[i]);
      if (l > longest) {
        longest = l;
        e = i;
      }
    }
    const double3 u = (t.p[(e + 1) % 3] - t.p[e]) * (1 / longest), v = n.cross(u);
    const double3 base = t.p[e] - n * delta;
    double tx[3], ty[3];
    ys_.clear();
    for (int i = 0; i < 3; i++) {
      const double3 d = t.p[i] - t.p[e];
      tx[i] = d.dot(u);
      ty[i] = d.dot(v);
      ys_.append(ty[i]);
    }
    const double y0 = std::min({ty[0], ty[1], ty[2]}), y1 = std::max({ty[0], ty[1], ty[2]});
    segs_.clear();
    work_ += near.size() / 4 + 1;
    for (const uint32_t i : near) {
      cut(o.tris[int(i)], t.p[e], n, u, v, delta);
    }
    for (const Seg &s : segs_) {
      event(s.y0, y0, y1);
      event(s.y1, y0, y1);
      for (int i = 0; i < 3; i++) {
        const int j = (i + 1) % 3;
        const double ex = tx[j] - tx[i], ey = ty[j] - ty[i], sx = s.x1 - s.x0, sy = s.y1 - s.y0;
        const double det = ex * sy - ey * sx;
        if (det != 0) {
          const double a = ((s.x0 - tx[i]) * sy - (s.y0 - ty[i]) * sx) / det;
          event(ty[i] + a * ey, y0, y1);
        }
      }
    }
    std::sort(ys_.begin(), ys_.end());
    std::sort(segs_.begin(), segs_.end(),
              [](const Seg &a, const Seg &b) { return std::min(a.y0, a.y1) < std::min(b.y0, b.y1); });
    active_.clear();
    found_.clear();
    up_.clear();
    before_.clear();
    size_t next = 0;
    for (size_t i = 0; i + 1 < size_t(ys_.size()) && !gave_up(); i++) {
      const double h = ys_[i + 1] - ys_[i], y = ys_[i] + h / 2;
      if (!(h > longest * 0x1p-46)) {
        continue;
      }
      /* the triangle's own stretch of this line */
      double lo = INFINITY, hi = -INFINITY;
      for (int a = 0; a < 3; a++) {
        const int b = (a + 1) % 3;
        if ((ty[a] < y) != (ty[b] < y)) {
          const double x = tx[a] + (y - ty[a]) / (ty[b] - ty[a]) * (tx[b] - tx[a]);
          lo = std::min(lo, x);
          hi = std::max(hi, x);
        }
      }
      while (next < size_t(segs_.size()) && std::min(segs_[next].y0, segs_[next].y1) < y) {
        active_.append(uint32_t(next++));
      }
      crossings_.clear();
      work_ += kStrip + size_t(active_.size()) / 8;
      int kept = 0;
      for (const uint32_t a : active_) {
        const Seg &s = segs_[a];
        if (std::max(s.y0, s.y1) <= y) {
          continue;
        }
        active_[kept++] = a;
        const double x = s.x0 + (y - s.y0) / (s.y1 - s.y0) * (s.x1 - s.x0);
        if (x > lo && x < hi) {
          /* inside is left of the segment: going right over one that goes up leaves the solid */
          crossings_.append({x, s.y1 > s.y0 ? -1 : 1});
        }
      }
      active_.resize(kept);
      if (hi > lo) {
        strip(o, base, u, v, lo, hi, y, h);
      }
    }
    pick(out);
  }

private:
  struct Seg {
    double x0, y0, x1, y1; /* the other solid is on its left */
  };
  /** A stretch inside the other solid, in its strip. */
  struct Stretch {
    double lo, hi;
    uint32_t region;
  };
  struct Found {
    Candidate c;
    uint32_t region;
  };
  /** At most this many candidates a region. */
  static constexpr size_t kStarts = 6;
  /** What a strip costs besides its crossings and stretches. */
  static constexpr uint64_t kStrip = 8;

  struct Crossing {
    double x;
    int step; /* of the winding, going right */
  };

  void event(double y, double y0, double y1)
  {
    if (y > y0 && y < y1) {
      ys_.append(y);
    }
  }

  /** The segment of triangle @p s in the plane through o0 - n delta. */
  void cut(const PlacedSolid::Tri &s, const double3 &o0, const double3 &n, const double3 &u, const double3 &v,
           double delta)
  {
    double3 q[3];
    double h[3];
    int above = 0;
    for (int i = 0; i < 3; i++) {
      q[i] = s.p[i] - o0;
      h[i] = q[i].dot(n) + delta;
      above += h[i] >= 0;
    }
    if (above == 0 || above == 3) {
      return;
    }
    Seg g{};
    for (int i = 0; i < 3; i++) {
      const int j = (i + 1) % 3;
      if ((h[i] >= 0) == (h[j] >= 0)) {
        continue;
      }
      /* from the corner below, so that the triangle on the edge's other side finds the same point */
      const int a = h[i] >= 0 ? j : i, b = h[i] >= 0 ? i : j;
      const double k = -h[a] / (h[b] - h[a]);
      const double3 x = q[a] + (q[b] - q[a]) * k;
      if (h[j] >= 0) {
        g.x1 = x.dot(u), g.y1 = x.dot(v); /* the edge that goes up */
      }
      else {
        g.x0 = x.dot(u), g.y0 = x.dot(v);
      }
    }
    if (g.y0 != g.y1) {
      segs_.append(g);
    }
  }

  /** The stretches of one strip, of height @p h about @p y. */
  void strip(const PlacedSolid &o, const double3 &base, const double3 &u, const double3 &v, double lo, double hi,
             double y, double h)
  {
    now_.clear();
    work_ += size_t(crossings_.size());
    std::sort(crossings_.begin(), crossings_.end(), [](const Crossing &a, const Crossing &b) { return a.x < b.x; });
    const int n = int(crossings_.size());
    const auto left = [&](int i) { return i == 0 ? lo : crossings_[i - 1].x; };
    const auto right = [&](int i) { return i == n ? hi : crossings_[i].x; };
    int widest = 0, at_widest = 0, w = 0;
    for (int i = 0; i <= n; i++) {
      if (right(i) - left(i) > right(widest) - left(widest)) {
        widest = i;
        at_widest = w;
      }
      w += i < n ? crossings_[i].step : 0;
    }
    const auto point = [&](double x) { return base + u * x + v * y; };
    bool boundary = false;
    const int known = o.winding(point((left(widest) + right(widest)) / 2), &boundary);
    w = known - at_widest;
    size_t below = 0; /* the first stretch below that doesn't end left of this one */
    for (int i = 0; i <= n; i++) {
      const double width = right(i) - left(i);
      if ((w > 0 || boundary) && width > 0) {
        Candidate c;
        c.at = point((left(i) + right(i)) / 2);
        c.size = std::min(width, h);
        /* one region with the stretches below that it shares a part of its width with */
        const uint32_t r = uint32_t(up_.size());
        up_.append(r);
        while (below < size_t(before_.size()) && before_[below].hi <= left(i)) {
          below++;
        }
        for (size_t b = below; b < size_t(before_.size()) && before_[b].lo < right(i); b++) {
          up_[region(before_[b].region)] = region(r);
        }
        now_.append({left(i), right(i), r});
        found_.append({c, r});
      }
      w += i < n ? crossings_[i].step : 0;
    }
    std::swap(before_, now_);
  }

  uint32_t region(uint32_t r)
  {
    while (up_[r] != r) {
      up_[r] = up_[up_[r]];
      r = up_[r];
    }
    return r;
  }

  /** The widest candidate of each region, and some others spread over it. */
  void pick(litestl::util::Vector<Candidate> &out)
  {
    for (Found &f : found_) {
      f.region = region(f.region);
    }
    std::stable_sort(found_.begin(), found_.end(), [](const Found &a, const Found &b) { return a.region < b.region; });
    const size_t n = size_t(found_.size());
    for (size_t i = 0, end = 0; i < n; i = end) {
      size_t widest = i;
      for (end = i; end < n && found_[end].region == found_[i].region; end++) {
        widest = found_[end].c.size > found_[widest].c.size ? end : widest;
      }
      out.append(found_[widest].c);
      const size_t others = std::min(end - i, kStarts) - 1;
      for (size_t k = 0; k < others; k++) {
        const size_t at = i + (2 * k + 1) * (end - i) / (2 * others);
        if (at != widest) {
          out.append(found_[at].c);
        }
      }
    }
  }

  uint64_t limit_, work_ = 0;
  litestl::util::Vector<Seg> segs_;
  litestl::util::Vector<double> ys_;
  litestl::util::Vector<uint32_t> active_;
  litestl::util::Vector<Crossing> crossings_;
  litestl::util::Vector<Stretch> before_, now_; /* of the strip below, and this one */
  litestl::util::Vector<Found> found_;
  litestl::util::Vector<uint32_t> up_; /* regions joined */
};

} // namespace ubertopo::topo::overlap_detail
