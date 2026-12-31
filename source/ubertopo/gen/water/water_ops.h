#pragma once

/* The ops on water (docs/plans/2026-12-30-water/stage-1-lakes.md and stage-2-body.md). */

#include "ubertopo/gen/water/water.h"
#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::water {

/** Adds the type `water` and the ops water.lake, water.at and water.body. The table needs the types `coll`, `column`
 * and `body` (shape::add_all_ops()) and `terrain` (terrain::add_terrain_ops()) first. */
bool add_water_ops(proc::OpTable &table, string &why);

/* By file: lake_op.cc, at_op.cc and body_op.cc. */

/** Fills lakes. Each row of `places` is one: its frame says where the water begins, of which only x and y count, and
 * `levels` has the height of its surface in metres. A lake has all the ground below its level that the water can get to
 * from there. Lakes with one level may lie next to each other, but two rows may not fill the same one. Lakes with different
 * levels need a strip of land between them (kLeastGap).
 *
 * With `closed`, a lake has to end inside the tile. With `before`, the new lakes come after those of an earlier water
 * on the same terrain. The sizes are those in the tile, without its margin. */
void water_lake(proc::OpCall &call);

/** Says for each row of `at` how deep the water is there, how far the nearest shore is in plan, and how high the water
 * stands. The distance is 0 in the water. One of more than `farthest` becomes the next number above it, as in
 * query.distance. The places have to be on the samples of the terrain. */
void water_at(proc::OpCall &call);

/** The solid body of the water (water_body.h). It goes a little into the bank, where the ground hides its outline.
 * `steps` is the number of its cells in each gap between two samples. With 4 its cells are those of the fine grid. With
 * 2, for very large lakes, it takes a quarter of the time and goes twice as far into the bank. So lakes with different
 * levels need more land between them then than water.lake asks for, and the call fails if there is less.
 *
 * The body ends at the edge of the tile. Without any water in the tile the call fails. */
void water_body(proc::OpCall &call);

/* What the messages of both share. */

/** Whether the water in @p input was made for the terrain in @p terrain. If not, the call fails. */
bool check_ground(proc::OpCall &call, int input, const terrain::Terrain &terrain);
/** Whether a place, in metres, is on the samples. If not, the call fails with a message that begins with @p name. */
bool check_on_samples(proc::OpCall &call, int input, const terrain::Terrain &terrain, double x, double y,
                      const string &name);

} // namespace ubertopo::water
