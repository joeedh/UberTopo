#pragma once

/** \file
 * Values for the corners that a chamfer makes, such as UVs. They are computed from the old faces before anything changes.
 * Used only by chamfer.cc.
 *
 * Every new corner belongs to one old face: a trimmed face's corners to that face, those of a chamfer, an end face or a
 * patch to the face it follows. Only corners of that face give values, never those of a neighbour, so the two sides of a UV
 * seam don't mix. */

#include <vector>

#include "ubertopo/ops/chamfer/chamfer_plan.h"
#include "ubertopo/ops/op_support.h"

namespace ubertopo::ops::chamfer_detail {

/** The corners of an old face that a new corner gets its values from. */
struct CornerMix {
  struct Source {
    CoedgeRef corner;
    double weight = 1;
  };
  /** The nearest corner is first. The weights add up to 1, and can be negative or larger than 1 where a value is
   * continued past the corners. With one source, its values are copied. */
  std::vector<Source> from;
  /** What a column that can't be interpolated copies. */
  CoedgeRef nearest;
};

/** Parallel to all corners of the plan: the outlines of Plan::faces, then of chamfers, then of ends. */
template <geom::CoordType C> std::vector<CornerMix> corner_mixes(topo::Editor<C> &ed, const Plan<C> &plan);

/** Whether corners have a column whose values an operator carries over. */
template <geom::CoordType C> bool corners_have_values(const topo::Complex<C> &k);

/** Replaces the values in @p copy, which has those of the nearest corners, by mixes. It follows the editor's rules for
 * PropEvent::Interp. False if a rule's own function fails. */
template <geom::CoordType C>
bool mix_corners(topo::Editor<C> &ed, const std::vector<CornerMix> &mixes, ValueCopy<C> &copy);

} // namespace ubertopo::ops::chamfer_detail
