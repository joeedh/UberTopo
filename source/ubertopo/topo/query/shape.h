#pragma once

/* What the read-only queries measure (plan 2026-12-22-clearance-overlap-
 * thickness, "Inputs" and stage 0): surface sets, solids and placements.
 *
 *  - A surface set is a set of face sides of one complex, at most one side
 *    per face. Its geometry is the T(f) of those faces, from a current
 *    TessCache. Clearance takes any surface set, sheets included.
 *  - A solid is a set of regions of one complex, the closure of their union.
 *    Its boundary is every face side whose region is in the set while the
 *    other side's isn't; faces with both sides in the set (partitions,
 *    sheets inside) or neither are ignored. surface_of_solid gives it as a
 *    closed surface set: its sides wound away from the solid have winding 1
 *    inside it (side_winding.h). Region 0, the outside, is never in a set.
 *  - Refused (status): dirty regions, an empty set, no region stated Solid
 *    for solid_of_occupancy, a dead face or region, a face of the set
 *    without T(f) (Incomplete), and a cache that isn't current (Stale).
 *  - Each face of a set has a gap: how far T(f) can be from the intended
 *    surface (the plan's "Accuracy"), or unknown. In metres of the frame.
 *  - A placement maps a complex's tile-local positions, in metres, into a
 *    common frame by a 3x4 affine map. frame_placement adds the frame's
 *    origin first. Lattice positions are raw values times the quantum, which
 *    is exact.
 *
 * A set keeps pointers to its complex and cache: it is valid while they are
 * neither changed nor destroyed. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <type_traits>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/face_surface_gap.h"
#include "ubertopo/topo/occupancy.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::topo {

enum class ShapeStatus : uint8_t {
  Ok,
  RegionsDirty, /* a solid needs clean regions */
  Empty,        /* no face, or no region */
  NoSolid,      /* solid_of_occupancy: no region is stated Solid */
  Outside,      /* region 0 was named */
  DeadRegion,
  DeadFace,
  Incomplete, /* a face of the set has no T(f) */
  Stale,      /* the TessCache isn't current */
};

inline const char *shape_status_name(ShapeStatus s)
{
  switch (s) {
    case ShapeStatus::Ok: return "Ok";
    case ShapeStatus::RegionsDirty: return "RegionsDirty";
    case ShapeStatus::Empty: return "Empty";
    case ShapeStatus::NoSolid: return "NoSolid";
    case ShapeStatus::Outside: return "Outside";
    case ShapeStatus::DeadRegion: return "DeadRegion";
    case ShapeStatus::DeadFace: return "DeadFace";
    case ShapeStatus::Incomplete: return "Incomplete";
    case ShapeStatus::Stale: return "Stale";
  }
  return "?";
}

/* ---- placements ---- */

/** An affine map from x to y, stored as 3x4 rows whose last column holds the translation. */
struct Placement {
  double m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};

  litestl::math::double3 apply(const litestl::math::double3 &x) const
  {
    litestl::math::double3 y;
    for (int r = 0; r < 3; r++) {
      y[r] = m[r][0] * x[0] + m[r][1] * x[1] + m[r][2] * x[2] + m[r][3];
    }
    return y;
  }
  friend bool operator==(const Placement &a, const Placement &b)
  {
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 4; c++) {
        if (!(a.m[r][c] == b.m[r][c])) {
          return false;
        }
      }
    }
    return true;
  }
};

/** @p p after the frame's origin: tile-local metres into @p p's frame. The
 * translation is rounded once (about u |M origin|), and that rounding isn't
 * in place_eps: the returned placement is the one measured by, so a caller
 * that composes frames this way accepts a shift of that size. Nothing uses
 * it yet; ubertopo.complex.newObject puts the origin in the world matrix. */
inline Placement frame_placement(const geom::TileFrame &f, const Placement &p)
{
  Placement o = p;
  for (int r = 0; r < 3; r++) {
    o.m[r][3] = p.m[r][3] + (p.m[r][0] * f.origin[0] + p.m[r][1] * f.origin[1] + p.m[r][2] * f.origin[2]);
  }
  return o;
}

