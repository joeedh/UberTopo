#pragma once

/* Where a path crosses the tile of a terrain, for the ops that build along it (docs/plans/2026-12-25-terrain-and-road/
 * ops.md). */

#include "ubertopo/gen/terrain/terrain.h"
#include "ubertopo/shape/path/measured.h"

namespace ubertopo::terrain {

/** How far the tile goes from its middle, in metres. */
struct HalfTile {
  double x = 0, y = 0;
};
HalfTile half_tile(const Terrain &terrain);
/** The same in steps. It is a whole number, rounded towards the middle, and exactly where the sides of terrain.body
 * are. */
HalfTile half_tile_steps(const Terrain &terrain);

/** `412.35 m`, for a message. */
void append_metres(string &out, double metres);

/** Places on a path, as distances from its start in metres. */
struct Crossing {
  double enter = 0, leave = 0;
};

/** The one part of the path that lies in the tile. It touches the edge of the tile only at its two ends, or comes back to
 * it without leaving.
 *
 * False, with a reason, if the path is closed, begins or ends inside the tile, never enters it, enters it more than once,
 * or runs along its edge. A path that only touches the edge from outside never enters. One that begins on the edge
 * enters there. The reason is written for the user, so an op only puts its name before it. */
bool find_crossing(const Terrain &terrain, const shape::Measured &along, Crossing &out, string &why);

/** The op ground.follow: the curve with a profile of heights `above` the ground, at equal distances of at most
 * `spacing` metres from where it enters the tile to where it leaves. The grade at each is that of the ground over half a
 * gap on both sides, and beyond the tile it stays that of the edge. */
void ground_follow(proc::OpCall &call);

/** The op ground.drape: the corners of a line of straight pieces, and more points between them, at most `step` metres
 * apart, each `above` the ground. The corners keep their keys and ids. The third point after the corner `nw` is called
 * `nw~3`. All of the line has to be in the tile. */
void ground_drape(proc::OpCall &call);

} // namespace ubertopo::terrain
