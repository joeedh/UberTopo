#pragma once

/* Geometric classification of a face given as loops of points (plan P2 W6,
 * amendment A1; shared with the editor's make_face, plan P3 §3.4).
 *
 *  - planar: all points exactly coplanar; every loop has a nonzero projected
 *    orientation and every hole winds opposite to the outer loop;
 *  - projected: not exactly planar, and the canonical CDT of the projection
 *    along the dominant canonical Newell axis (else the other axes in index
 *    order) exists. The axis that works is returned with that CDT. Such a face
 *    is flat except for rounding (flat_enough.h: only double coordinates have a
 *    tolerance), or it is bent, which only some complexes allow.
 *
 * This decides whether a polygon triangulates, before there is a face, so it
 * asks geom/cdt and not FaceTess. Along the stored axis both make the same
 * triangles, so the builder may use the returned ones as the face's T(f).
 *
 * Before those rules, a loop with two consecutive corners at one position
 * (exactly equal coordinates) is a DegenerateLoop: the edge between them has
 * zero length, so no radial order can be formed about it. The builder and
 * the editor share this rule (plan 2026-12-02-uv-generation §15 item 5).
 * This rule has no tolerance, and equal positions that aren't consecutive (a loop
 * touching itself) pass it.
 *
 * The first failing rule decides the code, in the order above. */

#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/geom/cdt/cdt.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/topo/flat_enough.h"