/** How a placement scales distances: |M v| / |v| lies in [lo, hi] for every
 * v. similarity is true if M's 3x3 part is a rotation, a mirror or both times
 * a uniform scale, to 2^-30 (the plan's thickness test): then distances in
 * the complex's own frame, scaled, are those in the common frame. */
struct PlacementScale {
  bool similarity = false;
  double lo = 0, hi = 0;
};

inline PlacementScale placement_scale(const Placement &p)
{
  constexpr double u = 0x1p-53;
  double g[3][3];
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      g[i][j] = p.m[0][i] * p.m[0][j] + p.m[1][i] * p.m[1][j] + p.m[2][i] * p.m[2][j];
    }
  }
  const double tr = g[0][0] + g[1][1] + g[2][2];
  const double s2 = tr / 3;
  double e = 0;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      e = std::max(e, std::fabs(g[i][j] - (i == j ? s2 : 0)));
    }
  }
  /* each entry of g is within 4u of the column norms' product, s2 within 4u tr */
  e = (e + 8 * u * tr) * (1 + 4 * u);
  PlacementScale out;
  if (!std::isfinite(tr) || !(s2 > 0)) {
    return out;
  }
  /* Gershgorin: the eigenvalues of M^T M are within 3e of s2 */
  out.similarity = e <= 0x1p-30 * s2;
  out.lo = s2 > 3 * e ? std::sqrt(s2 - 3 * e) * (1 - 4 * u) : 0;
  out.hi = std::sqrt(s2 + 3 * e) * (1 + 4 * u);
  return out;
}

/* ---- units ---- */

/** Metres per to_double unit: the quantum for Lattice, else 1. */
template <geom::CoordType C> double metres_per_unit(const ComplexBase &k)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return k.frame.quantum();
  }
  else {
    return 1;
  }
}

/** A position in tile-local metres (exact). */
template <geom::CoordType C> litestl::math::double3 to_metres(const ComplexBase &k, const geom::Point<C> &p)
{
  const double s = metres_per_unit<C>(k);
  const litestl::math::double3 d = geom::to_double3<C>(p);
  return litestl::math::double3(d[0] * s, d[1] * s, d[2] * s);
}

/* ---- surface gaps ---- */

/** How far T(f) of face @p f can be from the face's intended surface, in
 * metres (the plan's "Accuracy"); negative if there is no bound: a road or
 * slope surface, or a curved edge that didn't flatten. The largest .e.tol of
 * the face's edges counts on any face. */
template <geom::CoordType C> double face_gap(const Complex<C> &k, FaceRef f, const TessFace<C> &e, Skeleton<C> &sk)
{
  const auto &curve = k.edges.template get<".e.curve">();
  const auto &etol = k.edges.template get<".e.tol">();
  bool curved = false, known = true;
  double tol = 0;
  for (uint32_t i = 0; i < e.loop_end(); i++) {
    if (!e.is_vertex(i)) {
      continue;
    }
    const EdgeRef ed = k.edge_of(CoedgeRef(e.coedges[i]));
    tol = std::max(tol, etol[ed.i]);
    if (!curve[ed.i].none()) {
      curved = true;
      known = known && !sk.edge_failed(ed);
    }
  }
  if (!known) {
    return -1;
  }
  double gap = tol;
  if (curved) {
    /* skeleton_tol, and the rounding of the carrier's points to C */
    gap += sk.tolerance();
    if constexpr (std::is_same_v<C, geom::Lattice>) {
      gap += 0.8661; /* sqrt(3)/2 quantum */
    }
    else {
      double mag = 0;
      for (int i = 0; i < 3; i++) {
        mag = std::max({mag, std::fabs(geom::CoordTraits<C>::to_double(e.box_min[i])),
                        std::fabs(geom::CoordTraits<C>::to_double(e.box_max[i]))});
      }
      gap += 1.8 * mag * (std::is_same_v<C, float> ? 0x1p-24 : 0x1p-53);
    }
  }
  if (!k.faces.template get<".f.surface">()[f.i].none()) {
    const double g = face_surface_gap<C>(k, f, sk);
    if (g < 0) {
      return -1; /* not a heightfield: no bound yet */
    }
    gap += g;
  }
  return gap * (1 + 0x1p-50) * metres_per_unit<C>(k);
}

