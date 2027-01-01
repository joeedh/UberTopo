#pragma once

/* Where water meets the ground, for the sizes of waters and for questions about places.
 *
 * The fine grid says which water is connected, and here its cells at the shore are divided again, into 8 x 8 parts. The
 * smooth surface of the ground is read at all their corners, and in each part the shore is a straight line. With
 * samples 5 m apart a part is 16 cm wide.
 *
 * - A cell is divided if the ground could reach the lake's level in it, also between its corners. All other cells are
 *   surely wet or surely dry.
 * - The surface of a river falls, and so does that of a lake that it flows into (joined.h). There the ground is measured
 *   from the water's surface, and the level is 0. The ground minus the water is a smooth surface of the same kind.
 * - Water gets from corner to corner of the parts too, but only in the wet cells of the fine grid and the ring of cells
 *   round them. Ground below the level that it can't get to stays dry. */

#include "ubertopo/gen/water/fine_grid.h"
#include "ubertopo/gen/water/joined.h"
#include "ubertopo/shape/scatter/level_line.h"

namespace ubertopo::water {

/** The most cells at a shore, so that a terrain that is level with its water can't take all memory. They take up to
 * 170 MB. */
inline constexpr int kMostShoreCells = 1 << 20;

struct LakeSize {
  /** In m2 and m3, in the tile without its margin. */
  double area = 0, volume = 0;
  /** In metres. */
  double deepest = 0;
};

/** What water.at says about a place. */
struct WaterPlace {
  /** The lake at the place, or 0 if it is dry. */
  int source = 0;
  /** From the surface down to the ground, in metres. 0 if it is dry. */
  double depth = 0;
  /** The height of the water, in metres: the level of the lake at the place or beside it, and farther away that of the
   * surface through Water::surface(). */
  double surface = 0;
};

class Shore {
public:
  /** @p terrain and @p water have to outlive the Shore, and @p water has to belong to @p terrain (Water::ground). */
  Shore(const terrain::Terrain &terrain, const Water &water);

  /** Whether there are more than kMostShoreCells. Nothing else may be called then. */
  bool is_too_long() const
  {
    return too_long_;
  }
  /** A place on the samples, in steps. */
  WaterPlace at(double x, double y) const;
  /** Lines along the shore, in metres and in no useful order. Where the water ends at the edge of the samples there is no
   * shore. */
  void lines(Vector<shape::LevelLine> &out) const;
  /** For each of the water's sources. */
  Vector<LakeSize> sizes() const;

private:
  static constexpr int kSide = kParts + 1;
  /* A part's corner holds the mark of a lake or one of two values: kDry for a corner above the level, and kOther for a
   * corner below the level that the lake can't reach. */
  static constexpr uint16_t kDry = 0, kOther = 0xffff;
  struct Cell {
    /* row * cell columns + column */
    int cell = 0;
    int source = 0;
    uint16_t corners[kSide * kSide];
  };
  struct Part;

  void find_cells();
  void spread();
  /* The place of a cell in cells_, or -1. */
  int find(int row, int column) const;
  /* The lake that has a node within a cell and the ring round it, or 0. */
  int source_near(int row, int column) const;
  bool is_level(int source) const
  {
    return joined_.is_level[source - 1];
  }
  double level(int source) const
  {
    return is_level(source) ? levels_[source - 1] : 0;
  }
  /* The ground that has to be compared with this level. */
  const FineGround &ground(int source) const
  {
    return is_level(source) ? ground_ : over_water_;
  }
  const curves::Heightfield &field(int source) const
  {
    return is_level(source) ? terrain_->field() : over_water_field_;
  }
  /* A deep place, in steps. */
  struct Deepest {
    double depth = 0, x = 0, y = 0;
  };
  /* Calls @p visit(source, row, column) for the wet nodes in the tile that aren't above one of their eight neighbours
   * in the same lake. */
  template <typename Visit> void each_lowest_node(Visit &&visit) const;
  /* From a place to the lowest one near it, in the tile, with steps that get smaller. */
  Deepest go_down(int source, double x, double y) const;
  Part part(const Cell &cell, const double heights[kSide][kSide], int row, int column) const;

  const terrain::Terrain *terrain_;
  const Water *water_;
  JoinedWaters joined_;
  FineGround ground_;
  /* the ground minus the water; without a river just the ground, and not used */
  curves::Heightfield over_water_field_;
  FineGround over_water_;
  int rows_, columns_; /* cells of the fine grid */
  Vector<double> levels_; /* in steps */
  bool too_long_ = false;
  /* those that are divided, in the order of their numbers, and the first one of each row */
  Vector<Cell> cells_;
  Vector<int> row_starts_;
};

} // namespace ubertopo::water
