#pragma once

/* T(f): the triangulation of a face (plan 2026-11-24-bvh W3, §4.2; DEC-020).
 *
 * This is the only place that makes T(f), for planar and projected faces
 * alike. Radial order and the geometry of projected faces depend on it, so
 * topo owns it. Others don't make their own: in an editor they read its
 * TessCache (tess_cache.h, EditTess), the one copy (plan
 * 2026-12-02-uv-generation OI-UV-5, W1c).
 *
 * T(f) triangulates the face's refined skeleton (face_skeleton.h), so it is
 * a piecewise linear surface with the same boundary as its neighbours'. It
 * isn't a render mesh: it doesn't follow curved carriers or a tolerance, and
 * its triangles can be as thin as the face's corners make them.
 *
 * face_volume.h and side_winding.h, which need sums over faces and not where
 * a face is, also accept faces that have no T(f).
 *
 * Contract, if build() is Ok:
 *  - the triangles have disjoint interiors and cover exactly the face;
 *  - none is degenerate, and all wind with the face's front;
 *  - along an edge they match those of the other faces on it;
 *  - as a set of point triples they depend only on the face's points and
 *    loops. Corner indices and their order follow FacePoints::gather_all, so
 *    they depend on the loop heads;
 *  - a z-projected face with a sampled surface (a heightfield) also has
 *    interior points, after the loops' (plan P4c §5.4): corners with owner
 *    NONE that lie on no loop.
 * If the face has no such triangulation, build() says why (TessStatus) and
 * there are no triangles. The builder accepts some such faces (loops that
 * cross or touch), and validate(Global) reports them. */

#include <array>
#include <cstdint>
#include <span>

#include "litestl/util/vector.h"
#include "ubertopo/geom/cdt/cdt.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/geom/segment_tri.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/face_skeleton.h"

