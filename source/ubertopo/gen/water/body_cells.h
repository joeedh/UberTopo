#pragma once

/* Which cells of a grid the body of water has, in which pieces, and how deep its bed lies
 * (docs/plans/2026-12-30-water/stage-2-body.md and stage-3-rivers.md).
 *
 * - The grid has `steps` cells in each gap between two samples: the fine grid itself with kFine, and cells of 2 x 2
 *   fine ones with 2. Cells and nodes are numbered row by row from the south-west, over the whole terrain with its
 *   margin.
 * - A cell is wet if it has a wet node of the fine grid, also on its edge. The body has the wet cells and the ring of
 *   cells round them, which the bank hides.
 * - Where two cells would touch only at a corner, both others at that corner go in too, because a body can't go through
 *   one corner twice.
 * - Cells of lakes with one level can touch, and so can those of a river and the lake that it flows into (joined.h).
 *   They are one piece of water then.
 * - Between cells of other waters there is always a node that belongs to neither. */

#include "ubertopo/gen/water/fine_grid.h"
#include "ubertopo/gen/water/joined.h"

namespace ubertopo::water {

/** The size of a block of faces, in gaps between samples: that of terrain.body, unless it is told another one. Blocks
 * start in the south-western corner of the tile. The last ones are smaller if the tile isn't a whole number of them. */
inline constexpr int kBodyBlock = 10;
/** How far the bed lies below the ground and below the water, in steps: 10 cm. */
inline constexpr double kBedBelow = 0.1 * terrain::kSteps;

/** Two waters that aren't one, whose cells have no free node between them. */
struct CellConflict {
  /** Places in sources(), counted from 1. */
  int a = 0, b = 0;
  /** A cell beside both. */
  int row = 0, column = 0;
};

class BodyCells {
public:
  /** Faces of the surface and of the bed that lie on top of each other: cells of one block that hang together. */
  struct Part {
    /** The part's owner: among the lakes and rivers that have cells in the part, the one with the smallest id. */
    int source = 0;
    int block_row = 0, block_column = 0;
    /** Counts the parts of this source in this block, and all parts there, in the order of their first cells. */
    int number = 0, number_in_block = 0;
    int piece = 0;
    /** Where its cells are in cells(). */
    int first = 0, count = 0;
  };
  /** Cells that hang together: a space of the body. */
  struct Piece {
    int source = 0;
    /** Counts the pieces of this source in the order of their first cells. The edge of the tile can cut a lake into
     * several. */
    int number = 0;
  };

  /** False if two waters are too close, and then @p conflict describes the clash. If waters clash at several places,
   * @p conflict reports the first place found, and repeated calls report the same place. */
  bool make(const Water &water, int steps, CellConflict &conflict);

  int steps() const
  {
    return steps_;
  }
  /** Of the whole grid. */
  int rows() const
  {
    return rows_;
  }
  int columns() const
  {
    return columns_;
  }
  int node_columns() const
  {
    return columns_ + 1;
  }
  /** Where the tile begins, in cells. It is as wide on all sides. */
  int margin() const
  {
    return margin_;
  }
  /** The part that has the cell, or -1. A cell outside the grid or the tile has none. */
  int part(int row, int column) const
  {
    return row >= 0 && column >= 0 && row < rows_ && column < columns_ ? part_[row * columns_ + column] : -1;
  }
  bool has(int row, int column) const
  {
    return part(row, column) >= 0;
  }
  /** Whether the line of the grid with this number, along x or y, is one between blocks. */
  bool is_block_line(int line) const
  {
    return (line - margin_) % (kBodyBlock * steps_) == 0;
  }

  const Vector<Part> &parts() const
  {
    return parts_;
  }
  const Vector<Piece> &pieces() const
  {
    return pieces_;
  }
  /** The numbers of the cells, part by part, and ascending in each. */
  const Vector<int> &cells() const
  {
    return cells_;
  }
  /** Whether the surface over a part is level. All of a piece is, or none of it. */
  bool is_level(const Part &part) const
  {
    return joined_.is_level[part.source - 1];
  }
  bool has_rivers() const
  {
    return joined_.has_rivers;
  }

private:
  bool find_wet(const Water &water, CellConflict &conflict);
  bool add_ring(CellConflict &conflict);
  bool fill_corners(CellConflict &conflict);
  bool find_close(CellConflict &conflict) const;
  void find_pieces();
  void find_parts();

  /* The source with the smaller id. False if both have cells and aren't one water. */
  bool join(int a, int b, int &out) const;

  int steps_ = 0, rows_ = 0, columns_ = 0, margin_ = 0;
  /* by source, from 1: the place of its id among all ids, and the number of its water */
  Vector<int> rank_, water_;
  bool several_waters_ = false;
  JoinedWaters joined_;
  /* by cell: 0 or the source, whether it is wet, its piece and its part */
  Vector<uint16_t> source_;
  Vector<uint8_t> wet_;
  Vector<int> piece_, part_;
  Vector<Part> parts_;
  Vector<Piece> pieces_;
  Vector<int> cells_;
};

/** The bed below the cells, as heights at the nodes of their grid, which is cut off beside them. It has what the smooth
 * surface needs in every cell of the body, and there it is at least kBedBelow below the water.
 *
 * With a river, @p surface gets the surface of the water at the same nodes, for the parts where it isn't level. Without
 * one it stays as it is.
 *
 * Null, or why there is none. */
const char *make_bed(const terrain::Terrain &terrain, const Water &water, const BodyCells &cells,
                     curves::Heightfield &bed, curves::Heightfield &surface);

} // namespace ubertopo::water
