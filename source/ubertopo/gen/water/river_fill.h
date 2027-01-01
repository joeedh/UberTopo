#pragma once

/* What a river covers, and how high its water stands.
 *
 * - Across the river the water is level: a place has the height of the nearest place on the line. The smooth surface
 *   through the samples with these heights is the river's surface.
 * - The water goes from the line to every node of the fine grid that is below this surface, up to `reach` from the line.
 *   In the tile it has to end before that.
 * - Where the river flows into a lake, the lake's level counts from the first place of the line that isn't above it. If
 *   the line stays above the level, it counts from the first place where the lake is wider than `reach` on one side.
 *   Before that place the river takes over the nodes of the lake: the lake was filled on ground with the river's bed in
 *   it, so it goes some way up the bed.
 *
 * No result depends on the order in which nodes are visited. */

#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/water/river_line.h"
#include "ubertopo/gen/water/water.h"

namespace ubertopo::water {

/** At most this many metres of a river's surface may be off through a bend. */
inline constexpr double kMostJump = 0.1;
/** The highest step from a river down to its lake, in metres. */
inline constexpr double kMostStep = 0.5;

struct RiverFault {
  enum class Kind {
    None,
    /** The line rises, from `other` to `height`. */
    Rises,
    /** The line begins in `source`, or below the level of the lake that it ends in. */
    BeginsInWater,
    /** The end is in the tile, but not in a lake. */
    EndsOnLand,
    /** The end is in another river. */
    EndsInRiver,
    /** The line has the `height`, and the ground there is `other` high. */
    Dry,
    /** The water at the line has no node of the fine grid. */
    Narrow,
    /** The river is `height` high where it comes to its lake, whose level is `other`. */
    Step,
    /** The lake doesn't come up to the river, or only through a channel that has no node. */
    NotJoined,
    /** The river would cover all of its lake. */
    LakeGone,
    /** `source` is on the same ground. */
    Meets,
    /** The water has to be `height` lower to stay within reach. */
    TooFar,
    /** The water beside the line jumps by `height`. */
    Jumps,
    /** `source` is too close to `own` (the river, or a water that belongs to the river).
     * `height` holds the distance between the two in metres, and `other` the distance that is required. */
    TooClose,
  };
  Kind kind = Kind::None;
  /** Where, in metres. */
  double x = 0, y = 0;
  /** In metres. */
  double height = 0, other = 0;
  /** From 1. */
  int source = 0, own = 0;
  /** Which side of the river. */
  bool left = false;
};

struct RiverMade {
  /** Those of the earlier water, and the river as a new source after them. */
  Vector<uint16_t> marks;
  /** Water::surface(), in steps. */
  Vector<double> heights;
  /** The width at the widest place, in metres. */
  double widest = 0;
};

/** How far RiverLine has to look for a river with this reach. */
inline double river_search(const terrain::Terrain &terrain, double reach)
{
  return reach + 5 * terrain.spacing();
}

/** Fills the river. @p before may be null, and is a water on the same terrain. @p part is where the line is on the
 * samples. False, with what is wrong, if there can't be such a river. */
bool fill_river(const terrain::Terrain &terrain, const Water *before, const RiverLine &line, terrain::Crossing part,
                double reach, RiverMade &out, RiverFault &fault);

} // namespace ubertopo::water
