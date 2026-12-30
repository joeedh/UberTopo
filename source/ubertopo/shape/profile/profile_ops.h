#pragma once

/* The functions of the ops on profiles, by file. add_profile_ops() (profile.h) puts them into a table. */

#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::shape {

/** frame.fit, in frame_fit.cc. */
void frame_fit(proc::OpCall &call);
/** profile.inset, in inset.cc. */
void profile_inset(proc::OpCall &call);

} // namespace ubertopo::shape
