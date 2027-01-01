#pragma once

/** \file
 * From a model to the triangles of its surface, by manifold dual contouring on equal cells
 * (docs/plans/2026-12-30-implicit-mesher.md). */

#include <cstdint>

#include "ubertopo/implicit/eval/graph.h"
#include "ubertopo/implicit/mesh/pieces.h"
#include "ubertopo/implicit/mesh/triangle_mesh.h"

namespace ubertopo::implicit {

struct MeshOptions {
  double lo[3], hi[3]; /* the space of the model, in its units. What reaches out of it is cut off */
  double cell = 0;     /* the edge of a cell, in the model's units */
  double meters_per_unit = 1;
  int threads = 1; /* at most 256 are used. The result doesn't depend on it */
  int64_t most_triangles = 1'000'000; /* less than 2 counts as 2 */
  /** A place where the formula gives no number counts as outside, instead of being a fault. For a model with such places
   * that is to be looked at: see the last parameter of make_mesh(). */
  bool missing_is_outside = false;
  bool find_small = true; /* fills MeshReport::small_places, which can take 40 % of all the time */
};

/** Where something may be missing because it is smaller than a cell. This finds small things apart from the rest, and
 * holes in walls only if the wall is thicker than a cell. */
struct SmallPlaces {
  static constexpr int kMostListed = 20;
  /** A box around cells that touch each other, in the model's units. */
  struct Place {
    double lo[3], hi[3];
  };
  util::Vector<Place> largest; /* the one with the most cells first */
  int64_t count = 0;        /* also those that aren't listed */
  bool searched_all = true; /* false: there were too many cells to look at, so the list has only a part */
};

struct MeshReport {
  /** The surface reached the border of its space and was closed there. */
  bool cut_off_at_box = false;
  /** Vertices that were moved by a step of the grid or more, or joined, because the rounding had made triangles meet. */
  uint32_t repairs = 0;
  /** Separate pieces that were left out. Most are bubbles: they are smaller than a cell and can't be where they are, or
   * the rounding made them flat. But the rounding can also make a wide plate flat, if it is thinner than about a step of
   * the grid (0.12 mm). So the box around the widest piece is given, in the model's units. */
  uint32_t dropped_pieces = 0;
  SmallPlaces::Place widest_dropped = {};
  /** Two parts were combined by a calculation that is no union or cut, so the name there is a guess: the first one. The
   * first such place, in the model's units. */
  bool unclear_owner = false;
  double unclear_at[3] = {};
  SmallPlaces small_places;
};

struct MeshFault {
  enum class Kind : uint8_t {
    none,
    empty_space, /* hi isn't above lo on each axis, or a number of the space isn't finite */
    cell_too_small,
    cell_too_large,
    too_far, /* from the origin, for the grid of a body */
    grid_too_large,
    too_many_blocks,
    too_many_triangles,
    nothing_there,
    not_a_number,
    cant_be_repaired,
    solid_in_solid,
    hollow_in_hollow,
    hollow_in_nothing,
    nothing_left,
  };
  Kind kind = Kind::none;
  /** The place, in the model's units, for the kinds from nothing_there on. */
  double at[3] = {};
  /** cant_be_repaired: faults near the place. nothing_there: MeshReport::small_places.count, and the place is that of
   * the largest one. If it is 0, there is none. */
  int64_t count = 0;
  double cell = 0; /* about the smallest that would fit, in the model's units. Only for too_many_triangles */

  explicit operator bool() const
  {
    return kind != Kind::none;
  }
  bool operator==(const MeshFault &) const = default;
  /** One sentence for the user, without the numbers above. */
  const char *message() const;
};

/** The surface of @p model as a mesh on the grid of a body: closed, manifold, without triangles that meet wrongly, and
 * with solids and hollows that alternate from outside to inside. False if there is a fault. Then the mesh is empty, but
 * the report can have small places.
 *
 * @p faulty: for showing a model with a fault. It gets a 1 for each triangle to look at and a 0 for each other one, and
 * the mesh isn't empty if the fault is one of cant_be_repaired, solid_in_solid, hollow_in_hollow and hollow_in_nothing.
 * The triangles to look at are those of the fault (clean.h), and with MeshOptions::missing_is_outside also those beside
 * places without a number. */
bool make_mesh(const Model &model, const MeshOptions &options, TriangleMesh &mesh, Pieces &pieces, MeshReport &report,
               MeshFault &fault, util::Vector<uint8_t> *faulty = nullptr);

/** Its first part, before the rounding: steps 1 to 4 of the plan. Fills only MeshReport::cut_off_at_box.
 *
 * The coordinates of the vertices are in cells from grid_origin() (divide.h). No triangle has an owner yet.
 * @p safe gets the vertices and corners of the same mesh with each vertex in its cell (contour.h). */
bool make_contour(const Model &model, const MeshOptions &options, ContourMesh &mesh, ContourMesh &safe,
                  MeshReport &report, MeshFault &fault);

} // namespace ubertopo::implicit
