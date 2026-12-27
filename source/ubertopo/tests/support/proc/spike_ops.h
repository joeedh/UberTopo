#pragma once

/* The geometry of the bridge spike (docs/plans/2026-12-23-bridge-spike.md, sections 2 and 3.5): the
 * value types and ops that its graphs run. Plan 5 writes the real ops, and then this goes.
 *
 * Every element that an op makes is named with OpCall::make_id() from what it was made from, and
 * no result depends on the order of ids. */

#include "ubertopo/ops/mesh_arrays.h"
#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/topo/complex.h"

#include <initializer_list>
#include <string_view>

namespace ubertopo::proc_spike {

using ident::PersistentId;
using litestl::math::double3;
using litestl::util::string;
using litestl::util::Vector;

/** A value of type `body`. Its regions are built. */
struct Body : proc::Object {
  topo::Complex<double> k;
};

struct PathPoint {
  PersistentId id;
  double3 pos;
};
/** A value of type `points`, in the order of the path they are from. */
struct Points : proc::Object {
  Vector<PathPoint> items;
};

/** A value of type `ref.face`. */
struct FaceName : proc::Object {
  PersistentId id;
};

struct SpikeTypes {
  proc::TypeId body = proc::kNoType;
  proc::TypeId points = proc::kNoType;
  proc::TypeId face = proc::kNoType;
  /** The snapshot of a path: rows `point ID x y z`. */
  proc::TypeId curve = proc::kNoType;
};

/** Adds the types, their ops, and the feedback pairs for points and bodies:
 *
 *   body.box       size_x size_y size_z          -> body top      centred on the z axis, from z = 0 up
 *   body.extrude   body face distance            -> body top      along the face's normal; top is the same face
 *   body.place     body points                   -> body          a copy at each point, all new elements
 *   body.merge     a b                           -> body          they may share no element
 *   doc.curve      (value parameter block)       -> path          the points with the document's ids
 *   curve.stations path spacing                  -> points        each vertex, and evenly between them
 *   points.offset  points distance               -> points        a parallel row, to the left in plan
 *   points.follow  last target                   -> points        half way from `last` to `target`, by id
 *
 * Scripts need add_number_ops() (proc/nodes/columns/number_ops.h) as well. */
bool add_spike_ops(proc::OpTable &table, SpikeTypes &types, string &why);

/** What a rename and body.place carry over of a body. */
struct BodyArrays {
  ops::MeshArrays mesh;
  Vector<PersistentId> vert_ids;
  Vector<PersistentId> face_ids;
};

/** Reads positions, loops and ids. Refuses a body with anything else in it: attribute columns, wires,
 * vertices without edges, curves, surfaces, flags, side hints, an edge id that doesn't follow from
 * its vertices, or a tolerance or frame that isn't the default. Lost without a word: the order of
 * the rows, traces of deleted rows, and frozen caches. */
bool read_body(const topo::Complex<double> &k, BodyArrays &out, string &why);

/** Builds a body and its regions. The ids of edges, loops and regions follow from the others. Fails
 * if two elements have one id. */
bool build_body(const BodyArrays &a, topo::Complex<double> &out, string &why);

/** read_body(), other ids, build_body(). */
bool rename_body(const topo::Complex<double> &k, const proc::IdMap &map, topo::Complex<double> &out, string &why);

/** The type's functions, which add_spike_ops() uses. */
proc::TypeFns body_fns();
proc::TypeFns points_fns();
proc::TypeFns face_fns();

/** In points_ops.cc and body_ops.cc. */
bool add_points_ops(proc::OpTable &table, const SpikeTypes &types, string &why);
bool add_body_ops(proc::OpTable &table, const SpikeTypes &types, string &why);

/** Puts an op together from a list of its sockets. */
struct SocketSpec {
  const char *name;
  proc::TypeId type;
};
bool add_op(proc::OpTable &table, const char *name, std::initializer_list<SocketSpec> inputs,
            std::initializer_list<SocketSpec> outputs, proc::OpFn fn, string &why);

} // namespace ubertopo::proc_spike
