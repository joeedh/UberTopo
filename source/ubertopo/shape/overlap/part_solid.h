#pragma once

/** \file
 * For part_overlaps.cc: everything that a body encloses as one solid, and the materials of the faces that two solids
 * cross. */

#include "ubertopo/shape/body/body.h"
#include "ubertopo/spatial/box.h"
#include "ubertopo/topo/query/overlap.h"
#include "ubertopo/topo/tess_cache.h"

#include <span>

namespace ubertopo::shape {

/** Everything in it follows from the body alone, so one is enough for all placements of a body. */
struct PartSolid {
  enum class State : uint8_t {
    Closed,
    /** It encloses nothing: a sheet, a building with an open window, or wires alone. */
    Open,
    /** A face of its boundary couldn't be split into triangles. */
    Broken,
  };
  State state = State::Open;
  bool has_faces = false;
  uint64_t wires = 0;
  /** In metres of the body. */
  spatial::Box box;
  /** For each triangle of a placed solid: the number of its face's material, as own_name() takes it. */
  Vector<uint32_t> own;

  /** Called once. @p body has to live as long as this. */
  void build(const Body &body);
  /** Only if it is Closed. */
  void place(const topo::Placement &at, topo::PlacedSolid &out) const;

private:
  topo::TessCache<geom::Lattice> triangles_;
  topo::SurfaceSet<geom::Lattice> boundary_;
};

/** A placed solid, and a number for the material of each of its triangles. */
struct PaintedSolid {
  const topo::PlacedSolid &solid;
  std::span<const int> paint;
  /** How many different numbers there are. */
  size_t paints = 0;
};
/** The materials of the faces of @p a that a face of @p b crosses, and the other way round, ascending and each once.
 * Both are empty, or neither is.
 *
 * Two triangles cross if an edge of one goes through the other, and each has corners on both sides of the other's plane
 * that are farther away than @p margin. So faces that lie in each other or only touch don't count, whichever way they
 * are rounded. Two triangles that share an edge in the other's plane, one on each side of it, count as one that goes
 * through it. Two solids that cross only where both have an edge in the same line are not noticed.
 *
 * Returns how many pairs of triangles it looked at. */
uint64_t find_crossed(const PaintedSolid &a, const PaintedSolid &b, double margin, Vector<int, 4> &of_a,
                      Vector<int, 4> &of_b);

} // namespace ubertopo::shape
