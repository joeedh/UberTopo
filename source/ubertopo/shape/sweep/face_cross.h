#pragma once

/* Whether faces that a maker has cross each other, for the ops that bend faces: body.finish only finds that with
 * `check` = full. Exact. */

#include "ubertopo/shape/faces/shape_maker.h"

#include <array>

namespace ubertopo::shape {

/** Three numbers of points. */
using FaceTriangle = std::array<int, 3>;

/** The triangles that a body has for this face: the same ones that body.finish checks and that are drawn. False if it
 * can't be filled, which body.finish refuses. */
bool face_triangles(const ShapeMaker &maker, const FaceLoops &loops, Vector<FaceTriangle> &out);

/** Whether two faces meet in more than the points and edges that they share. Points are the same if their numbers are.
 * Edges that only one of the faces has mustn't join two points of the other. */
bool faces_cross(const ShapeMaker &maker, const Vector<FaceTriangle> &a, const Vector<FaceTriangle> &b);

} // namespace ubertopo::shape
