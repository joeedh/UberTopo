#pragma once

/** \file
 * Inside chamfer_plan: joins points of a corner that rounding has put in one place. */

#include <algorithm>
#include <vector>

#include "ubertopo/ops/chamfer/corner.h"

namespace ubertopo::ops::chamfer_detail {

/** Makes one point of those with the same number in @p place. Lists of planes and rays are joined too, faces of a patch
 * and end faces with fewer than three points left are gone, and the edges are those between the faces that remain.
 *
 * False, with @p way unchanged, if two such points aren't joined by edges of no length, if an outline would touch itself, or
 * if an edge wouldn't have two faces: then the corner has no sensible shape.
 *
 * @param now gets the new number of each point. The points keep their order. */
bool join_points(CornerWay &way, const std::vector<uint32_t> &place, std::vector<uint32_t> &now);

/** Merges all points to which @p at assigns the same coordinates into one point. The solver keeps points apart that are
 * close together, for example where two equal chamfers meet on an upright edge, but the exact coordinates of
 * make_verts() can move them to one place. */
template <typename Pos> bool join_points(CornerWay &way, std::vector<Pos> &at)
{
  std::vector<uint32_t> place, now;
  for (const Pos &p : at) {
    place.push_back(uint32_t(std::find(at.begin(), at.end(), p) - at.begin()));
  }
  if (!join_points(way, place, now)) {
    return false;
  }
  for (uint32_t i = 0; i < at.size(); i++) {
    at[now[i]] = at[i]; /* now[i] is at most i */
  }
  at.resize(way.points.size());
  return true;
}

} // namespace ubertopo::ops::chamfer_detail
