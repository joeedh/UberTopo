#pragma once

/* Windings of points about sets of face sides (plan 2026-11-24-bvh W4a, W4b,
 * §4.2, §4.7; DEC-020): is a point inside a shell, or in a region. Nesting
 * and the container checks use it.
 *
 * The set is summed over T(f) (face_tess.h) with exact crossings that have no
 * degenerate cases (geom/segment_tri.h), so one segment decides.
 *  - What it guarantees, if the sides form closed surfaces: the winding is
 *    exact. Boundary means that the point lies on one of the faces.
 *  - A planar face without T(f) (its loops cross or touch; validate(Global)
 *    reports it) is added as the fan of its loops, a signed chain with the
 *    same boundary. Windings off it are still right, but Boundary can then
 *    mean a point beside the face. Nothing else here is a fan, and no
 *    triangles are given out.
 *
 * add() the sides, then finish(). After that the object holds only points, is
 * immutable, and may be read from several threads. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "litestl/util/vector.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/geom/segment_tri.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::topo {

enum class WindingStatus : uint8_t {
  Ok,
  Boundary,   /* the point lies on a face */
  OutOfRange, /* the point or the faces, scaled, leave the range of vol3_ext */
};

struct WindingResult {
  WindingStatus status = WindingStatus::OutOfRange;
  int winding = 0;
};

