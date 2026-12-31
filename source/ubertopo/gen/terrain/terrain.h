#pragma once

/* The value type `terrain`: a grid of heights with its spacing (docs/design/procedural-terrain.md; plan
 * 2026-12-25-terrain-and-road, stage 3). It is a run part: no coredcc (DEC-027).
 *
 * The ground between the samples is a smooth surface that goes through all of them, a `heightfield` of curves/. A
 * terrain holds that surface once, in steps of 2^-13 m as bodies need it, and every op that gets the terrain reads the
 * same one.
 *
 * The tile has a space of its own with the origin in its middle, x to the east, y to the north and z up. A row of
 * samples goes along x, and the first row is the southernmost. `margin` samples on each side belong to the surface but
 * not to the tile. */

#include "ubertopo/curves/heightfield.h"
#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::terrain {

using litestl::util::string;
using litestl::util::Vector;

inline constexpr const char *kTerrainType = "terrain";
/** The type of a grid of heights, in metres. Only the parameter of terrain.grid has it. */
inline constexpr const char *kHeightGridType = "height_grid";

/** The largest size of a coordinate in metres, as a body can't have a larger one. */
inline constexpr double kMostMetres = 8192;
/** The least distance of two samples, in metres. */
inline constexpr double kLeastSpacing = 0.1;
/** The fewest rows and columns, those of the margin included. */
inline constexpr int kLeastSamples = 4;
/** Steps in a metre: the unit of a body's coordinates. */
inline constexpr double kSteps = 0x1p13;

/** The value. Only make_terrain() makes one. */
class Terrain : public proc::Object {
public:
  Terrain(curves::Heightfield field, int margin) : field_(std::move(field)), margin_(margin) {}

  /** The surface with its margin. x, y and heights are in steps. */
  const curves::Heightfield &field() const
  {
    return field_;
  }
  int rows() const
  {
    return int(field_.ny);
  }
  int columns() const
  {
    return int(field_.nx);
  }
  int margin() const
  {
    return margin_;
  }
  /** How many gaps between samples the tile has from south to north. */
  int cell_rows() const
  {
    return rows() - 1 - 2 * margin_;
  }
  /** And from west to east. */
  int cell_columns() const
  {
    return columns() - 1 - 2 * margin_;
  }
  /** In metres. It is what the op got, to the nearest 2^-30 m. */
  double spacing() const
  {
    return field_.h / kSteps;
  }

private:
  curves::Heightfield field_;
  int margin_ = 0;
};

/** A terrain from rows x columns heights in metres, row by row. The spacing is rounded to 2^-30 m, so that the place of
 * every sample is exact. Null, with a reason, if something is beyond the limits above, or if the margin leaves no
 * tile. */
proc::ObjectPtr make_terrain(int rows, int columns, const double *heights, double spacing, int64_t margin, string &why);

/** A terrain has no ids. */
proc::TypeFns terrain_fns();

/** Adds the types `terrain` and `height_grid`, and the ops terrain.grid, terrain.body, ground.height and
 * ground.follow, terrain.level, terrain.level_along, ground.drape, ground.descend and terrain.basin. The table needs the
 * types `coll`, `column`, `frame`, `profile`, `body` and `curve` first (shape::add_all_ops()). */
bool add_terrain_ops(proc::OpTable &table, string &why);

} // namespace ubertopo::terrain
