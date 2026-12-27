#pragma once

/* The ops of shape/, for shape_ops.cc, which puts them into the table, and the types they need. */

#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::shape {

/* extrude.cc */
void extrude(proc::OpCall &call);
/* shape_faces.cc */
void shape_faces(proc::OpCall &call);
void shape_set_faces(proc::OpCall &call);
void shape_empty(proc::OpCall &call);
/* openings.cc */
void face_openings(proc::OpCall &call);
/* roof.cc */
void roof_pitched(proc::OpCall &call);
/* body_finish.cc */
void body_finish(proc::OpCall &call);

} // namespace ubertopo::shape
