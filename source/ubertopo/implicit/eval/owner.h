#pragma once

/** \file
 * Which part owns a point of the surface: the marks of a graph, and what happens to them in unions and cuts. */

#include <cstdint>

#include "ubertopo/implicit/eval/graph.h"

namespace ubertopo::implicit {

/** Writes to @p owner the number of the part that owns each point, or -1. The points should lie on the surface.
 *
 * - `mark` gives its own part, unless its argument has an owner already. So a name for the whole keeps those of the parts.
 * - `min`, `max`, `smooth_union` and `where` have the owner of the operand that decides the value. If both operands are
 *   equal, the first operand decides.
 * - The part that was cut owns a cut made by an unmarked shape. A node acts as a cut if the node is a `max` under an
 *   even number of minus signs, or a `min` or `smooth_union` under an odd number. If the deciding operand has no owner,
 *   the function takes the owner of the part that was cut from the other operand. Marks under an odd number of minus
 *   signs don't count for that, since they belong to tools.
 * - In other calculations the first operand that has an owner counts.
 *
 * A minus sign is the second operand of `sub`, a factor that is a negative constant, or division by one. "Constant" means
 * a node of that kind, not a calculation with constants.
 *
 * @p cut_off: null, or for each point whether it lies on a cut that isn't in the graph, like the border of the space. It
 * belongs to the part that was cut there.
 *
 * Returns the first point where two different owners met in one of the other calculations on the way to the result, or
 * -1. A model without marks costs one look at its nodes. Otherwise each call prepares the whole graph again and needs up
 * to 17 MB (more only for graphs with over a million nodes), so give it many points at once. */
int find_owners(const Model &model, const double *x, const double *y, const double *z, int count, int32_t *owner,
                const uint8_t *cut_off = nullptr);

} // namespace ubertopo::implicit
