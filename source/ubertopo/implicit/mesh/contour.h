#pragma once

/** \file
 * Crossing points, vertices and triangles. The mesher calls find_crossings() first, then those of cycles.h, then
 * the others. */

#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/implicit/mesh/divide.h"
#include "ubertopo/implicit/mesh/mesher.h"

namespace ubertopo::implicit {

/** Where the surface crosses a grid edge. */
struct Crossing {
  double t;         /* the place, from 0 at the lower end to 1 */
  double normal[3]; /* of length 1, pointing outward, or 0 if the slope is of no use */
  bool cut_off;     /* the space and not the model decides there */
};

struct Crossings {
  util::Vector<Block> blocks; /* those with a change of sign. The order depends only on their place */
  util::Vector<Crossing> all; /* numbered as in Block::crossing() */
  bool cut_off_at_box = false;
  /** The cubes with blocks that may hold surface, also if there is none (MeshFault::Kind::nothing_there). */
  util::Vector<int64_t> kept_cubes;
};

/** What all steps need. */
struct MeshInput {
  const Model &model;
  Space space;
  Grid grid;
  int threads = 1;
  int64_t most_blocks = 4'000'000; /* to be sampled. More only show that the formula has no useful bounds */
};

/** Steps 1 and 2. False if there is a fault. */
bool find_crossings(const MeshInput &input, int64_t most_triangles, Crossings &crossings, MeshFault &fault);

/** Step 8. Fills the owners, which must have the right size already. False if a point's owner is only a guess, because two
 * parts were combined by a calculation; @p at gets the first such place. */
bool find_triangle_owners(const MeshInput &input, const Crossings &crossings, util::Vector<int32_t> &owner,
                          double (&at)[3]);

/** Step 3. Fills the vertices and their keys, which must have the right size already. */
void place_vertices(const MeshInput &input, const Crossings &crossings, const BlockMap &map, ContourMesh &mesh);

/** Step 4. Fills the corners and the triangles' keys, which must have the right size already. */
void make_triangles(const MeshInput &input, const Crossings &crossings, const BlockMap &map, ContourMesh &mesh);

/** Solves m y = r for the nearest y to 0, and leaves out the directions in which the planes of m hardly say anything:
 * the eigenvalues below 0.05 of the largest. @p m is symmetric, without negative eigenvalues. */
void solve_planes(const double (&m)[3][3], const double (&r)[3], double (&y)[3]);

} // namespace ubertopo::implicit
