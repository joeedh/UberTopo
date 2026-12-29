#pragma once

/** \file
 * The element that a refused edit's report is about, by its id. */

#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/edit_types.h"

namespace ubertopo::topo {

struct ReportElement {
  ident::ElemKind kind = ident::ElemKind::Face;
  /** kNoId: none can be named. */
  ident::PersistentId id = ident::kNoId;
};

/** Row @p i of kind @p kind, if it is a live vertex, edge or face. */
template <geom::CoordType C> ReportElement live_element(const Complex<C> &k, ident::ElemKind kind, uint32_t i)
{
  if (kind == ident::ElemKind::Vertex && i < k.verts.capacity() && k.verts.live(i)) {
    return {kind, k.vert_id(VertRef(i))};
  }
  if (kind == ident::ElemKind::Edge && i < k.edges.capacity() && k.edges.live(i)) {
    return {kind, k.edge_id(EdgeRef(i))};
  }
  if (kind == ident::ElemKind::Face && i < k.faces.capacity() && k.faces.live(i)) {
    return {kind, k.face_id(FaceRef(i))};
  }
  return {};
}

/** The two faces of a refused crossing. */
struct CrossedFaces {
  /** kNoId: it isn't a face any more, as one that the refused edit had made. */
  ident::PersistentId id = ident::kNoId, other = ident::kNoId;
  /** What the validator wrote down about them: id's mark is note.marked. */
  CrossingNote note;
};

/** The faces of the first crossing in @p rep, both ids kNoId if it has none. */
template <geom::CoordType C> CrossedFaces crossed_faces(const Complex<C> &k, const EditReport &rep)
{
  for (const ValidationIssue &v : rep.validation.issues) {
    if (v.code == ValidateCode::FaceIntersection) {
      return {live_element(k, ident::ElemKind::Face, v.index).id, live_element(k, ident::ElemKind::Face, v.other_face).id,
              v.crossing};
    }
  }
  return {};
}

/** The element @p rep names. If the validation refused an element that the edit had made, one that is still there, such as
 * the face that a new face crossed: the first in the issues that have the first issue's code. Call it after the rollback,
 * which frees the rows the edit made: then only elements that exist are named. */
template <geom::CoordType C> ReportElement report_element(const Complex<C> &k, const EditReport &rep)
{
  ReportElement e = live_element(k, rep.kind, rep.index);
  if (rep.code == EditCode::Invalid) {
    for (int i = 0; e.id == ident::kNoId && i < int(rep.validation.issues.size()); i++) {
      const ValidationIssue &v = rep.validation.issues[i];
      if (v.code != rep.validation.issues[0].code) {
        continue;
      }
      e = live_element(k, v.kind, v.index);
      if (e.id == ident::kNoId) {
        e = live_element(k, ident::ElemKind::Face, v.other_face);
      }
    }
  }
  return e;
}

} // namespace ubertopo::topo
