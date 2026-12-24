#pragma once

/* What the tests need to place their bodies (docs/plans/2026-12-24-placement-record/ops.md, "For the tests only").
 * The ops on placements are those of proc/. Only the bodies and these two ops belong to the tests:
 *
 *   body.realize  items              -> body    one body with a copy of each instance
 *   test.stations count gap turn_at  -> items   frames along a path that turns left once
 *
 * Both are exact. Plan 5 or 6 writes the real body.realize, which also has to round to a body's grid. */

#include "spike_ops.h"

#include "ubertopo/proc/nodes/placement.h"

namespace ubertopo::proc_spike {

/** Adds the ops on frames, prototypes and placements, `proto.make` for the type @p body, and `body.realize`. The
 * values of @p body are Body objects, and its functions are body_fns(). The table needs add_collection_ops() first.
 *
 * `body.realize` names an element with make_id(instance id, inner id). It turns the loops of mirrored instances round,
 * so that the faces still point outwards. It refuses a prototype that holds something else than a body.
 *
 * It rounds nothing. After a turn that isn't along the axes, a face with more than three corners is no longer exactly
 * flat, and then the op fails with NonPlanarFace. Plan 5 decides what the real op does with those. */
bool add_body_placements(proc::OpTable &table, proc::TypeId body, string &why);

/** Adds `test.stations`. The path starts at 0 along x, and turns left by a quarter at the station `turn_at`, which has
 * the new direction already. The columns are `frame`, `number` (from 0), `next` (a ref to the next station, or null)
 * and `is_last`. The table needs the type `coll` first. */
bool add_test_stations(proc::OpTable &table, string &why);

} // namespace ubertopo::proc_spike