/* ---- sets ---- */

template <geom::CoordType C> struct SurfaceSet {
  const Complex<C> *k = nullptr;
  const TessCache<C> *tess = nullptr;
  ShapeStatus status = ShapeStatus::Empty;
  /** From a solid: the sides bound it, with winding 1 inside. */
  bool closed = false;
  /** Face sides 2 f + s, ascending, at most one per face. */
  litestl::util::Vector<uint32_t> sides;
  /** Per face row: 0 if not in the set, else its side + 1. */
  litestl::util::Vector<uint8_t> in;
  /** Per face row in the set: face_gap (negative: unknown). */
  litestl::util::Vector<double> gap;
  /** The largest known gap, and whether every gap is known. */
  double max_gap = 0;
  bool gaps_known = true;
  /** T(f) triangles over the set. */
  uint32_t triangles = 0;

  bool ok() const
  {
    return status == ShapeStatus::Ok;
  }
  bool has(uint32_t face) const
  {
    return face < uint32_t(in.size()) && in[face] != 0;
  }
};

template <geom::CoordType C> struct Solid {
  const Complex<C> *k = nullptr;
  const TessCache<C> *tess = nullptr;
  ShapeStatus status = ShapeStatus::Empty;
  /** Region indices, ascending. */
  litestl::util::Vector<uint32_t> regions;

  bool ok() const
  {
    return status == ShapeStatus::Ok;
  }
};

namespace shape_detail {

/** Fills the set from its sides: checks faces and T(f), the gaps. */
template <geom::CoordType C> void finish(SurfaceSet<C> &s)
{
  const Complex<C> &k = *s.k;
  if (!s.tess->current(k)) {
    s.status = ShapeStatus::Stale;
    return;
  }
  if (s.sides.isEmpty()) {
    s.status = ShapeStatus::Empty;
    return;
  }
  const uint32_t n = k.faces.capacity();
  s.in.resize(n);
  s.gap.resize(n);
  std::fill(s.in.begin(), s.in.end(), uint8_t(0));
  std::fill(s.gap.begin(), s.gap.end(), 0.0);
  Skeleton<C> sk(k);
  for (const uint32_t side : s.sides) {
    const uint32_t f = side / 2;
    if (!k.faces.live(f)) {
      s.status = ShapeStatus::DeadFace;
      return;
    }
    const TessFace<C> e = s.tess->face(f);
    if (e.status == TessFaceStatus::Unbuilt || e.status == TessFaceStatus::NoTess || e.tris.empty()) {
      s.status = ShapeStatus::Incomplete;
      return;
    }
    s.in[f] = uint8_t(side % 2 + 1);
    s.triangles += uint32_t(e.tris.size());
    const double g = face_gap<C>(k, FaceRef(f), e, sk);
    s.gap[f] = g;
    if (g < 0) {
      s.gaps_known = false;
    }
    else {
      s.max_gap = std::max(s.max_gap, g);
    }
  }
  s.status = ShapeStatus::Ok;
}

} // namespace shape_detail

/** The faces of @p sides (face sides 2 f + s; any order; for a face given
 * with both sides, the lower is kept). */
template <geom::CoordType C>
SurfaceSet<C> surface_of_faces(const Complex<C> &k, const TessCache<C> &tess, std::span<const uint32_t> sides)
{
  SurfaceSet<C> s;
  s.k = &k;
  s.tess = &tess;
  for (const uint32_t x : sides) {
    s.sides.append(x);
  }
  std::sort(s.sides.begin(), s.sides.end());
  /* one side per face */
  uint32_t w = 0;
  for (uint32_t i = 0; i < uint32_t(s.sides.size()); i++) {
    if (w == 0 || s.sides[w - 1] / 2 != s.sides[i] / 2) {
      s.sides[w++] = s.sides[i];
    }
  }
  s.sides.resize(w);
  shape_detail::finish(s);
  return s;
}

