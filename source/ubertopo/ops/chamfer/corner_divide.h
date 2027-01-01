#pragma once

/** \file
 * Inside the corner solver: gives each face its own outline again, after faces in one plane were solved as one. */

#include "ubertopo/ops/chamfer/corner_search.h"

namespace ubertopo::ops::corner_detail {

/**
 * Cuts joined regions until each has one member. A cut is the shortest segment between corners of two different parts of
 * the outline that lies inside. There always is one: slide the shortest connection of the two parts along their sides
 * until it is held by a corner at both ends. Each part has a corner, so the sides are never followed to infinity.
 *
 * The cuts end at corners that are there already, so no other face changes. @p length grows by the length of the cuts.
 * False if a cut isn't found, which would be a mistake in the solver.
 */
bool cut_joined(const Ring &ring, const Points &points, Vector<Region> &regions, double &length);

/** The outline of one face or chamfer of the input, or of the end face. */
struct Piece {
  CornerPlane name;
  /** The index in the input's faces or edges, or -1 for the end face. */
  int source = 0;
  Chain chain;
};

/**
 * Divides the regions of groups of neighbouring faces along the edges between them. Such an edge comes in along its old
 * line.
 *
 * - It ends where it meets the outline, or at the vertex, if the vertex is still on the outline.
 * - In the middle of a straight edge, it ends in a corner of the outline if it misses that corner by no more than rounding.
 *   Otherwise a face too narrow for the rounding could be left between the two.
 * - If the vertex is now inside the face and one edge gets there, the edge goes straight on until it meets the
 *   outline.
 * - If several get there, or a single one would go on forever, the vertex stays and they end at it. The shortest segment
 *   from there to a corner of the outline divides the first of the faces from the last.
 *
 * An edge that ends on a side adds the end point to the face across that side as well, even if that face is one of
 * @p more.
 */
bool divide_groups(const Ring &ring, Points &points, const Vector<Region> &regions, const Vector<Piece> &more,
                   Vector<Piece> &out);

} // namespace ubertopo::ops::corner_detail
