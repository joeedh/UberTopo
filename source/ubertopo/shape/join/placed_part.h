#pragma once

/* A body on the grid where an instance puts it, and which of several such bodies touch (body.realize, in realize.cc;
 * docs/plans/2026-12-24-barriers-and-power-lines/ops.md). The computation uses only whole grid steps, so every answer
 * is exact. */

#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/shape/body/body.h"

#include <span>

namespace ubertopo::shape {

/** A place in steps (units.h). */
struct GridPoint {
  int64_t x[3] = {0, 0, 0};
};

/** A box with its sides. A new one holds nothing, and touches nothing. */
struct GridBox {
  int64_t lo[3] = {INT64_MAX, INT64_MAX, INT64_MAX};
  int64_t hi[3] = {INT64_MIN, INT64_MIN, INT64_MIN};

  void add(const GridPoint &p);
  void add(const GridBox &b);
  bool holds(const GridPoint &p) const;
  /** Boxes that share only a point touch too. */
  bool touches(const GridBox &b) const;
};

/** Holds the properties of a body that do not depend on its placement. */
struct PartFaces {
  BodyParts parts;
  /** By face, with one more at the end: where its loops and its corners start. */
  Vector<uint32_t> first_loop, first_corner;
  /** Maps each face index to the piece of the body that contains the face. Faces that share a point are in one
   * piece. */
  Vector<uint32_t> piece_of;
  /** By piece: one of its points. */
  Vector<uint32_t> point_of;
  /** Whether a face has neither a filled space nor an unknown one on its sides: a sheet, or a wall between rooms. */
  bool thin = false;

  PartFaces() = default;
  /** @p parts are those of a body without wires. */
  explicit PartFaces(BodyParts parts);
};

/** Such a body with its points where an instance has them. */
struct PlacedPart {
  /** Has to stay. */
  const PartFaces *own = nullptr;
  /** Left and right are swapped, so the loops of the faces have to run the other way round. */
  bool mirrored = false;
  /** Quarter turns keep all distances. After any other turn, and in any size but 1, each point was rounded by itself. */
  bool exact = true;
  /** By place in BodyParts::vertices. */
  Vector<GridPoint> at;
  /** By face, and of all. */
  Vector<GridBox> boxes;
  GridBox box;
};

/** Puts @p own where @p m says. If @p m only turns by quarters or swaps sides, only the shift is rounded. Otherwise
 * each point is, also if @p m has a size other than 1 in it. False if a point would be more than 8,192 m from the
 * origin along an axis, in the size that it gets. */
bool place_part(const PartFaces &own, const proc::FrameMatrix &m, bool mirrored, PlacedPart &out);
/** The same without moving it. */
void keep_part(const PartFaces &own, PlacedPart &out);

/** What build_body() takes to make the body there. All faces have the first class and the first material, which are
 * empty, and the columns that a graph has added are left out. The ids and draw keys are the part's own. */
BodyParts placed_parts(const PlacedPart &part);

/** The space of @p part in which @p p is; the null id outside. @p p must lie outside the bounding box of every face of
 * @p part. */
ident::PersistentId space_at(const PlacedPart &part, const GridPoint &p);

/** Whether the box of a face of one touches that of a face of the other, or a piece of one lies in a space of the
 * other. */
bool parts_meet(const PlacedPart &a, const PlacedPart &b);

/** Puts parts that meet into one group, also if they meet only through others. By part: the first one of its group. */
Vector<int> find_groups(std::span<const PlacedPart> parts);

} // namespace ubertopo::shape
