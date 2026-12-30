#pragma once

/* The functions of the ops on paths, by file. add_path_ops() (path.h) puts them into a table. */

#include "ubertopo/proc/run/op_call.h"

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

/** curve.chords, in chords.cc. */
void curve_chords(proc::OpCall &call);

/** The type `bend_point`, and the ops curve.alignment, curve.profile and bend_point.add, in alignment_ops.cc. */
bool add_alignment_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
