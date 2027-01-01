#pragma once

/* Clearance: the minimum distance between two surface sets, and where it is
 * (plan 2026-12-22-clearance-overlap-thickness, stage 1). A plain function:
 * no document, no editor; dcc/complex_clearance.h is its command.
 *
 * The value is an interval [low, high] that holds the distance between the
 * intended surfaces, in the common frame of the two placements:
 *  - the arithmetic of each triangle pair (geom/tri_distance.h);
 *  - place_eps, the rounding of the placed points (topo/query/placed.h);
 *  - each face's gap between T(f) and its intended surface (face_gap); a
 *    face whose gap isn't known counts as 0 and clears gap_known, if a pair
 *    of it could be the nearest.
 *
 * Status, first match wins:
 *  1. Inside: no triangles meet, and a component of one input lies inside
 *     the other, which is a solid (a closed surface set; winding exactly 1).
 *     The interval is the gap between the surfaces;
 *  2. with max_distance: Beyond, if low > max_distance;
 *  3. with a threshold t: Under (high < t), NotUnder (low >= t), else
 *     Straddles;
 *  4. Meeting: two triangles meet (geom/tri_meet.h). The distance is in
 *     [0, s], s the slack of that pair (place_eps and the faces' gaps);
 *  5. Apart: low > 0;
 *  6. Contact: anything else (no triangles meet, but low is 0).
 * Two sets of one complex under one placement that share a face are Meeting
 * at once, with [0, 0].
 *
 * If both inputs belong to one complex under one placement, the function works
 * in the frame of the complex. Otherwise the input with fewer triangles is placed into the other's
 * tile-local frame, so the other's face BVH serves (filtered to its set),
 * provided its placement is a similarity whose inverse is certified (then
 * distances there, scaled, are the common frame's). Otherwise both are placed
 * into the common frame. */

#include <cmath>
#include <cstdint>

#include "litestl/math/vector.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/shape.h"

namespace ubertopo::topo {

enum class ClearanceStatus : uint8_t {
  Apart,
  Meeting,
  Contact,
  Inside,
  Beyond,
  Under,
  NotUnder,
  Straddles,
  Refused, /* an input isn't Ok: see refused_a, refused_b */
};

const char *clearance_status_name(ClearanceStatus s);

struct ClearanceOptions {
  /** Stop looking beyond this distance: Beyond if nothing is nearer. */
  double max_distance = INFINITY;
  /** "Closer than t?": stop at the first pair certainly under it. NaN: none. */
  double threshold = NAN;
  /** Stop once high is within max(abs_err, rel_err high) of low. */
  double abs_err = 0, rel_err = 0;
};

struct Clearance {
  ClearanceStatus status = ClearanceStatus::Refused;
  ShapeStatus refused_a = ShapeStatus::Ok, refused_b = ShapeStatus::Ok;
  /** |point_a - point_b|: the distance between T(f) at the witnesses, in
   * the common frame; infinite without a witness. */
  double distance = INFINITY;
  double low = 0, high = INFINITY;
  /** Witnesses on A and on B, in the common frame, with their faces and
   * their triangles in T(f). */
  bool witness = false;
  litestl::math::double3 point_a, point_b;
  FaceRef face_a, face_b;
  uint32_t tri_a = NONE, tri_b = NONE;
  /** False if a face whose gap isn't known could hold the nearest pair. */
  bool gap_known = true;
  /** Diagnostics: place_eps in the work frame, triangle pairs measured,
   * pairs tested by tri_meet, components located. */
  double place_eps = 0;
  uint32_t pairs = 0, meet_tests = 0, located = 0;
  /** One complex, one placement, a face in both sets. */
  bool shared_face = false;
};

/** The clearance between @p a placed by @p pa and @p b placed by @p pb (see
 * the header comment). @p bvh_a and @p bvh_b are trees of the sets'
 * complexes, current for them and their caches, or null: a tree is built if
 * one is needed. */
template <geom::CoordType CA, geom::CoordType CB>
Clearance clearance(const SurfaceSet<CA> &a, const Placement &pa, const SurfaceSet<CB> &b, const Placement &pb,
                    const ClearanceOptions &opt = {}, const FaceBvh<CA> *bvh_a = nullptr,
                    const FaceBvh<CB> *bvh_b = nullptr);

#define UT_CLEARANCE_EXTERN(CA, CB)                                                                       \
  extern template Clearance clearance<CA, CB>(const SurfaceSet<CA> &, const Placement &, const SurfaceSet<CB> &, \
                                              const Placement &, const ClearanceOptions &, const FaceBvh<CA> *,  \
                                              const FaceBvh<CB> *);
UT_CLEARANCE_EXTERN(double, double)
UT_CLEARANCE_EXTERN(double, geom::Lattice)
UT_CLEARANCE_EXTERN(geom::Lattice, double)
UT_CLEARANCE_EXTERN(geom::Lattice, geom::Lattice)
UT_CLEARANCE_EXTERN(float, float)
UT_CLEARANCE_EXTERN(double, float)
UT_CLEARANCE_EXTERN(float, double)
#undef UT_CLEARANCE_EXTERN

} // namespace ubertopo::topo
