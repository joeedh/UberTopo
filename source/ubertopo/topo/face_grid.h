#pragma once

/* A persistent uniform grid over face boxes and wires (plan P3b W5, §3.5,
 * C6, C7, C13), so a filtered validation finds the faces near an edit
 * without visiting every face.
 *
 *  - Cells are cubes in levels: those of level l have side cell() * 2^l, and
 *    cell (i, j, k) covers [i, i + 1) sides on each axis. cell() is a power of
 *    two, the smallest one at least the median face-box extent when the grid
 *    was built, and stays fixed until the next build().
 *  - A face spanning at most kLargeCells cells of level 0 is entered there by
 *    its box. A larger one is entered by the boxes of its T(f) triangles, so
 *    a contact test or a ray touches only the nearby triangles, each at the
 *    finest level where its box spans at most kLargeCells cells. So memory
 *    doesn't depend on how large a face is (plan 2026-12-23-face-grid-levels).
 *    The record keeps only the boxes: the triangles are read by index from
 *    the TessCache the grid was built from (plan 2026-12-02-uv-generation
 *    W1c), which keeps no second copy.
 *  - A wire is entered along its segments, piece by piece, at the finest
 *    level that cuts none of them into more than kLargeCells pieces.
 *  - A query reports entries as far away as a cell of their level, so the
 *    caller tests their boxes.
 *  - A face or wire with a coordinate that isn't finite is left out.
 *  - Boxes are padded by a tiny fraction of a cell before they are entered or
 *    queried, so exact contacts at cell boundaries are never lost to the
 *    rounding of coordinates to doubles.
 *
 * The grid is coordinate-independent; build() and update_*() read a
 * Complex<C> and a current TessCache<C> (face boxes and T(f) come from its
 * entries; no T(f) is made here) and are instantiated in face_grid.cc. The
 * editor decides which rows to update (editor_grid.h) and passes its
 * EditTess. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "litestl/util/map.h"
#include "litestl/util/vector.h"
#include "ubertopo/geom/coord.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::topo {

class FaceGrid {
public:
  static constexpr uint32_t kLargeCells = 64;

  enum class Kind : uint8_t { Face, FaceTri, Wire };
  struct Entry {
    uint32_t elem = NONE; /* face or edge index */
    uint32_t tri = NONE;  /* FaceTri: the index of the triangle in the face's T(f) */
    Kind kind = Kind::Face;
    bool operator==(const Entry &o) const = default;
  };
  struct Box {
    double lo[3], hi[3];
    bool overlaps(const Box &o) const
    {
      for (int i = 0; i < 3; i++) {
        if (lo[i] > o.hi[i] || o.lo[i] > hi[i]) {
          return false;
        }
      }
      return true;
    }
  };
  struct CellKey {
    int64_t x = 0, y = 0, z = 0;
    bool operator==(const CellKey &o) const = default;
    uint64_t computeHash() const
    {
      return uint64_t(x) * 0x9E3779B97F4A7C15ull ^ uint64_t(y) * 0xC2B2AE3D27D4EB4Full ^
             uint64_t(z) * 0x165667B19E3779F9ull;
    }
  };
  struct LevelCell {
    CellKey key;
    uint32_t level = 0;
    bool operator==(const LevelCell &o) const = default;
  };
  struct Rec {
    Box box{};
    litestl::util::Vector<LevelCell, 8> cells; /* sorted, unique */
    /* large faces: the boxes of T(f)'s triangles, by triangle index in the
     * cache's entry (TessCache::triangles); empty for other faces */
    litestl::util::Vector<Box, 4> tri_boxes;
    /* the face has a point that isn't a vertex (a curved edge's flattening
     * point or an interior point), or the wire a curved edge; plan P4b §12 */
    bool curved = false;
  };

  bool valid() const
  {
    return valid_;
  }
  void invalidate()
  {
    valid_ = false;
    levels_ = decltype(levels_)();
    faces_ = decltype(faces_)();
    wires_ = decltype(wires_)();
    bounds_set_ = false;
  }
  double cell() const
  {
    return cell_;
  }

  /** The cell size that build() would choose now: O(faces). @p tess must be current. */
  template <geom::CoordType C> static double choose_cell(const Complex<C> &k, const TessCache<C> &tess);
  /** Builds from scratch: O(faces + wires). @p tess must be current. */
  template <geom::CoordType C> void build(const Complex<C> &k, const TessCache<C> &tess);
  /** Without a cache: builds a private one first (tests). */
  template <geom::CoordType C> void build(const Complex<C> &k);
  /** Re-reads face @p f from @p tess (current for f): drops its entries,
   * then enters it again if live. */
  template <geom::CoordType C> void update_face(const Complex<C> &k, const TessCache<C> &tess, uint32_t f);
  /** Re-reads edge @p e: entered only while it is a live wire. */
  template <geom::CoordType C> void update_wire(const Complex<C> &k, uint32_t e);

  /** fn(const Entry &) for every entry in a cell overlapping @p b (an entry
   * in several such cells is reported once per cell). */
  template <typename F> void query(const Box &b, F &&fn) const
  {
    for (uint32_t l = 0; l < uint32_t(levels_.size()); l++) {
      query_level(l, b, fn);
    }
  }
  /** fn(const Entry &) for the entries of the cells along segment (p, q)
   * (conservative: whole cells around each piece). The segment is clipped to
   * the grid's bounds first, so the cost doesn't depend on how far outside
   * them it starts or ends. Each occupied level is walked in pieces of its
   * cell; one with fewer occupied cells than pieces is gone through by cell.
   * Returns the number of pieces and cells visited. */
  template <typename F> uint64_t query_segment(const double p[3], const double q[3], F &&fn) const
  {
    if (!bounds_set_) {
      return 0;
    }
    const double e = segment_error(p, q);
    double a[3], b[3];
    if (!clip_to_bounds(p, q, e, a, b)) {
      return 0;
    }
    uint64_t pieces = 0;
    for (uint32_t l = 0; l < uint32_t(levels_.size()); l++) {
      if (levels_[l].size() == 0) {
        continue;
      }
      if (max_extent(a, b) / level_cell(l) > double(levels_[l].size())) {
        pieces += uint64_t(levels_[l].size());
        for (const auto &pr : levels_[l]) {
          if (segment_meets_cell(a, b, e, l, pr.key)) {
            for (const Entry &x : pr.value) {
              fn(x);
            }
          }
        }
        continue;
      }
      segment_boxes(a, b, level_cell(l), [&](Box piece) {
        for (int i = 0; i < 3; i++) {
          piece.lo[i] -= e;
          piece.hi[i] += e;
        }
        pieces++;
        query_level(l, piece, fn);
      });
    }
    return pieces;
  }

  const Rec *face_rec(uint32_t f) const
  {
    return faces_.lookup_ptr(f);
  }
  const Rec *wire_rec(uint32_t e) const
  {
    return wires_.lookup_ptr(e);
  }
  uint32_t wire_count() const
  {
    return uint32_t(wires_.size());
  }
  /** fn(e, rec) for every wire, in no particular order. */
  template <typename F> void for_each_wire(F &&fn) const
  {
    for (const auto &pr : wires_) {
      fn(pr.key, pr.value);
    }
  }
  /** A box containing everything ever entered since the last build. */
  const Box &bounds() const
  {
    return bounds_;
  }

  /** Same entries as @p o (tests: a grid kept by dirty rows must equal one
   * rebuilt from scratch with the same cell size). */
  bool same_as(const FaceGrid &o) const;
  /** Rebuilds with a fixed cell size (tests). */
  template <geom::CoordType C> void build_with_cell(const Complex<C> &k, const TessCache<C> &tess, double cell);
  template <geom::CoordType C> void build_with_cell(const Complex<C> &k, double cell);

