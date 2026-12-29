#pragma once

/** \file
 * Which faces may cross others (DEC-032, plan 2026-12-28-crossing-sheets).
 *
 * Two faces may cross, touch or lie on each other away from the edges and
 * vertices that they share only if both of them may: each has the mark
 * face_flags::MayCross and bounds no solid. Both validators ask may_cross()
 * before they test a pair, so they can't disagree about the rule.
 *
 * What a face bounds is read from the stored regions, those of the last
 * build_regions. After an edit they can be out of date, so the answer is
 * provisional until the regions are built again. Editor::rebuild_regions then
 * checks the marked faces that have come to bound a solid. */

#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/validate.h"

namespace ubertopo::topo {

/** Both sides of @p f are in the same region, or @p f is newer than the regions, so that one isn't known yet. */
template <geom::CoordType C> bool bounds_nothing(const Complex<C> &k, FaceRef f)
{
  const U32x2 r = k.faces.template get<".f.region">()[f.i];
  return r[0] == r[1] || r[0] == NONE || r[1] == NONE;
}

/** Whether @p f may cross other faces now, namely those that may too. The mark of a face that bounds a solid does nothing. */
template <geom::CoordType C> bool may_cross(const Complex<C> &k, FaceRef f)
{
  return (k.face_flags(f) & face_flags::MayCross) && bounds_nothing<C>(k, f);
}

/** What a report says about the crossing faces @p f and @p g besides their rows. */
template <geom::CoordType C> CrossingNote crossing_note(const Complex<C> &k, FaceRef f, FaceRef g)
{
  CrossingNote n;
  n.bound_nothing = bounds_nothing<C>(k, f) && bounds_nothing<C>(k, g);
  n.marked = (k.face_flags(f) & face_flags::MayCross) != 0;
  n.other_marked = (k.face_flags(g) & face_flags::MayCross) != 0;
  return n;
}

} // namespace ubertopo::topo
