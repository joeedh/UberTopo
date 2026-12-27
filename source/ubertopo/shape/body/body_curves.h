#pragma once

/* The curved faces of a body: how their surfaces, curves and tolerances get into the complex and out of it, and the
 * full check of a body that has them (docs/plans/2026-12-25-terrain-and-road.md, stage 2).
 *
 * - A face lies on a surface, and each of its edges follows a curve or is straight. BodyParts states both.
 * - build_body() checks what it can see at once: kinds, missing lines, tolerances. Whether an edge really lies on the
 *   surfaces of its faces has to be proved, which takes 40 to 60 s for a tile of 2 km. Only check_body() does it. */

#include "ubertopo/shape/body/body.h"

#include "litestl/util/map.h"

namespace ubertopo::shape {

/** The places in BodyParts::faces, by id. */
using FacePlaces = litestl::util::Map<ident::PersistentId, uint32_t>;

/** Whether a face of @p body has a surface, or one of its edges a curve or a tolerance. An op that only knows the
 * corners of faces has to refuse such a body. */
bool has_curved_faces(const Body &body);

/** Whether @p parts have anything of a curved face, or a tolerance. Without it, set_curves() does nothing. */
bool states_curves(const BodyParts &parts);

/** Writes the surfaces, the curves and the tolerances of @p parts into @p k, which the builder has just made of them.
 * False, with a fault, if something in them doesn't fit together. */
bool set_curves(topo::Complex<geom::Lattice> &k, const BodyParts &parts, const FacePlaces &places, BodyFault &fault);

/** The way back. @p out has the vertices, faces, loops and wires already, in the order of the complex, and @p number is
 * the place of each vertex in it. */
void curves_of(const topo::Complex<geom::Lattice> &k, const Vector<uint32_t> &number, BodyParts &out);

/** An estimate of the memory that the surfaces and curves take. */
int64_t geometry_bytes(const topo::Complex<geom::Lattice> &k);

/** What check_body() found. */
struct BodyIssue {
  /** A sentence without a full stop. */
  string text;
  /** The faces that it is about: that with the fault, or those on both sides of an edge. */
  Vector<ident::PersistentId, 2> faces;
  /** How many more faults there are. */
  uint32_t others = 0;
};
/** Everything that topo/validate.h knows. False, with the first fault. It takes 40 to 60 s for a tile of 2 km. */
bool check_body(const Body &body, BodyIssue &issue);

} // namespace ubertopo::shape
