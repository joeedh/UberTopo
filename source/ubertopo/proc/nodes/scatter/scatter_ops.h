#pragma once

/* Ops that scatter things over ground and need no geometry (docs/plans/2026-12-27-vegetation-stand/ops.md): smooth noise
 * at points, random numbers and turns for rows, room between rows, and sums over rows. All are exact. Those that need
 * an outline are in shape/scatter/. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/* The table needs the types `coll` and `column` first (add_collection_types()). */

/** Octaves of field.noise. */
inline constexpr int kMaxOctaves = 16;
/** The least `size` of field.noise, in metres. */
inline constexpr double kLeastNoiseSize = 0.01;

/** Adds the op `field.noise`: smooth noise at x and y of each row's `frame`, as the column `values`. A value follows
 * from the place, `seed`, `size` and `octaves`, and not from the row. Octave k has cells of size / 2^k metres and
 * 2^-k of the height; the sum isn't scaled. */
bool add_field_noise(OpTable &table, string &why);

/** Adds the op `random.value`: a number from `from` up to `to`, evenly spread, for each row. It follows from the row's
 * draw key, `seed` and the parameter `name`. `to` itself isn't given, unless it equals `from`. */
bool add_random_value(OpTable &table, string &why);

/** Adds the op `random.turn`: for each row a frame at the origin with z up, whose x direction is level and random. Its
 * numbers have nothing to do with those of random.value with the same `seed` and `name`. */
bool add_random_turn(OpTable &table, string &why);

/** Adds the op `prune.spacing`: leaves out rows until no two are closer than the sum of their radii, measured level. The
 * row with the highest priority stays, all that are too close to it go, then the next one that is left, until none is.
 * - Equal priorities go by draw key, then by id, the smaller one first. So the order of the rows never matters. Without
 *   `priority` it is a random number from the draw key and `seed`.
 * - Both outputs have their rows in the order of `items`, with all columns.
 * - Rows that touch both stay (spacing.h). */
bool add_prune_spacing(OpTable &table, string &why);

/** Adds the op `aggregate`: a row for each different text or whole number in the column `by`, sorted by it. If `by` is
 * empty, all rows together give one row, also if there are none. The table needs the type `column_name` too.
 * - It has the columns `by` and `count`, and for each name X in `columns` the floats X_sum, X_min, X_max, X_mean and
 *   X_sd. X_sd is the root of the mean square distance from the mean, so it is 0 for one row. Nothing else of
 *   `items` comes along, also not a column that is called `count` there.
 * - Numbers are added in the order of the rows' ids, so the order of the rows never matters. A whole number counts as the
 *   nearest float.
 * - X_mean and X_sd are also right for large numbers with small differences. */
bool add_aggregate(OpTable &table, string &why);

} // namespace ubertopo::proc
