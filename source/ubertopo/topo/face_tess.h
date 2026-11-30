#pragma once

/* T(f): the triangulation of a face (plan 2026-11-24-bvh W3, §4.2; DEC-020).
 *
 * This is the only place that makes T(f), for planar and projected faces
 * alike. Radial order and the geometry of projected faces depend on it, so
 * topo owns it. Others may keep copies (FrozenCaches, FaceGrid), but don't
 * make their own.
 *
 * T(f) triangulates the face's refined skeleton (face_skeleton.h), so it is
 * a piecewise linear surface with the same boundary as its neighbours'. It
 * isn't a render mesh: it doesn't follow curved carriers or a tolerance, and
 * its triangles can be as thin as the face's corners make them.
 *
 * face_volume.h and side_winding.h, which need sums over faces and not where
 * a face is, also accept faces that have no T(f).
 *
 * Contract, if build() is true:
 *  - the triangles have disjoint interiors and cover exactly the face;
 *  - none is degenerate, and all wind with the face's front;
 *  - along an edge they match those of the other faces on it;
 *  - as a set of point triples they depend only on the face's points and
 *    loops. Corner indices and their order follow FacePoints::gather_all, so
 *    they depend on the loop heads;
 *  - a z-projected face with a sampled surface (a heightfield) also has
 *    interior points, after the loops' (plan P4c §5.4): corners with owner
 *    NONE that lie on no loop.
 * If the face has no such triangulation (a loop crosses or touches itself or
 * another one), build() is false and there are no triangles. The builder
 * accepts some such faces, and validate(Global) reports them. */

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

/** The axis along which a planar face is triangulated: the canonical dominant
 * one, else (if the face is degenerate in that projection: a sliver, and
 * rounding in the choice) the first in which it isn't. -1 if there is none. */
template <geom::CoordType C> int planar_tess_axis(const geom::PolyView<C> &v)
{
  const int dom = geom::project_axis_canonical<C>(v);
  if (dom >= 0 && geom::face_front_sign<C>(v, dom) != 0) {
    return dom;
  }
  for (int axis = 0; axis < 3; axis++) {
    if (axis != dom && geom::face_front_sign<C>(v, axis) != 0) {
      return axis;
    }
  }
  return -1;
}

/** T(f) of one face (see the header comment). Reusable: build() again for
 * another face keeps the memory. */
template <geom::CoordType C> class FaceTess {
public:
  /** False, with no triangles, if face @p f doesn't triangulate. points() is
   * valid either way, and so is axis(). Only reads @p sk once it is warm. */
  bool build(const Complex<C> &k, FaceRef f, Skeleton<C> &sk)
  {
    tris_.clear();
    axis_ = -1;
    if (!pts_.gather_all(k, f, sk)) {
      return false;
    }
    const geom::PolyView<C> v = pts_.view();
    axis_ = k.face_proj_axis(f);
    if (axis_ < 0) {
      axis_ = planar_tess_axis<C>(v);
    }
    if (axis_ < 0 || axis_ > 2) {
      return false;
    }
    /* with the face's interior points (plan P4c §5.4) as free points */
    return geom::triangulate_poly<C>(pts_.all_view(), axis_, tris_) == geom::CdtStatus::Ok;
  }

  /** Only points(), the loops' (no interior points): no triangles,
   * whatever the face. */
  bool gather(const Complex<C> &k, FaceRef f, Skeleton<C> &sk)
  {
    tris_.clear();
    axis_ = -1;
    return pts_.gather(k, f, sk);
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

/** True if @p p lies on face @p f, boundary included: what a face container
 * means.
 *  - A planar face: p is in its plane (face_plane_points) and not outside
 *    its loops. It needs no T(f), so it also works for loops that aren't
 *    simple (even-odd). If the face has curved edges, their flattening
 *    points, and so T(f), can be off the plane by rounding. The plane
 *    decides, so this can differ from a Boundary of SideWinding.
 *  - A projected face: p is on T(f).
 * False for a degenerate face, or a projected one without T(f). */
template <geom::CoordType C>
bool point_on_face(const Complex<C> &k, FaceRef f, const geom::Point<C> &p, Skeleton<C> &sk)
{
  if (k.face_proj_axis(f) >= 0) {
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
  FacePoints<C> verts, skel;
  geom::Point<C> t[3];
  if (!verts.gather(k, f) || !skel.gather(k, f, sk) || !face_plane_points<C>(verts.view(), skel.view(), t) ||
      geom::vol3<C>(t[0], t[1], t[2], p) != 0)
  {
    return false;
  }
  const int axis = planar_tess_axis<C>(skel.view());
  return axis >= 0 && geom::point_in_poly_proj<C>(p, skel.view(), axis) != geom::PointClass::Outside;
}

} // namespace ubertopo::topo