/** Every live face of @p k, by its front. */
template <geom::CoordType C> SurfaceSet<C> surface_of_complex(const Complex<C> &k, const TessCache<C> &tess)
{
  litestl::util::Vector<uint32_t> sides;
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    if (k.faces.live(f)) {
      sides.append(2 * f);
    }
  }
  return surface_of_faces<C>(k, tess, std::span<const uint32_t>(sides.data(), sides.size()));
}

/** The solid of regions @p regions (any order, repeats allowed). */
template <geom::CoordType C>
Solid<C> solid_of_regions(const Complex<C> &k, const TessCache<C> &tess, std::span<const uint32_t> regions)
{
  Solid<C> s;
  s.k = &k;
  s.tess = &tess;
  if (k.regions_dirty) {
    s.status = ShapeStatus::RegionsDirty;
    return s;
  }
  for (const uint32_t r : regions) {
    s.regions.append(r);
  }
  std::sort(s.regions.begin(), s.regions.end());
  s.regions.resize(size_t(std::unique(s.regions.begin(), s.regions.end()) - s.regions.begin()));
  if (s.regions.isEmpty()) {
    s.status = ShapeStatus::Empty;
    return s;
  }
  for (const uint32_t r : s.regions) {
    if (r == 0) {
      s.status = ShapeStatus::Outside;
      return s;
    }
    if (!k.regions.live(r)) {
      s.status = ShapeStatus::DeadRegion;
      return s;
    }
  }
  s.status = ShapeStatus::Ok;
  return s;
}

template <geom::CoordType C> Solid<C> solid_of_region(const Complex<C> &k, const TessCache<C> &tess, RegionRef r)
{
  const uint32_t one[1] = {r.i};
  return solid_of_regions<C>(k, tess, std::span<const uint32_t>(one, 1));
}

/** Every region stated Solid (DEC-028). */
template <geom::CoordType C> Solid<C> solid_of_occupancy(const Complex<C> &k, const TessCache<C> &tess)
{
  if (k.regions_dirty) {
    Solid<C> s;
    s.k = &k;
    s.tess = &tess;
    s.status = ShapeStatus::RegionsDirty;
    return s;
  }
  litestl::util::Vector<uint32_t> rs;
  for (uint32_t r = 1; r < k.regions.capacity(); r++) {
    if (k.regions.live(r) && occupancy(k, RegionRef(r)) == Occupancy::Solid) {
      rs.append(r);
    }
  }
  if (rs.isEmpty()) {
    Solid<C> s;
    s.k = &k;
    s.tess = &tess;
    s.status = ShapeStatus::NoSolid;
    return s;
  }
  return solid_of_regions<C>(k, tess, std::span<const uint32_t>(rs.data(), rs.size()));
}

/** The boundary of @p solid as a closed surface set (see the header
 * comment). A solid that isn't Ok gives its status. */
template <geom::CoordType C> SurfaceSet<C> surface_of_solid(const Solid<C> &solid)
{
  SurfaceSet<C> s;
  s.k = solid.k;
  s.tess = solid.tess;
  s.closed = true;
  if (!solid.ok()) {
    s.status = solid.status;
    return s;
  }
  const Complex<C> &k = *solid.k;
  const auto member = [&](RegionRef r) {
    return std::binary_search(solid.regions.begin(), solid.regions.end(), r.i);
  };
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    if (!k.faces.live(f)) {
      continue;
    }
    const bool front = member(k.region(FaceRef(f), 0)), back = member(k.region(FaceRef(f), 1));
    if (front != back) {
      s.sides.append(2 * f + (front ? 0u : 1u));
    }
  }
  shape_detail::finish(s);
  return s;
}

} // namespace ubertopo::topo
