#pragma once

/* A lane that has another width for a part of the road. Distances are along the road's line, in metres. */

#include "ubertopo/gen/road/lanes.h"

namespace ubertopo::road {

/** Whether a lane keeps its width between two distances. Then @p from has that width. If not, @p from and @p to are the
 * rows where a change begins and ends. A change may end at @p first, but for a rounding error. */
bool keeps_width(const Lane &lane, double first, double last, LaneWidth &from, LaneWidth &to);

/** Makes a lane @p width wide from @p lo to @p hi. From @p first to @p lo it changes to that, and from @p hi to @p last
 * it goes back to its own width, which it has to keep between @p first and @p last. */
void change_width(Lane &lane, double width, double lo, double hi, double first, double last);

} // namespace ubertopo::road