private:
  double cell_ = 1.0;
  bool valid_ = false;
  Box bounds_{{0, 0, 0}, {0, 0, 0}};
  bool bounds_set_ = false;
  using Cells = litestl::util::Map<CellKey, litestl::util::Vector<Entry, 4>>;
  std::vector<Cells> levels_; /* by level */
  litestl::util::Map<uint32_t, Rec> faces_, wires_;

  double pad() const
  {
    return cell_ * 1e-7;
  }
  double level_cell(uint32_t l) const
  {
    return std::ldexp(cell_, int(l));
  }
  /* cell indices are kept within +-2^62 */
  static constexpr double kMaxIndex = 4611686018427387904.0;
  /** The first and last cell on each axis of level @p l that @p b meets,
   * clamped to the indices a cell can have. Returns whether none was. */
  bool cell_range(uint32_t l, const Box &b, int64_t lo[3], int64_t hi[3]) const
  {
    const double d = pad(), c = level_cell(l);
    bool fits = true;
    const auto index = [&](double x) {
      const double i = std::floor(x / c);
      if (i > -kMaxIndex && i < kMaxIndex) {
        return int64_t(i);
      }
      fits = false;
      return int64_t(i > 0 ? kMaxIndex : -kMaxIndex);
    };
    for (int i = 0; i < 3; i++) {
      lo[i] = index(b.lo[i] - d);
      hi[i] = index(b.hi[i] + d);
    }
    return fits;
  }
  /** Finite, with finite extents: some level holds it. */
  static bool finite(const Box &b)
  {
    for (int i = 0; i < 3; i++) {
      if (!std::isfinite(b.lo[i]) || !std::isfinite(b.hi[i]) || !std::isfinite(b.hi[i] - b.lo[i])) {
        return false;
      }
    }
    return true;
  }
  template <typename F> void for_cells(uint32_t l, const Box &b, F &&fn) const
  {
    int64_t lo[3], hi[3];
    cell_range(l, b, lo, hi);
    for (int64_t x = lo[0]; x <= hi[0]; x++) {
      for (int64_t y = lo[1]; y <= hi[1]; y++) {
        for (int64_t z = lo[2]; z <= hi[2]; z++) {
          fn(CellKey{x, y, z});
        }
      }
    }
  }
  /** The cells of a range, in double, as the product can pass 2^64. */
  static double range_size(const int64_t lo[3], const int64_t hi[3])
  {
    double n = 1;
    for (int i = 0; i < 3; i++) {
      n *= double(hi[i]) - double(lo[i]) + 1;
    }
    return n;
  }
  /** The finest level at which @p b (finite) meets at most kLargeCells cells. */
  uint32_t level_of(const Box &b) const
  {
    int64_t lo[3], hi[3];
    uint32_t l = 0;
    while (!cell_range(l, b, lo, hi) || range_size(lo, hi) > kLargeCells) {
      l++;
    }
    return l;
  }
  /** The cells of level @p l that @p b meets: looked up one by one, or, if
   * there are more of them than occupied cells, found among those. */
  template <typename F> void query_level(uint32_t l, const Box &b, F &&fn) const
  {
    const Cells &cells = levels_[l];
    if (cells.size() == 0) {
      return;
    }
    int64_t lo[3], hi[3];
    cell_range(l, b, lo, hi);
    if (range_size(lo, hi) <= double(cells.size())) {
      for_cells(l, b, [&](const CellKey &key) {
        if (const auto *v = cells.lookup_ptr(key)) {
          for (const Entry &x : *v) {
            fn(x);
          }
        }
      });
      return;
    }
    for (const auto &pr : cells) {
      const CellKey &c = pr.key;
      if (c.x >= lo[0] && c.x <= hi[0] && c.y >= lo[1] && c.y <= hi[1] && c.z >= lo[2] && c.z <= hi[2]) {
        for (const Entry &x : pr.value) {
          fn(x);
        }
      }
    }
  }
  /** A bound on how far the points computed by clip_to_bounds and
   * segment_boxes are from segment (p, q). They err by fewer than 32 ulps
   * (2^-53) of the largest coordinate involved. */
  double segment_error(const double p[3], const double q[3]) const
  {
    double m = 0;
    for (int i = 0; i < 3; i++) {
      m = std::max({m, std::abs(p[i]), std::abs(q[i]), std::abs(bounds_.lo[i]), std::abs(bounds_.hi[i])});
    }
    return std::ldexp(m, -48);
  }
  /** The part (a, b) of segment (p, q) in the bounds, widened by the padding
   * of the entries and by the rounding error @p e; false if it is empty. */
  bool clip_to_bounds(const double p[3], const double q[3], double e, double a[3], double b[3]) const
  {
    double t0, t1;
    if (!clip(p, q, bounds_, pad() + e, t0, t1)) {
      return false;
    }
    for (int i = 0; i < 3; i++) {
      a[i] = t0 == 0 ? p[i] : p[i] + (q[i] - p[i]) * t0;
      b[i] = t1 == 1 ? q[i] : p[i] + (q[i] - p[i]) * t1;
    }
    return true;
  }
  /** Does segment (p, q) meet the cell, widened like clip_to_bounds? */
  bool segment_meets_cell(const double p[3], const double q[3], double e, uint32_t l, const CellKey &key) const
  {
    const double c = level_cell(l);
    const Box b{{double(key.x) * c, double(key.y) * c, double(key.z) * c},
                {(double(key.x) + 1) * c, (double(key.y) + 1) * c, (double(key.z) + 1) * c}};
    double m = 0;
    for (int i = 0; i < 3; i++) {
      m = std::max({m, std::abs(b.lo[i]), std::abs(b.hi[i])});
    }
    double t0, t1;
    return clip(p, q, b, pad() + std::max(e, std::ldexp(m, -48)), t0, t1);
  }
  /** The parameters [t0, t1] of the part of segment (p, q) in @p box widened
   * by @p w; false if it is empty. */
  static bool clip(const double p[3], const double q[3], const Box &box, double w, double &t0, double &t1)
  {
    t0 = 0;
    t1 = 1;
    for (int i = 0; i < 3; i++) {
      const double lo = box.lo[i] - w, hi = box.hi[i] + w, d = q[i] - p[i];
      if (d == 0) {
        if (p[i] < lo || p[i] > hi) {
          return false;
        }
        continue;
      }
      const double ta = (lo - p[i]) / d, tb = (hi - p[i]) / d;
      t0 = std::max(t0, std::min(ta, tb));
      t1 = std::min(t1, std::max(ta, tb));
    }
    return t0 <= t1;
  }
  static double max_extent(const double p[3], const double q[3])
  {
    return std::max({std::abs(q[0] - p[0]), std::abs(q[1] - p[1]), std::abs(q[2] - p[2])});
  }
  /** Pieces of segment (p, q) no longer than @p cell, as boxes: as many as its
   * length in cells. */
  template <typename F> void segment_boxes(const double p[3], const double q[3], double cell, F &&fn) const
  {
    const double len = max_extent(p, q);
    const uint64_t n = std::max<uint64_t>(1, uint64_t(std::ceil(len / cell)));
    for (uint64_t s = 0; s < n; s++) {
      const double t0 = double(s) / double(n), t1 = double(s + 1) / double(n);
      Box b;
      for (int i = 0; i < 3; i++) {
        const double a = p[i] + (q[i] - p[i]) * t0, c = s + 1 == n ? q[i] : p[i] + (q[i] - p[i]) * t1;
        b.lo[i] = std::min(a, c);
        b.hi[i] = std::max(a, c);
      }
      fn(b);
    }
  }
  void grow_bounds(const Box &b);
  void add_entry(const LevelCell &at, const Entry &x);
  void drop(litestl::util::Map<uint32_t, Rec> &recs, uint32_t elem, bool face);
};

} // namespace ubertopo::topo
