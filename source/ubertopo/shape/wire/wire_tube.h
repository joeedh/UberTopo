#pragma once

/* The thin tube that stands for a wire in a picture (docs/plans/2026-12-26-wires-as-copies.md, "The tube").
 *
 * - The tube starts at the origin and is in metres. Wires that differ only by where they start share it.
 * - It has six sides and closed, flat ends. Its corners are a wire's radius from the middle line, so seen from the side
 *   it is between 87% and 100% as wide as the wire.
 * - The middle line follows the wire's catenary in straight pieces that are equally long in plan, to about half of the
 *   radius. So the tube overlaps the real wire everywhere.
 *   - The error is at most 0.7 of the radius if the parameter `a` is at least four radii. Sharper bends are off by
 *     more, and can fold the tube over itself. No real wire is like that.
 *   - Only kMostTubePieces are made. For a 1 cm radius, the piece limit takes effect only at sags above about 330 m. */

#include "ubertopo/ident/id.h"
#include "ubertopo/spatial/box.h"

#include "litestl/util/vector.h"

#include <cstdint>

namespace ubertopo::shape {

using litestl::util::Vector;

/** Goes into the key of a tube. It has to change when the same shape gives other triangles: hosts keep the triangles
 * by their key. */
inline constexpr uint32_t kWireTubeVersion = 1;
inline constexpr int kTubeSides = 6;
inline constexpr int kMostTubePieces = 256;

/** All that a tube is made from. */
struct TubeShape {
  /** From the start to the end of the wire, in steps of 2^-13 m. */
  double to[3] = {0, 0, 0};
  /** The number a of the catenary, in steps (curves/catenary.h). */
  double a = 0;
  /** In metres. */
  double radius = 0;
};
/** Equal shapes have equal keys, and other shapes have others. */
ident::PersistentId tube_key(const TubeShape &shape);

/** Triangles, whose front is outside. Each corner has one normal: around the middle line on the sides, and along it on
 * the ends, which have vertices of their own. */
struct TubeMesh {
  /** Three for each vertex, and three for each triangle. The normals have length 1. */
  Vector<float> positions, normals;
  Vector<uint32_t> indices;

  uint32_t vertex_count() const
  {
    return uint32_t(positions.size() / 3);
  }
};
/** Replaces what @p out has, and keeps its memory. The same shape gives the same bytes on every machine. False, and an
 * empty mesh, if no wire has this shape or if it doesn't fit into floats. */
bool make_tube(const TubeShape &shape, TubeMesh &out);
/** Exactly around the vertices that make_tube() gives, without making them all. False, and an empty box, as there. */
bool tube_box(const TubeShape &shape, spatial::Box &out);

} // namespace ubertopo::shape