namespace ubertopo::topo {

/** Why FaceTess::build has no T(f) for a face, or Ok. */
enum class TessStatus : uint8_t {
  Ok,
  BadLoops,        /* a loop walk didn't close (a corrupt complex) */
  NoAxis,          /* degenerate: no axis projects the face to nonzero area */
  NotProjectable,  /* loops cross, touch or repeat a point (geom::CdtStatus) */
  HoleOrientation, /* a hole winds like the outer loop (geom::CdtStatus) */
};

inline const char *tess_status_name(TessStatus s)
{
  switch (s) {
    case TessStatus::Ok: return "Ok";
    case TessStatus::BadLoops: return "BadLoops";
    case TessStatus::NoAxis: return "NoAxis";
    case TessStatus::NotProjectable: return "NotProjectable";
    case TessStatus::HoleOrientation: return "HoleOrientation";
  }
  return "?";
}

/** The version stamps of every column T(f) and its corner-to-coedge map
 * (FacePoints::owner) read, in a fixed order. No attribute column is among
 * them: an attribute write changes no triangle. FaceBvh, TessCache and dcc's
 * Spatial compare them to tell whether they are current. */
using TessStamps = std::array<uint64_t, 15>;
template <geom::CoordType C> TessStamps tess_stamps(const Complex<C> &k)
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

/** T(f) of one face (see the header comment). Reusable: build() again for
 * another face keeps the memory. */
template <geom::CoordType C> class FaceTess {
public:
  /** Ok, or why face @p f doesn't triangulate (then there are no
   * triangles). points() is valid either way, and so is axis(); after
   * BadLoops, points() holds what was gathered before the walk failed. Only
   * reads @p sk once it is warm. */
  TessStatus build(const Complex<C> &k, FaceRef f, Skeleton<C> &sk)
  {
    tris_.clear();
    axis_ = -1;
    if (!pts_.gather_all(k, f, sk)) {
      return status_ = TessStatus::BadLoops;
    }
    const geom::PolyView<C> v = pts_.view();
    axis_ = k.face_proj_axis(f);
    if (axis_ < 0) {
      axis_ = planar_tess_axis<C>(v);
    }
    if (axis_ < 0 || axis_ > 2) {
      return status_ = TessStatus::NoAxis;
    }
    /* with the face's interior points (plan P4c §5.4) as free points */
    switch (geom::triangulate_poly<C>(pts_.all_view(), axis_, tris_)) {
      case geom::CdtStatus::Ok: return status_ = TessStatus::Ok;
      case geom::CdtStatus::HoleOrientation: status_ = TessStatus::HoleOrientation; break;
      default: status_ = TessStatus::NotProjectable; break;
    }
    tris_.clear();
    return status_;
  }

  /** Only points(), the loops' (no interior points): no triangles,
   * whatever the face. */
  bool gather(const Complex<C> &k, FaceRef f, Skeleton<C> &sk)
  {
    tris_.clear();
    axis_ = -1;
    status_ = TessStatus::Ok;
    return pts_.gather(k, f, sk);
  }
  /** What the last build() returned; Ok after gather(). */
  TessStatus status() const
  {
    return status_;
  }

  /** Corner indices into points(). */
  std::span<const geom::Triangle> triangles() const
  {
    return std::span<const geom::Triangle>(tris_.data(), tris_.size());
  }
  const FacePoints<C> &points() const
  {
    return pts_;
  }
  const geom::Point<C> &corner(const geom::Triangle &t, int i) const
  {
    return pts_.pts[t[i]];
  }
  /** Triangle @p t as skeleton ids (vertex indices, if the face has no curved
   * edge), valid with the Skeleton given to build(). */
  geom::Triangle ids(const geom::Triangle &t) const
  {
    return {pts_.ids[t[0]], pts_.ids[t[1]], pts_.ids[t[2]]};
  }
  /** The axis along which the face is projected: the stored one of a
   * projected face, else planar_tess_axis. -1: the face is degenerate. */
  int axis() const
  {
    return axis_;
  }

private:
  FacePoints<C> pts_;
  litestl::util::Vector<geom::Triangle> tris_;
  int axis_ = -1;
  TessStatus status_ = TessStatus::Ok;
};

/** Calls fn(p) for exact points strictly inside the face, given times 4,
 * until it returns true; then returns true. There is such a point in every
 * face with T(f), but with floating coordinates it may not be representable:
 * false if none is, or fn refuses them all. */
template <geom::CoordType C, typename Fn> bool face_interior_points(const FaceTess<C> &tess, Fn &&fn)
{
  for (const geom::Triangle &t : tess.triangles()) {
    for (int i = 0; i < 3; i++) {
      geom::Point<C> p;
      if (geom::interior_point4<C>(tess.corner(t, i), tess.corner(t, (i + 1) % 3), tess.corner(t, (i + 2) % 3), p) &&
          fn(p))
      {
        return true;
      }
    }
  }
  return false;
}

/** The flatness of face @p f (flat_enough.h). */
template <geom::CoordType C> FaceFlatness face_flatness(const Complex<C> &k, FaceRef f, Skeleton<C> &sk)
{
  FacePoints<C> verts, skel;
  if (!verts.gather(k, f) || !skel.gather(k, f, sk)) {
    return FaceFlatness();
  }
  return face_flatness<C>(verts.view(), skel.view());
}

/** Returns true if face @p f is bent, meaning that the face is projected for a
 * reason other than rounding (flat_enough.h). One with a surface counts as bent, since its T(f) can
 * have points inside that follow the surface. */
template <geom::CoordType C> bool face_is_bent(const Complex<C> &k, FaceRef f, Skeleton<C> &sk)
{
  if (k.face_proj_axis(f) < 0) {
    return false;
  }
  if constexpr (kFlatTolerance<C>) {
    return !k.faces.template get<".f.surface">()[f.i].none() || !face_flatness<C>(k, f, sk).flat();
  }
  return true;
}

/** True if @p p lies on face @p f, boundary included: what a face container
 * means.
 *  - A planar face: p is in its plane (face_plane_points) and not outside
 *    its loops. It needs no T(f), so it also works for loops that aren't
 *    simple (even-odd). If the face has curved edges, their flattening
 *    points, and so T(f), can be off the plane by rounding. The plane
 *    decides, so this can differ from a Boundary of SideWinding.
 *  - A projected face: p is on T(f).
 *  - A face without a surface that is flat within the tolerance of
 *    flat_enough.h: also if it would still be flat with p as one more corner,
 *    and p isn't outside its loops.
 * False for a degenerate face, or a projected one without T(f). */
template <geom::CoordType C>
bool point_on_face(const Complex<C> &k, FaceRef f, const geom::Point<C> &p, Skeleton<C> &sk)
{
  FacePoints<C> verts, skel;
  if (!verts.gather(k, f) || !skel.gather(k, f, sk)) {
    return false;
  }
  const int proj = k.face_proj_axis(f);
  const auto inside = [&] {
    const int axis = proj >= 0 ? proj : planar_tess_axis<C>(skel.view());
    return axis >= 0 && geom::point_in_poly_proj<C>(p, skel.view(), axis) != geom::PointClass::Outside;
  };
  if constexpr (kFlatTolerance<C>) {
    const FaceFlatness flat = face_flatness<C>(verts.view(), skel.view());
    if (flat.flat() && flat.takes(geom::to_double3<C>(p)) && k.faces.template get<".f.surface">()[f.i].none()) {
      return inside(); /* p can be off the exact plane, or off T(f), by rounding */
    }
  }
  if (proj >= 0) {
    FaceTess<C> tess;
    tess.build(k, f, sk); /* no triangles if it fails */
    for (const geom::Triangle &t : tess.triangles()) {
      const auto &a = tess.corner(t, 0), &b = tess.corner(t, 1), &c = tess.corner(t, 2);
      if (geom::vol3<C>(a, b, c, p) == 0 && geom::in_coplanar_triangle_ext<C>(p, a, b, c)) {
        return true;
      }
    }
    return false;
  }
  geom::Point<C> t[3];
  return face_plane_points<C>(verts.view(), skel.view(), t) && geom::vol3<C>(t[0], t[1], t[2], p) == 0 && inside();
}

} // namespace ubertopo::topo
