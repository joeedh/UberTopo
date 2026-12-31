#pragma once

/* Fits a road to a terrain: where the slopes beside it meet the ground, how the edge of the tile cuts it, and where its
 * faces end (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road"). It makes no faces. */

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/gen/terrain/terrain.h"
#include "ubertopo/shape/path/path.h"

namespace ubertopo::road {

/** A stretch that the road leaves out. In metres along the curve, from its first point. */
struct GapRow {
  string key;
  double from = 0, to = 0;
};

/** Lengths in metres. */
struct FitSettings {
  /** Metres to the side for each metre down (cut) or up (fill). 0 to 100. */
  double cut = 1.5, fill = 2;
  /** The least width of a slope, 0.1 to 100. */
  double verge = 1;
  /** The largest one, from `verge` to 200. */
  double limit = 40;
  /** The largest length of a face, 5 to 10000. */
  double step = 50;
  string material;
  /** In the order of their beginnings. Each key is there once, and isn't empty. */
  Vector<GapRow> gaps;
  /** Of the walls at the ends of the gaps. */
  string wall_material;
};

/** Why a road can't be made. */
struct FitFault {
  enum class About { Curve, Lanes, Terrain, Gaps } about = About::Curve;
  string text;
};

/** False, with the fault, if the road can't be made. All distances in a fault are along the curve, from its first
 * point. The settings have to be within their limits. */
bool fit_corridor(const terrain::Terrain &terrain, const shape::Path &path, const Lanes &lanes,
                  const FitSettings &settings, Corridor &out, FitFault &fault);

} // namespace ubertopo::road
