#pragma once

/** \file
 * Which sides of a cell belong to one vertex.
 *
 * The surface crosses the border of a cell in closed cycles, and each cycle gets a vertex. On a face with one pair of
 * crossed sides a cycle goes from one to the other. If all four sides are crossed there are two ways to pair them. Both
 * cells at the face must choose the same one, or the surface isn't closed.
 *
 * Usually the two inside corners of such a face are kept apart. In 36 of the 256 cases of signs one cycle then passes
 * the face twice. If it does so in both cells, two quads share two vertices without being neighbors, and the surface
 * isn't manifold. So the face's inside corners are joined instead, in both cells. */

#include <cstdint>

#include "ubertopo/implicit/mesh/divide.h"

namespace ubertopo::implicit {

inline constexpr int kMostCycles = 4; /* in a cell */

/** Sides of a cell are numbered 4 * axis + place, by the corner at their lower end. Faces are numbered 2 * axis, and 1
 * more for the upper one. */
struct CellSide {
  uint8_t axis;
  uint8_t corner;
};
inline constexpr CellSide kCellSides[12] = {{0, 0}, {0, 2}, {0, 4}, {0, 6}, {1, 0}, {1, 1},
                                            {1, 4}, {1, 5}, {2, 0}, {2, 1}, {2, 2}, {2, 3}};

/** The number of the side along @p axis, from corner @p u on the next axis and @p v on the one after it. */
inline int cell_side(int axis, int u, int v)
{
  return 4 * axis + (axis == 1 ? 2 * u + v : u + 2 * v);
}

struct CellCycles {
  int8_t cycle[12]; /* of each side, or -1 if its ends have the same sign. Numbered in the order of the sides */
  uint8_t count;
  uint8_t passed_twice; /* a bit for each face that one cycle passes twice */
};

/** For a cell with these corners inside, and these faces with joined inside corners. */
const CellCycles &cell_cycles(uint8_t signs, uint8_t joined);

/** Joins the inside corners of faces until no face is passed twice from both sides. Fills Block::joined.
 *
 * It always ends: a join gives both cells one more cycle, and no join is taken back (test_implicit_mesh goes through all
 * cases). The order doesn't matter, since a cell never has two such faces at once. */
void join_faces(util::Vector<Block> &blocks, const BlockMap &map);

/** Numbers the vertices, one for each cycle, in the order of blocks and cells. Fills Block::first_vertex and
 * Block::vertex, and returns their count. */
int32_t number_vertices(util::Vector<Block> &blocks);

} // namespace ubertopo::implicit