template <geom::CoordType C> class SideWinding {
public:
  using Point = geom::Point<C>;

  /** Adds face side @p side (2 f + s), oriented away from the side's region:
   * a region's or an outer shell's winding is 1 inside and 0 outside. A
   * projected face without T(f) adds nothing. Only reads @p sk once it is
   * warm; @p tess is scratch. */
  void add(const Complex<C> &k, uint32_t side, Skeleton<C> &sk, FaceTess<C> &tess)
  {
    tess.build(k, FaceRef(side / 2), sk);
    add(k, side, tess);
  }
  /** The same, with the face's FaceTess after build(), whatever that returned. */
  void add(const Complex<C> &k, uint32_t side, const FaceTess<C> &tess)
  {
    const FaceRef f(side / 2);
    if (!tess.triangles().empty()) {
      for (const geom::Triangle &t : tess.triangles()) {
        add_triangle(side, tess.corner(t, 0), tess.corner(t, 1), tess.corner(t, 2));
      }
      return;
    }
    if (k.face_proj_axis(f) >= 0) {
      return;
    }
    add_loops(side, tess.points().view());
  }
  /** Fans of each loop's corners, without the triangles degenerate on every
   * axis: a planar face without T(f). */
  void add_loops(uint32_t side, const geom::PolyView<C> &v)
  {
    for (uint32_t l = 0; l < v.loop_count(); l++) {
      const auto lp = v.loop(l);
      for (size_t i = 1; i + 1 < lp.size(); i++) {
        bool degenerate = true;
        for (int axis = 0; axis < 3; axis++) {
          degenerate = degenerate && geom::orient2d_proj<C>(lp[0], lp[i], lp[i + 1], axis) == 0;
        }
        if (!degenerate) {
          add_triangle(side, lp[0], lp[i], lp[i + 1]);
        }
      }
    }
  }
  /** The same, from the face's TessCache entry (plan 2026-12-02-uv-generation
   * W1c): its triangles, or without them its loops, as add() reads a
   * FaceTess. */
  void add(const Complex<C> &k, uint32_t side, const TessFace<C> &e)
  {
    if (!e.tris.empty()) {
      for (const geom::Triangle &t : e.tris) {
        add_triangle(side, e.pts[t[0]], e.pts[t[1]], e.pts[t[2]]);
      }
      return;
    }
    if (k.face_proj_axis(FaceRef(side / 2)) >= 0) {
      return;
    }
    add_loops(side, e.view());
  }
  /** add() for one triangle of T(f), in front winding: for a caller that has a
   * copy and needs only a part of the face (see crossings()). */
  void add_triangle(uint32_t side, const Point &a, const Point &b, const Point &c)
  {
    const bool front = (side & 1u) != 0; /* front winding for back sides */
    pts_.append(a);
    pts_.append(front ? b : c);
    pts_.append(front ? c : b);
  }

  /** Empties the set, for another one; keeps the memory. */
  void clear()
  {
    pts_.clear();
  }
  /** Makes the boxes; no add() after it, except after clear(). */
  void finish()
  {
    const size_t n = triangle_count();
    for (int i = 0; i < 3; i++) {
      lo_[i].resize(n);
      hi_[i].resize(n);
    }
    for (size_t t = 0; t < n; t++) {
      for (int i = 0; i < 3; i++) {
        const double a = geom::CoordTraits<C>::to_double(pts_[3 * t][i]);
        const double b = geom::CoordTraits<C>::to_double(pts_[3 * t + 1][i]);
        const double c = geom::CoordTraits<C>::to_double(pts_[3 * t + 2][i]);
        lo_[i][t] = float(std::min({a, b, c}));
        hi_[i][t] = float(std::max({a, b, c}));
      }
    }
    for (size_t j = 0; j < size_t(pts_.size()); j++) {
      for (int i = 0; i < 3; i++) {
        if (j == 0 || geom::CoordTraits<C>::compare(pts_[j], min_, i) < 0) {
          min_[i] = pts_[j][i];
        }
        if (j == 0 || geom::CoordTraits<C>::compare(pts_[j], max_, i) > 0) {
          max_[i] = pts_[j][i];
        }
      }
    }
  }

  size_t triangle_count() const
  {
    return size_t(pts_.size()) / 3;
  }

  /** The winding about @p p, which is given times 2^@p scale_log2 (a point of
   * face_interior_points: 2). */
  WindingResult winding(const Point &p, int scale_log2 = 0) const
  {
    WindingResult r;
    Point lo = min_, hi = max_;
    if (!geom::CoordTraits<C>::ext_ok(p) || !geom::detail::scale_pow2<C>(lo, scale_log2) ||
        !geom::detail::scale_pow2<C>(hi, scale_log2))
    {
      return r;
    }
    for (int i = 0; i < 3; i++) {
      if (geom::CoordTraits<C>::compare(p, lo, i) < 0 || geom::CoordTraits<C>::compare(p, hi, i) > 0) {
        r.status = WindingStatus::Ok;
        return r; /* beside the whole set */
      }
    }
    Point q;
    if (!geom::exit_point<C>(p, lo, hi, q)) {
      return r;
    }
    return crossings(p, q, scale_log2);
  }

  /** The crossings of segment (p, q) with the triangles (Boundary: p is on
   * one), both points times 2^@p scale_log2. For a q outside everything the
   * sides enclose, it is p's winding about every set of sides that has the
   * same triangles along the segment. */
  WindingResult crossings(const Point &p, const Point &q, int scale_log2 = 0) const
  {
    WindingResult r;
    if (!geom::CoordTraits<C>::ext_ok(p) || !geom::CoordTraits<C>::ext_ok(q)) {
      return r;
    }
    /* the segment's box, in the faces' own scale */
    float slo[3], shi[3];
    for (int i = 0; i < 3; i++) {
      const double a = std::ldexp(geom::CoordTraits<C>::to_double(p[i]), -scale_log2);
      const double b = std::ldexp(geom::CoordTraits<C>::to_double(q[i]), -scale_log2);
      slo[i] = float(std::min(a, b));
      shi[i] = float(std::max(a, b));
    }
    constexpr size_t kBlock = 256; /* a multiple of 8 */
    const size_t n = triangle_count();
    uint8_t hit[kBlock] = {};
    for (size_t base = 0; base < n; base += kBlock) {
      const size_t m = std::min(kBlock, n - base);
      const float *lx = lo_[0].data() + base, *ly = lo_[1].data() + base, *lz = lo_[2].data() + base;
      const float *hx = hi_[0].data() + base, *hy = hi_[1].data() + base, *hz = hi_[2].data() + base;
      for (size_t j = 0; j < m; j++) {
        hit[j] = uint8_t((lx[j] <= shi[0]) & (hx[j] >= slo[0]) & (ly[j] <= shi[1]) & (hy[j] >= slo[1]) &
                         (lz[j] <= shi[2]) & (hz[j] >= slo[2]));
      }
      for (size_t w = 0; w < m; w += 8) {
        uint64_t any;
        std::memcpy(&any, hit + w, 8);
        if (!any) {
          continue;
        }
        for (size_t j = w; j < std::min(w + 8, m); j++) {
          if (!hit[j]) {
            continue;
          }
          Point t[3];
          for (int c = 0; c < 3; c++) {
            t[c] = pts_[3 * (base + j) + size_t(c)];
            if (!geom::detail::scale_pow2<C>(t[c], scale_log2)) {
              return r;
            }
          }
          const geom::SegTri x = geom::segment_tri<C>(p, q, t[0], t[1], t[2]);
          if (x.kind == geom::SegTriKind::Boundary) {
            r.status = WindingStatus::Boundary;
            r.winding = 0;
            return r;
          }
          r.winding += x.sign;
        }
      }
    }
    r.status = WindingStatus::Ok;
    return r;
  }

private:
  litestl::util::Vector<Point> pts_; /* three per triangle */
  /* the triangles' boxes. Rounding is monotone, so boxes that meet still meet
   * once their bounds and the segment's are rounded to the nearest float */
  litestl::util::Vector<float> lo_[3], hi_[3];
  Point min_, max_; /* the whole set's box */
};

} // namespace ubertopo::topo
