#pragma once

/* The body of the water on a tile: what water.body makes (docs/plans/2026-12-30-water/stage-2-body.md and
 * stage-3-rivers.md).
 *
 * - Its cells are those of BodyCells. Seen from above, the outline of the body follows the lines of their grid.
 * - The surface and the bed are cut into the blocks of terrain.body. The bed is a smooth surface through heights at the
 *   nodes of the grid. The surface of a lake is flat. That of a river, and of a lake that it flows into, is a smooth
 *   surface through the heights of the water at the same nodes.
 * - Upright sides join them, one for each straight piece of the outline between two corners of faces.
 * - At the edge of the tile the body ends kEndInside before the sides of the ground.
 * - Every piece of water is a solid space. */

#include "ubertopo/gen/water/body_cells.h"
#include "ubertopo/shape/body/body.h"

namespace ubertopo::water {

/** The classes of the faces, sorted as a body has them. */
inline constexpr const char *kSurfaceClass = "water";
inline constexpr const char *kBedClass = "water_bed";
inline constexpr const char *kSideClass = "water_side";
/** How far inside the edge of the tile the water ends, in steps: 1/256 m, about 4 mm. In one plane with the side of the
 * ground, the part of its end that is in the ground would flicker. */
inline constexpr double kEndInside = terrain::kSteps / 256;

/** The ids of the elements, for water_parts(). Nodes and lines of the grid count from the south-western corner of the
 * tile in gaps of the fine grid, whatever the size of the cells is. */
class WaterIds {
public:
  virtual ~WaterIds() = default;
  /** The face on top of a part of a lake or a river, and the one below it. */
  virtual ident::PersistentId surface(ident::PersistentId source, const BodyCells::Part &part) = 0;
  virtual ident::PersistentId bed(ident::PersistentId source, const BodyCells::Part &part) = 0;
  /** The side that begins at a node and goes to the east or to the north. */
  virtual ident::PersistentId side(int row, int column, bool north) = 0;
  /** The corners at a node, on the surface and on the bed. */
  virtual ident::PersistentId corner(int row, int column) = 0;
  virtual ident::PersistentId low_corner(int row, int column) = 0;
  virtual ident::PersistentId space(ident::PersistentId source, int number) = 0;
};

/** The edges and corners of a body, as nodes of the grid of its cells. */
struct WaterLines {
  /** A straight line between two corners, from the west to the east or from the south to the north. */
  struct Line {
    int from = 0, to = 0;
    /** The part on the left of the line and that on its right, or -1. A line with only one of them has a side. */
    int left = -1, right = -1;
  };
  /** By node: the number of the corner, or -1. */
  Vector<int> corner;
  /** By corner: its node. */
  Vector<int> nodes;
  Vector<Line> lines;
  int sides = 0;

  /** How many elements the body has that need an id. */
  int64_t count(const BodyCells &cells) const
  {
    return 2 * int64_t(nodes.size()) + 2 * int64_t(cells.parts().size()) + sides + int64_t(cells.pieces().size());
  }
};
WaterLines find_lines(const BodyCells &cells);

/** The parts of the body. The faces are the surface and the bed of each part of the water in turn, and then the sides.
 * False, with a reason, if it would go out of the space of a body. */
bool water_parts(const terrain::Terrain &terrain, const Water &water, const BodyCells &cells, const WaterLines &lines,
                 const string &material, WaterIds &ids, shape::BodyParts &out, string &why);

} // namespace ubertopo::water
