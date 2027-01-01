#pragma once

/* The faces of a PlacedMesh by what names them, and what is known of one: its class, its material, its area
 * (docs/plans/2026-12-24-generated-output.md, section 6). A face is named by two ids, that of its placement and its own
 * in the body. Both stay when a later run makes the same face again, and its number in the picture may not. */

#include "ubertopo/shape/draw/placed_mesh.h"

#include <string_view>

namespace ubertopo::shape {

/**
 * Finds the faces of a mesh by their ids. It keeps a list of the placements, sorted by id, and for each different body
 * a list of its rows, sorted by the ids of the faces, because topo::freeze() orders the rows by place. A line of 1,000
 * equal poles needs only one such list of rows.
 *
 * **Two faces can have the same two ids:** if a mesh is made of several outputs that have one placement at two places
 * or with two bodies, or of several bodies that aren't placed, whose placement is the null id. They are told apart by a
 * count, `nth`, in the order of their numbers. That order is all that names them, so nothing should store it.
 */
class PlacedFaces {
public:
  /** @p mesh has to live as long as this. */
  explicit PlacedFaces(const PlacedMesh &mesh);

  struct Found {
    /** How many faces have the ids. */
    uint32_t count = 0;
    /** The number in the picture of the face that was asked for. PlacedMesh::kNoFace if there is none. */
    uint32_t number = PlacedMesh::kNoFace;
  };
  /** O(log placements + log faces of the body), for each placement with the id. */
  Found find(ident::PersistentId placement, ident::PersistentId face, uint32_t nth = 0) const;
  /** How many faces with a smaller number have the same ids as the face with this number. 0 for no face. */
  uint32_t nth(uint32_t number) const;

  /** An estimate of its memory. */
  int64_t bytes() const;

private:
  struct Place {
    ident::PersistentId id;
    /** In PlacedMesh::placements. */
    uint32_t at = 0;
    /** In rows_. */
    uint32_t body = 0;
  };
  /** f(number) for each face with the ids, by number, until it gives false. */
  template <typename F> void for_each(ident::PersistentId placement, ident::PersistentId face, F &&f) const;

  const PlacedMesh *mesh_;
  /** Sorted by the id, and then by the place. */
  Vector<Place, 1> places_;
  /** The rows of each different body, sorted by the ids of the faces. */
  Vector<Vector<uint32_t>, 1> rows_;
};

/** What is known of a face. */
struct FaceFacts {
  /** What the face is, such as `wall`. Empty if nobody stated it. The mesh keeps both texts. */
  std::string_view name;
  /** The face's own material, or else that of its placement. Empty if there is neither. */
  std::string_view material;
  /** In square metres, without its holes, in the size in which the body stands there. From the exact corners. For a
   * face that is not quite flat, the value is the area projected along `normal`. Of a face with a curved surface or
   * edge it is the sum of its triangles, as drawn. */
  double area = 0;
  /** In metres: what the body states, times the size of its placement. A number that a later step can use, and nothing
   * in the shape. 0 if nobody stated it. */
  double thickness = 0;
  /** Of length 1, in the space of the mesh, to the front of the face. The bottom of an extruded block has its front up,
   * also if the block is solid and the bottom is drawn from below (TurnedFaces). A mean, if the face is curved. All 0 if
   * the face has no area. */
  double normal[3] = {0, 0, 0};
};
/** Of the face with this number in the picture, also if it isn't drawn. Nothing for a number that no face has. It walks
 * the corners of the face, or its triangles. */
FaceFacts face_facts(const PlacedMesh &mesh, uint32_t number);

} // namespace ubertopo::shape
