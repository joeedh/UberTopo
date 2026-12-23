#pragma once

/* Wall thickness of a solid (plan 2026-12-22-clearance-overlap-thickness,
 * stage 2). Plain functions: no document, no editor; dcc/complex_thickness.h
 * holds their commands.
 *
 * Definitions:
 *  - The local thickness at a boundary point p (rolling ball) is the
 *    diameter of the largest ball inside the solid that touches p, its
 *    centre on the inward normal n at p.
 *  - The separation angle of a sample is the angle pcq at the ball's centre c
 *    between p and the contact q that limits the ball. Over corner_angle
 *    (120 degrees by default) the sample is a wall; otherwise a corner, which
 *    is left out of the minimum unless corners_as_zero (then a corner reads
 *    0) and isn't refined.
 *  - Ray thickness (the option): the distance along n to the first boundary
 *    triangle; not certified. A ray that hits nothing gives an unconverged
 *    sample that is neither a wall nor in the minimum.
 *
 * What is certified, and how:
 *  - Each sample has a bracket [low, high] of diameters, on T(f) (surface gaps
 *    aren't in it; gap_known and max_gap are beside it).
 *  - The fit test for radius r at p: c = p + r n, rounded, is within eps_c
 *    of c* = p* + r n*, p* the exact point and n* the exact normal (eps_c
 *    holds n's error, large on slivers, and the roundings of p and c). The
 *    ball fits if every triangle is at least need = r - eta - eps_c from c,
 *    eta an absolute slack of 2^-42 times the local magnitude (|p|, p's
 *    triangle's size and r); then the ball of radius need - eps_c about c*
 *    fits, and that radius is the low. A triangle counts by the larger of its
 *    point-triangle bound (geom/tri_distance.h) and its plane's distance from
 *    c (orient3d's value, so its error is relative to that distance): so p's
 *    own triangle and coplanar or nearly coplanar neighbours of any size
 *    don't fail a ball whose exact centre is r above p's plane.
 *  - A wall's low is certified: a ball of radius rho about c* fitting means
 *    the ball touching p fits at rho - (r - rho) / (1 - cos(pcq)) at worst,
 *    within the low for pcq over 120 degrees, to first order in the opposite
 *    face's curvature. A corner's low is not (the factor 1 / (1 - cos) is
 *    unbounded for a near-tangent contact); corners are out of the minimum,
 *    or read 0.
 *  - The floor: a wall thinner than about eta (a fin of two coincident faces,
 *    say) reads thick, because its faces are within eta of p's plane. "The
 *    minimum is never wrongly no" holds above that floor.
 *  - A ball fails certifiably if a triangle's high, plus a bound on how far c
 *    is from the exact p + r n*, is below r: only then is high = 2 r.
 *  - Shrinking balls (Ma et al. 2012) give the guesses; a step is a fit test,
 *    so it raises low only when it fits. Then bisection, until high - low is
 *    under rel_width of high or after max_steps fit tests in all. A sample
 *    that doesn't get there is unconverged.
 *  - The minimum is the least low of the wall samples (of every sample with
 *    corners_as_zero), so "thinner than t?" is never wrongly "no" at the
 *    samples. Between samples nothing is certified; spacing says how far apart
 *    they were. The maximum is the largest low, with its high.
 *  - The largest ball grows from the sample with the largest low, a wall or a
 *    corner, by steps away from the nearest point, each checked against the
 *    certified distance to the boundary, so it fits. It starts from
 *    that one sample and stops where such a step no longer helps, also where
 *    two faces are equally near, so a larger ball may exist.
 *
 * Samples: spacing h = sqrt(area / target_samples) over the sampled faces. On
 * each triangle, the points inside it of a square lattice anchored at the
 * frame's origin, in the plane of the two axes other than its normal's
 * dominant one (spacing h sqrt(|n_dom|), so about area / h^2 per triangle,
 * and the triangles of one face share it); a triangle with none gets its
 * centroid. Never on an edge: a sample nearer than 10^-6 h to an edge of its
 * triangle moves along the height to 2 10^-6 h from it (at most a third of
 * the way). Refinement in rounds, each reading only the previous round's values:
 * a triangle's spacing is halved where a wall sample on it and a wall sample
 * on it or on a neighbour across an edge, within 1.5 times their spacing,
 * differ by more than a quarter, or where a bracket of it straddles the
 * target; never below min_spacing, at most max_rounds rounds, and when
 * max_samples would be passed, the triangles with the largest difference
 * first (straddling ones before all), ties by index. Samples run in parallel
 * chunks, each written by index, so the result doesn't depend on the band
 * count.
 *
 * Frames: the work is done in the complex's own frame (tile-local metres) and
 * scaled; the placement must be a similarity (placement_scale). Points in the
 * result are in the placement's frame. */

#include <cmath>
#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/shape.h"

