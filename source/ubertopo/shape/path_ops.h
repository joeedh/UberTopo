#pragma once

/* The functions of the ops on paths, by file. add_path_ops() (path.h) puts them into a table. */

#include "ubertopo/proc/op_call.h"

namespace ubertopo::shape {

/** The items of the enum `station_spread`, in their order. */
enum class Spread : int64_t {
  /** Stations at whole multiples of the spacing along the path. Corners get none of their own. */
  Exact,
  /** A station at each corner, and equal gaps between two corners. */
  Even,
};

/** curve.stations, in stations.cc. */
void curve_stations(proc::OpCall &call);

} // namespace ubertopo::shape
