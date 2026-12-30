#pragma once

/* For the ops on roads: the check of an input that is a number. */

#include "ubertopo/proc/nodes/columns/column_call.h"

namespace ubertopo::road {

/** Whether a number of an input is within its limits. If not, the call fails. */
inline bool check_number(proc::OpCall &call, int input, const char *what, double least, double most, const char *unit)
{
  using proc::append, proc::append_float;
  const double v = call.number(input);
  if (v >= least && v <= most) {
    return true;
  }
  proc::string message = op_says(call) + what + " is ";
  append_float(message, v);
  append(message, unit);
  append(message, ", and only ");
  append_float(message, least);
  append(message, " to ");
  append_float(message, most);
  append(message, unit);
  append(message, " are possible");
  call.fail(std::move(message), input);
  return false;
}

} // namespace ubertopo::road