namespace ubertopo::topo {

enum class FaceGeom : uint8_t { Ok, DegenerateLoop, NonPlanarFace, NotProjectable, HoleOrientation };

/** True if some loop of @p view has two consecutive points at one position
 * (lex_compare = 0), so the edge between them has zero length. A loop of one
 * point (a closed edge) has no such pair. */
template <geom::CoordType C> bool loop_has_zero_length_edge(const geom::PolyView<C> &view)
{
  for (uint32_t l = 0; l < view.loop_count(); l++) {
    const auto pts = view.loop(l);
    const size_t m = pts.size();
    for (size_t j = 0; m > 1 && j < m; j++) {
      if (geom::lex_compare<C>(pts[j], pts[(j + 1) % m]) == 0) {
        return true;
      }
    }
  }
  return false;
}

/** The base triple of @p view's points, which spans their plane if they have
 * one: pts[0], the first point distinct from it, the first point off their
 * line. False if all points are on one line (or there are none). */
template <geom::CoordType C> bool face_base_triple(const geom::PolyView<C> &view, geom::Point<C> (&out)[3])
{
  const auto pts = view.pts;
  int ib = -1;
  for (int i = 1; i < int(pts.size()) && ib < 0; i++) {
    if (geom::lex_compare<C>(pts[i], pts[0]) != 0) {
      ib = i;
    }
  }
  for (int i = 1; ib >= 0 && i < int(pts.size()); i++) {
    for (int k = 0; k < 3; k++) {
      if (geom::orient2d_proj<C>(pts[0], pts[ib], pts[i], k) != 0) {
        out[0] = pts[0];
        out[1] = pts[ib];
        out[2] = pts[i];
        return true;
      }
    }
  }
  return false;
}

/** True if every point of @p view is exactly coplanar with the base triple;
 * false for degenerate inputs (*degenerate set). */
template <geom::CoordType C> bool face_points_planar(const geom::PolyView<C> &view, bool *degenerate = nullptr)
{
  geom::Point<C> t[3];
  const bool ok = face_base_triple<C>(view, t);
  if (degenerate) {
    *degenerate = !ok;
  }
  for (size_t i = 0; ok && i < view.pts.size(); i++) {
    if (geom::vol3<C>(t[0], t[1], t[2], view.pts[i]) != 0) {
      return false;
    }
  }
  return ok;
}

/** The planarity rule with curved edges (plan P4b §2, §4.3): the stored
 * vertices @p verts decide, unless they are degenerate (a loop of arcs can
 * have two vertices), when the refined skeleton @p skel decides. Rounded
 * flattening points are rarely exactly coplanar, so such faces are usually
 * projected. *degenerate: the deciding view is degenerate. */
template <geom::CoordType C>
bool face_planar_rule(const geom::PolyView<C> &verts, const geom::PolyView<C> &skel, bool *degenerate)
{
  bool dv = false;
  const bool pv = face_points_planar<C>(verts, &dv);
  if (!dv) {
    *degenerate = false;
    return pv;
  }
  return face_points_planar<C>(skel, degenerate);
}

/** Three points that span the plane of a planar face, by face_planar_rule's
 * choice: of @p verts, or of @p skel if those are degenerate. False if both
 * are. */
template <geom::CoordType C>
bool face_plane_points(const geom::PolyView<C> &verts, const geom::PolyView<C> &skel, geom::Point<C> (&out)[3])
{
  return face_base_triple<C>(verts, out) || face_base_triple<C>(skel, out);
}

/** The flatness of a face, by face_planar_rule's choice of points. */
template <geom::CoordType C>
FaceFlatness face_flatness(const geom::PolyView<C> &verts, const geom::PolyView<C> &skel)
{
  geom::Point<C> t[3];
  return face_flatness<C>(face_base_triple<C>(verts, t) ? verts : skel);
}

/** True if a face that isn't exactly planar is flat except for rounding
 * (flat_enough.h). Always false for coordinates without a tolerance. */
template <geom::CoordType C> bool face_flat_enough(const geom::PolyView<C> &verts, const geom::PolyView<C> &skel)
{
  if constexpr (kFlatTolerance<C>) {
    return face_flatness<C>(verts, skel).flat();
  }
  return false;
}

/** Classifies a face (see the header comment). @p allow_projectable: also
 * accepts a bent face. @p axis_out: the projection
 * axis of a projected face, -1 for a planar one. @p tris receives the
 * triangles of a projected face, which will be its T(f) (scratch otherwise),
 * in @p skel's point order. Planarity
 * follows face_planar_rule; projection and loop orientation read the
 * refined skeleton @p skel (the same as @p view without curved edges).
 * @p prefer: the axis to project along, if that works, or -1 for the dominant
 * one. A planar face that faces another axis more is then projected too. */
template <geom::CoordType C>
FaceGeom classify_face(const geom::PolyView<C> &verts,
                       const geom::PolyView<C> &skel,
                       bool allow_projectable,
                       int8_t &axis_out,
                       litestl::util::Vector<geom::Triangle> &tris,
                       int prefer = -1)
{
  axis_out = -1;
  if (loop_has_zero_length_edge<C>(verts)) {
    return FaceGeom::DegenerateLoop;
  }
  bool degenerate = false;
  const bool planar = face_planar_rule<C>(verts, skel, &degenerate);
  if (degenerate) {
    return FaceGeom::DegenerateLoop;
  }
  const geom::PolyView<C> &view = skel;
  if (!planar || (prefer >= 0 && allow_projectable && geom::project_axis_canonical<C>(view) != prefer)) {
    if (!allow_projectable && !face_flat_enough<C>(verts, skel)) {
      return FaceGeom::NonPlanarFace;
    }
    const int dom = prefer >= 0 ? prefer : geom::project_axis_canonical<C>(view);
    int axes[3] = {dom, -1, -1}, na = dom >= 0 ? 1 : 0;
    for (int k = 0; k < 3; k++) {
      if (k != dom) {
        axes[na++] = k;
      }
    }
    bool winding = false;
    for (int a = 0; a < na; a++) {
      const geom::CdtStatus st = geom::triangulate_poly<C>(view, axes[a], tris);
      if (st == geom::CdtStatus::Ok) {
        axis_out = int8_t(axes[a]);
        return FaceGeom::Ok;
      }
      winding = winding || st == geom::CdtStatus::HoleOrientation;
    }
    return winding ? FaceGeom::HoleOrientation : FaceGeom::NotProjectable;
  }
  const int axis = geom::project_axis<C>(view);
  if (axis < 0) {
    return FaceGeom::DegenerateLoop;
  }
  const uint32_t outer = geom::outer_loop_proj<C>(view, axis);
  const int so = geom::loop_orientation_proj<C>(view.loop(outer), axis);
  for (uint32_t l = 0; l < view.loop_count(); l++) {
    const int s = geom::loop_orientation_proj<C>(view.loop(l), axis);
    if (s == 0) {
      return FaceGeom::DegenerateLoop;
    }
    if (l != outer && s == so) {
      return FaceGeom::HoleOrientation;
    }
  }
  return FaceGeom::Ok;
}

/** classify_face for a face without curved edges. */
template <geom::CoordType C>
FaceGeom classify_face(const geom::PolyView<C> &view,
                       bool allow_projectable,
                       int8_t &axis_out,
                       litestl::util::Vector<geom::Triangle> &tris,
                       int prefer = -1)
{
  return classify_face<C>(view, view, allow_projectable, axis_out, tris, prefer);
}

} // namespace ubertopo::topo
