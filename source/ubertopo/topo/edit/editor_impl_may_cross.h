#pragma once

/* Editor<C>: faces that may cross others (may_cross.h, plan
 * 2026-12-28-crossing-sheets, stage 2). Included only by editor.cc. */

#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/may_cross.h"

namespace ubertopo::topo {

template <geom::CoordType C> EditCode Editor<C>::set_may_cross(std::span<const FaceRef> faces, bool on)
{
  Prim pr(*this, OpKind::SetMayCross);
  if (pr.done) {
    return pr.code;
  }
  if (faces.empty()) {
    return pr.fail(EditCode::BadArgument, ident::ElemKind::Face, NONE, "no faces");
  }
  for (const FaceRef f : faces) {
    if (!live(Grp::Faces, f.i)) {
      return pr.fail(EditCode::DeadElement, ident::ElemKind::Face, f.i);
    }
  }
  pr.op.u.append(on);
  for (const FaceRef f : faces) {
    const uint8_t was = k_.face_flags(f);
    const uint8_t now = uint8_t(on ? was | face_flags::MayCross : was & ~face_flags::MayCross);
    if (now != was) { /* so a face that is listed twice is written once */
      setF<".f.flags">(f, now);
      pr.op.u.append(f.i);
    }
  }
  pr.nothing = pr.op.u.size() == 1;
  pr.no_validate = on; /* it only allows more, so nothing can become invalid */
  return pr.finish();
}

template <geom::CoordType C> ValidationReport Editor<C>::validate_now_solid()
{
  ValidationReport out;
  ValidateFilter flt;
  const Complex<C> &before = *barrier_snapshot_;
  k_.faces.for_each_live([&](uint32_t f) {
    if ((k_.face_flags(FaceRef(f)) & face_flags::MayCross) && !bounds_nothing<C>(k_, FaceRef(f)) &&
        bounds_nothing<C>(before, FaceRef(f)))
    {
      flt.faces.append(f);
    }
  });
  if (flt.faces.size() == 0) {
    return out;
  }
  /* build_regions writes nothing that these two hold, so they stay right if the barrier rolls back */
  grid_.flush(k_, tess_);
  flt.tess = &tess_.cache();
  flt.work = opt_.crossing_work;
  ValidationReport found;
  validate_global_grid<C>(k_, found, flt, grid_.grid());
  /* only what the new regions changed: other faults around these faces are the business of the edit that makes them */
  for (ValidationIssue i : found.issues) {
    if (i.code == ValidateCode::FaceIntersection) {
      i.crossing.now_solid = true;
      out.add(i.code, i.kind, i.index, i.other_face, i.crossing);
    }
  }
  return out;
}

} // namespace ubertopo::topo
