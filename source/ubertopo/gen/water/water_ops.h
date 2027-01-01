#pragma once

/* The ops on water (docs/plans/2026-12-30-water/stage-1-lakes.md, stage-2-body.md and stage-3-rivers.md). */

#include "ubertopo/gen/water/water.h"
#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::water {

/** Adds the type `water` and the ops on it. The table needs the types `coll`, `column`, `curve` and `body`
 * (shape::add_all_ops()), `terrain` (terrain::add_terrain_ops()) and `lanes` (road::add_road_ops()) first. */
bool add_water_ops(proc::OpTable &table, string &why);

/* By file: lake_op.cc, river_op.cc, at_op.cc, cover_op.cc, body_op.cc, channel_op.cc and crossings/crossings_op.cc. */

/** Fills lakes. Each row of `places` is one: its frame says where the water begins, of which only x and y count, and
 * `levels` has the height of its surface in metres. A lake has all the ground below its level that the water can get to
 * from there. Lakes with one level may lie next to each other, but two rows may not fill the same lake. Lakes with
 * different levels need a strip of land between them (kLeastGap).
 *
 * With `closed`, a lake has to end inside the tile. With `before`, the new lakes come after those of an earlier water
 * on the same terrain, which can't have a river. The sizes are those in the tile, without its margin. */
void water_lake(proc::OpCall &call);

/** Fills the bed of a river (river_fill.h). `curve` is the middle of its surface, with heights that never rise, and only
 * its part on the samples counts. The river ends at the edge of the tile, or in a lake of `before`. It may begin inside
 * the tile, as a spring. Water that gets more than `reach` metres from the line inside the tile is an error.
 *
 * `widest` is the width in the tile where the river is widest, to a small part of a gap of the fine grid. */
void water_river(proc::OpCall &call);

/** Says for each row of `at` how deep the water is there, how far the nearest shore is in plan, and how high the water
 * stands. The distance is 0 in the water. One of more than `farthest` becomes the next number above it, as in
 * query.distance. Each point in `at` has to lie within the samples of the terrain. */
void water_at(proc::OpCall &call);

/** The ground with the water as its highest surface, for the heights of roads: a line on it stays above the water. In all
 * cells of the fine grid that have water, the smooth surface is at most 1 mm below the water at their corners. Between
 * them it was at most 5 mm with banks of up to 1 m for each metre, and 15 mm with 3 m. Beside a steep bank it is higher
 * than the water, by up to about a third of what the bank rises from one sample to the next, since a smooth surface
 * that is level up to the bank would dip below the water. Samples that are farther than one gap from any water stay as
 * they are. */
void water_cover(proc::OpCall &call);

/** The solid body of the water (water_body.h). It goes a little into the bank, where the ground hides its outline.
 * `steps` is the number of its cells in each gap between two samples. With 4 its cells are those of the fine grid. With
 * 2, for very large lakes, it takes a quarter of the time and goes twice as far into the bank. So lakes with different
 * levels need more land between them then than water.lake asks for, and the call fails if there is less.
 *
 * The body ends at the edge of the tile. Without any water in the tile the call fails. */
void water_body(proc::OpCall &call);

/** Digs the bed of a river. `curve` is the middle of its surface, with the heights of the water. Across the line the bed
 * is a parabola, `depth` metres deep in the middle, whose shores are `width` metres apart. Beside it the bank rises on
 * without a bend until it is as steep as `slope`, up to where the ground was. Both ends of the line are round. The width
 * has to be at least the distance between two samples.
 *
 * The ground only gets lower. So a line that goes on in a lake that is deeper than the river changes nothing there.
 * `deepest_cut` is how much lower a sample is at most. */
void terrain_channel(proc::OpCall &call);

/** Finds the stretches of a road that are over water, for the input `gaps` of corridor.fit. A stretch also counts when
 * only the slopes beside the road are over water (crossings/road_over_water.h). `curve` is the line of the road with
 * the heights that the road would have without water, and `terrain` is the ground that the road is fitted to.
 *
 * Each row has its `key` (crossings/crossing_keys.h), where the stretch begins and ends (`from` and `to`, along the
 * curve), the `level` of the highest water in it, and the `height` that the line has to have there: then all lanes are
 * `room` metres above the water, and corridor.fit can build a wall at both ends. curve.raise makes such a line. `frame`
 * is the middle of the stretch on that line. Without any water under the road there are no rows.
 *
 * `cut`, `fill`, `verge` and `limit` have to be those of corridor.fit, and `ramp` that of curve.raise. */
void water_crossings(proc::OpCall &call);

/* What the ops and their messages share. */

/** Whether the terrain has at most kMostSamples samples. If not, the call fails. */
bool check_size(proc::OpCall &call, int input, const terrain::Terrain &terrain);
/** `the lake "north"`, or a river or a lake without a key by its id. @p source counts from 1. */
void append_source(string &out, const Water &water, int source);

/** Whether the water in @p input was made for the terrain in @p terrain. If not, the call fails. */
bool check_ground(proc::OpCall &call, int input, const terrain::Terrain &terrain);
/** Whether a place, in metres, is on the samples. If not, the call fails with a message that begins with @p name. */
bool check_on_samples(proc::OpCall &call, int input, const terrain::Terrain &terrain, double x, double y,
                      const string &name);

} // namespace ubertopo::water
