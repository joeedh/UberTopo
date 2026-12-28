#pragma once

/* Editor<C>::set_positions: many vertices moved as one primitive (forgedcc's
 * script geometry plan §3.5). set_position checks the faces at its vertex
 * right after writing it, so a quad's corners can't move one at a time; this
 * writes them all first, then classifies each face at them once, as make_face
 * does. Vertices that stay where they are cost nothing but the comparison.
 * Included only by editor.cc, after editor_impl_cycles.h. */

#include <algorithm>
#include <unordered_set>

#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/edit/same_values.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/face_skeleton.h"

namespace ubertopo::topo {

template <geom::CoordType C>
EditCode Editor<C>::set_positions(std::span<const VertRef> verts, std::span<const Point> positions)
{
  Prim pr(*this, OpKind::SetPositions);
  if (pr.done) {
    return pr.code;
  }
  if (verts.empty() || verts.size() != positions.size()) {
    return pr.fail(EditCode::BadArgument, ident::ElemKind::Vertex, NONE,
                   verts.empty() ? "no vertices" : "verts and positions differ in length");
  }
  litestl::util::Vector<uint32_t> rows;
  rows.reserve_exact(verts.size());
  for (const VertRef v : verts) {
    if (v.i >= k_.verts.capacity() || !k_.verts.live(v.i)) {
      return pr.fail(EditCode::DeadElement, ident::ElemKind::Vertex, v.i);
    }
    rows.append(v.i);
  }
  std::sort(rows.data(), rows.data() + rows.size());
  for (size_t i = 1; i < rows.size(); i++) {
    if (rows[i] == rows[i - 1]) {
      return pr.fail(EditCode::BadArgument, ident::ElemKind::Vertex, rows[i], "a vertex is listed twice");
    }
  }
  litestl::util::Vector<VertRef> moved;
  for (size_t i = 0; i < verts.size(); i++) {
    Point p = positions[i];
    if (!geom::to_input<C>(p)) {
      return pr.fail(EditCode::BadCoordinate, ident::ElemKind::Vertex, verts[i].i, edit_detail::kBadCoordinate);
    }
    if (!same_point<C>(k_.pos(verts[i]), p)) {
      setV<"pos">(verts[i], p);
      moved.append(verts[i]);
    }
  }
  if (moved.size() == 0) {
    pr.nothing = true;
    return pr.finish();
  }

  /* the faces at any of the moved vertices, each once */
  litestl::util::Vector<uint32_t> faces;
  for (const VertRef v : moved) {
    k_.for_each_edge_at(v, [&](EdgeRef e) {
      k_.for_each_radial(e, [&](CoedgeRef c) { faces.append(k_.face_of(c).i); });
    });
  }
  std::sort(faces.data(), faces.data() + faces.size());
  faces.resize(int(std::unique(faces.data(), faces.data() + faces.size()) - faces.data()));
  if (faces.size()) {
    set_dirty();
  }

  /* zero-length edges first, over every face, as set_position checks them:
   * otherwise a face's classification could fail on one as something else */
  FacePoints<C> fv, fp;
  for (const uint32_t f : faces) {
    if (fv.gather(k_, FaceRef(f)) && loop_has_zero_length_edge<C>(fv.view())) {
      return pr.fail(EditCode::DegenerateLoop, ident::ElemKind::Face, f);
    }
  }
  Skeleton<C> sk(k_);
  litestl::util::Vector<geom::Triangle> tris;
  for (const uint32_t f : faces) {
    const uint8_t fl = k_.face_flags(FaceRef(f));
    if (!fv.gather(k_, FaceRef(f)) || !fp.gather(k_, FaceRef(f), sk)) {
      return pr.fail(EditCode::NonPlanarFace, ident::ElemKind::Face, f); /* a loop walk failed, as set_position */
    }
    const int was = proj_axis(fl);
    /* with double coordinates a face can have an axis without being bent */
    const bool allow = k_.allows_projectable() || (!kFlatTolerance<C> && was >= 0);
    /* a surface over the ground keeps its axis on a steep slope (Builder::prefer_axis) */
    const int prefer = kFlatTolerance<C> && surfaced(FaceRef(f)) ? was : -1;
    int8_t axis = -1;
    switch (classify_face<C>(fv.view(), fp.view(), allow, axis, tris, prefer)) {
      case FaceGeom::Ok:
        break;
      case FaceGeom::DegenerateLoop:
        return pr.fail(EditCode::DegenerateLoop, ident::ElemKind::Face, f);
      case FaceGeom::NonPlanarFace:
        rep_.off = face_flatness<C>(fv.view(), fp.view()).off();
        return pr.fail(EditCode::NonPlanarFace, ident::ElemKind::Face, f);
      case FaceGeom::NotProjectable:
        return pr.fail(EditCode::NotProjectable, ident::ElemKind::Face, f);
      case FaceGeom::HoleOrientation:
        return pr.fail(EditCode::HoleOrientation, ident::ElemKind::Face, f);
    }
    if (const uint8_t now = with_proj_axis(fl, axis); now != fl) {
      setF<".f.flags">(FaceRef(f), now);
    }
  }
  std::unordered_set<uint32_t> sorted;
  for (const uint32_t f : faces) {
    edit_detail::HalfPlanes<C> hp(k_);
    const EditCode c = edit_detail::each_new_edge(k_, FaceRef(f), sorted, [&](EdgeRef e) {
      return resort_radial(e, {}, &hp, true);
    });
    if (c != EditCode::Ok) {
      return pr.fail(c, rep_.kind, rep_.index);
    }
  }
  for (const VertRef v : moved) {
    pr.op.u.append(v.i);
  }
  for (const VertRef v : moved) {
    pr.op.pts.append(k_.pos(v)); /* as stored: to_input may have changed it */
  }
  return pr.finish();
}

} // namespace ubertopo::topo
