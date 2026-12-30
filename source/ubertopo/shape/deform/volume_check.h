#pragma once

/* Whether a change that keeps every volume has done so (docs/plans/2026-12-29-graph-bending/stage-2-twist.md). */

#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/shape/faces/shape.h"

namespace ubertopo::shape {

/** The most that the volume of a space may change in a twist, as a part of what it was. It is generous on purpose: of
 * 13,000 random shapes, all that were off by more had a face that was out of place by more than their thickness. */
inline constexpr double kMostVolumeChange = 0.5;

/** False, and the call has failed, if a space of @p before has a volume in @p after that is off by more than
 * kMostVolumeChange. The number of @p bands is for the message.
 *
 * - @p after is what move_bands() made of @p before, so it has the same spaces.
 * - A space that isn't closed has no volume and isn't looked at. The same goes for one that is inside out, which
 *   body.finish refuses.
 * - It finds a wide thin plate that came out much too thick or too thin. One bad wall among many good ones around the
 *   same space can go unnoticed. */
bool check_volumes(proc::OpCall &call, const Shape &before, const Shape &after, int bands);

} // namespace ubertopo::shape
