#pragma once

/** \file
 * What the corners of a chamfer can be, without making it (plan docs/plans/2026-12-30-chamfers/stage-4.md). No coredcc. */

#include <limits>

#include "ubertopo/ops/chamfer/chamfer.h"

namespace ubertopo::ops {

struct ChamferCorners {
  /** One shape that a corner can have. */
  struct Option {
    /** Never Automatic. */
    ChamferCornerStyle style = ChamferCornerStyle::Point;
    /** None if it fits. Only Flat and Square are listed without fitting. A shape that fails because of rounding reports PatchCrosses. */
    CornerMisfit misfit = CornerMisfit::None;
    /** The corner as it would be made, empty if the style doesn't fit. Its points are measured from the vertex, and are
     * rounded as the new vertices would be. For Point, way.name is what ChamferCornerChoice::way takes. */
    CornerWay way;
  };
  /** One fan at an end of a chamfered edge. */
  struct Corner {
    ident::PersistentId vertex;
    /** The faces of the fan, in their order around the vertex. With these, several fans at one vertex can be told apart. */
    litestl::util::Vector<ident::PersistentId> faces;
    /** The ways of Point, the best first, then Flat, then Square. With one chamfer at the corner, and in the middle of a
     * straight edge, there is only Point. Point isn't there if it has no way. */
    litestl::util::Vector<Option> options;
    /** The option that chamfer() would make with the same input. */
    uint32_t chosen = 0;
    /** As in ChamferResult::Corner. */
    bool fell_back = false;
    CornerMisfit why = CornerMisfit::None;
  };
  /** In the order of ChamferResult::corners. */
  litestl::util::Vector<Corner> corners;
  /** The edges are long enough for all distances times this, and not for more. Below 1, chamfer() would refuse the distances as
   * they are, with ChamferRefusal::TooLong. Infinite if no edge gets shorter. */
  double scale = std::numeric_limits<double>::infinity();
  /** The edge that isn't long enough. Empty if `scale` is 1 or more. */
  ident::PersistentId too_long;
  /** Why there is no answer: only refusal, issue, other, other_kind and message are set. */
  ChamferResult refused;
};

/**
 * Plans a chamfer and lists what each corner could be instead. Nothing changes, and no transaction is needed.
 *
 * - It refuses what chamfer() refuses before it edits. There are two exceptions: an edge that isn't long enough only sets `scale`
 *   and `too_long`, and ids that are taken already aren't looked for.
 * - If an edge isn't long enough, the corners are those that the distances would give if it were. Their points aren't rounded.
 * - It can't tell what only the edit finds: faces that cross away from the corner, or a face that rounding would bend. For the same
 *   reason, `chosen` can't foresee ChamferResult::flat_for_rounding. On a lattice, chamfer() can also join more points of a
 *   corner than here if the edit fails without that.
 * - Each option is for changing this corner alone. Another style can need longer edges.
 * - A style that is only tried here isn't logged. A corner without a way for Point is, whatever its style.
 */
template <geom::CoordType C>
topo::EditCode chamfer_corners(const topo::Editor<C> &ed, const ChamferInput &input, ChamferCorners &out);

extern template topo::EditCode chamfer_corners<double>(const topo::Editor<double> &, const ChamferInput &, ChamferCorners &);
extern template topo::EditCode chamfer_corners<float>(const topo::Editor<float> &, const ChamferInput &, ChamferCorners &);
extern template topo::EditCode chamfer_corners<geom::Lattice>(const topo::Editor<geom::Lattice> &, const ChamferInput &,
                                                              ChamferCorners &);

} // namespace ubertopo::ops
