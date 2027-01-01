#pragma once

/* Where a path crosses the tile of a terrain, for the ops that build along it (docs/plans/2026-12-25-terrain-and-road/
 * ops.md), and the ops that follow the ground or dig into it. */

#include "ubertopo/gen/terrain/terrain.h"
#include "ubertopo/shape/path/measured.h"

namespace ubertopo::terrain {

/** How far the tile goes from its middle, in metres. */
struct HalfTile {
  double x = 0, y = 0;
};
HalfTile half_tile(const Terrain &terrain);
/** Half the tile's size in steps, as whole numbers rounded towards the middle. The values match the positions of the
 * sides of terrain.body exactly. */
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

/** The same for the line of a river and for the area of all samples, those of the margin included. The path may begin and
 * end inside. Then it enters at 0, or leaves at its length. */
bool find_stretch(const Terrain &terrain, const shape::Measured &along, Crossing &out, string &why);

/** The op ground.follow: the curve with a profile of heights `above` the ground, at equal distances of at most
 * `spacing` metres from where it enters the tile to where it leaves. The grade at each is that of the ground over half a
 * gap on both sides, and beyond the tile it stays that of the edge. */
void ground_follow(proc::OpCall &call);

/** The op ground.drape: the corners of a line of straight pieces, and more points between them, at most `step` metres
 * apart, each `above` the ground. The corners keep their keys and ids. The third point after the corner `nw` is called
 * `nw~3`. All of the line has to be in the tile. */
void ground_drape(proc::OpCall &call);

/** The op ground.descend: the curve with the heights of a river's surface. They are at least `below` metres under the
 * lowest ground within half of `width` on both sides, and never rise from the start to the end. From one row of heights to
 * the next, at most `spacing` metres on, they fall by at least `least_fall` for each metre, and by at most 1 m in 6 m.
 * Within a gap between two rows the curve can be flatter in places, but it is at least half as steep as `least_fall`.
 * Before a steeper place the curve is up to 5 m lower for that. On the samples it doesn't go below `lowest`: it stays
 * level from where it gets there, also above lower ground. */
void ground_descend(proc::OpCall &call);
/** The op terrain.basin: a hollow with the outline `area`, which `frame` puts on the ground. Its floor is `depth` metres
 * below the ground at `frame`, and its banks are at most as steep as `slope`. Samples outside stay as they are. */
void terrain_basin(proc::OpCall &call);

} // namespace ubertopo::terrain