namespace ubertopo::topo {

enum class ThicknessStatus : uint8_t {
  Ok,
  Refused,    /* the set isn't Ok: see refused */
  NotSolid,   /* the set isn't a solid's boundary (SurfaceSet::closed) */
  NotSimilar, /* the placement isn't a similarity */
  BadFaces,   /* a face to sample isn't on the solid's boundary */
  BadPoint,   /* thickness_at: the point isn't finite, or the face isn't the set's */
};

const char *thickness_status_name(ThicknessStatus s);

enum class ThicknessMethod : uint8_t { Ball, Ray };

struct ThicknessOptions {
  ThicknessMethod method = ThicknessMethod::Ball;
  /** A target diameter: thin_faces, and refinement where a bracket straddles
   * it. NaN: none. */
  double target = NAN;
  uint32_t target_samples = 10000;
  /** The least spacing refinement goes to, in the complex's metres; 0: h / 64. */
  double min_spacing = 0;
  /** Refinement stops before passing this; 0: 4 target_samples. */
  uint32_t max_samples = 0;
  int max_rounds = 6;
  bool corners_as_zero = false;
  double corner_angle = 120; /* degrees */
  /** Fit tests per sample, shrinking steps and bisection together. */
  int max_steps = 40;
  double rel_width = 0.01;
  bool keep_samples = false;
  bool largest_ball = true;
  /** Face rows to sample (each on the boundary); empty: every face. The
   * whole solid still limits the balls. */
  std::span<const uint32_t> faces;
};

struct ThicknessSample {
  litestl::math::double3 point; /* on T(f), in the placement's frame */
  uint32_t side = 0, tri = 0;   /* 2 f + s; in T(f) */
  /** The diameter's bracket; for a ray, both its length. */
  double low = 0, high = INFINITY;
  bool wall = true;
  bool converged = true;
  /** The contact that limits the ball (or the ray's hit), if one was found. */
  bool has_opposite = false;
  litestl::math::double3 opposite;
  uint32_t opposite_side = 0;
  double angle = 180; /* the separation angle, degrees */

  FaceRef face() const
  {
    return FaceRef(side / 2);
  }
};

struct Thickness {
  ThicknessStatus status = ThicknessStatus::Refused;
  ShapeStatus refused = ShapeStatus::Ok;
  /** The minimum and maximum samples. Neither exists without a wall sample,
   * except the minimum with corners_as_zero. */
  bool has_min = false, has_max = false;
  ThicknessSample min, max;
  /** The largest ball found: it fits, and a larger one may exist. Ball only;
   * it needs no wall. */
  bool has_ball = false;
  litestl::math::double3 ball_centre;
  double ball_diameter = 0;
  /** With a target: face rows with a wall sample whose low is under it. */
  litestl::util::Vector<uint32_t> thin_faces;
  litestl::util::Vector<ThicknessSample> samples; /* if keep_samples */
  uint32_t sample_count = 0, walls = 0, corners = 0, unconverged = 0;
  /** The spacing h, the least spacing refinement reached, and the rounds,
   * in the placement's units. */
  double spacing = 0, finest_spacing = 0;
  int rounds = 0;
  bool gap_known = true;
  double max_gap = 0;
};

/** The wall thickness of the solid bounded by @p set (surface_of_solid),
 * placed by @p place (see the header comment). @p bvh is a face BVH of the
 * set's complex current for it, or null: one is built. */
template <geom::CoordType C>
Thickness thickness(const SurfaceSet<C> &set, const Placement &place, const ThicknessOptions &opt = {},
                    const FaceBvh<C> *bvh = nullptr);

struct ThicknessAt {
  ThicknessStatus status = ThicknessStatus::Refused;
  ShapeStatus refused = ShapeStatus::Ok;
  /** The point projected onto T(f) of the face, and the sample there. */
  ThicknessSample sample;
  /** The ball's centre, at the bracket's low (it fits). */
  litestl::math::double3 centre;
  /** The projection fell on an edge or a corner of T(f): the point was moved
   * 10^-6 of its triangle's size inside. */
  bool moved = false;
};

/** The thickness at @p point (the placement's frame), projected onto the
 * nearest point of face @p face's T(f) (NONE: of any face of the set). */
template <geom::CoordType C>
ThicknessAt thickness_at(const SurfaceSet<C> &set, const Placement &place, const litestl::math::double3 &point,
                         uint32_t face, const ThicknessOptions &opt = {}, const FaceBvh<C> *bvh = nullptr);

#define UT_THICKNESS_EXTERN(C)                                                                                   \
  extern template Thickness thickness<C>(const SurfaceSet<C> &, const Placement &, const ThicknessOptions &,    \
                                         const FaceBvh<C> *);                                                    \
  extern template ThicknessAt thickness_at<C>(const SurfaceSet<C> &, const Placement &,                         \
                                              const litestl::math::double3 &, uint32_t, const ThicknessOptions &, \
                                              const FaceBvh<C> *);
UT_THICKNESS_EXTERN(double)
UT_THICKNESS_EXTERN(float)
UT_THICKNESS_EXTERN(geom::Lattice)
#undef UT_THICKNESS_EXTERN

} // namespace ubertopo::topo
