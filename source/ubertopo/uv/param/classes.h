#pragma once

/* Triangle classes and the per-class policy (plan 2026-12-02-uv-generation
 * §4.6, §8.3, W10a), and the options of the operator's flip pass.
 *
 * A triangle's class comes from its 3-D edge lengths L1 >= L2 >= L3 and
 * twice its area 2A (frame.h's TriShape: Kahan's Heron on the lengths), in
 * the chart's scaled frame (ChartSet::uv_pos). The tests run in this order:
 *  - NearDegenerate: 2A <= near_degenerate * L1^2, or 2A is 0 (a triangle
 *    whose area rounds away, such as a collapsed Lattice one);
 *  - thin: the smallest angle's sine, 2A / (L1 L2), is at most thin_sin;
 *    - Cap: thin, and the middle angle's sine, 2A / (L1 L3), is too: two
 *      small angles and one near pi;
 *    - Needle: any other thin triangle: one small angle, opposite a short
 *      edge;
 *  - Good: every other triangle.
 * The sines are compared as products (2A <= s L1 L2), with no division.
 *
 * The policy table (default_policy) maps each class to what a recipe does
 * with its terms, from uv/param/defaults.h. It is part of a recipe, so a
 * test can vary it:
 *  - Good: full weight;
 *  - Needle, Cap: weight kThinWeight;
 *  - NearDegenerate: no distortion term; a stand-in that depends on the
 *    recipe, at kSpringWeight (relative to the chart's mean term weight for
 *    the linear and angle stand-ins);
 *  - every class keeps a flip-guard row.
 * ABF++'s weight 1/alpha^2 uses max(alpha, abf_min_angle); its targets stay
 * the true angles. Mean-value weights at caps use the same clamp. */

#include <array>
#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/topo/tess_overlay.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/defaults.h"
#include "ubertopo/uv/param/frame.h"

namespace ubertopo::uv {

enum class TriClass : uint8_t {
  Good,
  Needle,
  Cap,
  NearDegenerate,
};
inline constexpr int kTriClassCount = 4;
const char *tri_class_name(TriClass c);

/** The thresholds of the classes (defaults.h). */
struct ClassThresholds {
  double near_degenerate = defaults::kNearDegenerate; /* on 2A / L1^2 */
  double thin_sin = defaults::kThinSin;               /* on the smallest angle's sine */
};

/** The class of a triangle of shape @p s (see the header comment). */
TriClass classify(const TriShape &s, const ClassThresholds &th = {});
/** The class of the triangle (@p p0, @p p1, @p p2). */
inline TriClass classify(const double3 &p0, const double3 &p1, const double3 &p2, const ClassThresholds &th = {})
{
  return classify(tri_shape(p0, p1, p2), th);
}

/** The class of each triangle of @p set (cs.judge or cs.op), at the chart
 * set's positions: @p out gets one per triangle. Deterministic: each
 * triangle's class depends only on its own corners. */
void classify_tris(const ChartSet &cs, const ChartTris &set, litestl::util::Vector<TriClass> &out,
                   const ClassThresholds &th = {});

/** Triangles of each class (indexed by TriClass). */
using ClassCounts = std::array<uint32_t, kTriClassCount>;
ClassCounts count_classes(const litestl::util::Vector<TriClass> &classes);

/* ---- the policy table ---- */

/** The kind of recipe stage a policy is for (§4.6). */
enum class RecipeKind : uint8_t {
  Linear,    /* LSCM, Tutte, ABF++'s reconstruction: one linear stage */
  AbfAngles, /* ABF++'s angle stage */
  Nonlinear, /* ARAP, Tutte+SD */
};

/** What stands in for a near-degenerate triangle's distortion terms. */
enum class StandIn : uint8_t {
  None,        /* the triangle keeps its own terms */
  OwnTerm,     /* its own LSCM or Tutte term, at stand_in_weight times the chart's mean term weight */
  /* its angle-error terms with the true angles as targets, at stand_in_weight
   * times the chart's mean class weight */
  AngleTerms,
  EdgeSprings, /* a spring on each edge, rest length the 3-D length, at stand_in_weight */
};
const char *stand_in_name(StandIn s);

struct ClassPolicy {
  double weight = 1.0;            /* the distortion terms' weight; 0: dropped */
  StandIn stand_in = StandIn::None;
  double stand_in_weight = 0.0;
  bool guard_row = true;          /* a flip-guard row (every class keeps one) */
};

struct Policy {
  RecipeKind recipe = RecipeKind::Linear;
  std::array<ClassPolicy, kTriClassCount> cls; /* indexed by TriClass */
  double abf_min_angle = defaults::kAbfMinAngle; /* ABF++ weights and mean-value weights at caps */

  const ClassPolicy &of(TriClass c) const
  {
    return cls[size_t(c)];
  }
};

/** The policy of defaults.h for @p recipe (see the header comment). */
Policy default_policy(RecipeKind recipe);

/* ---- flips ---- */

/** The operator's flip pass (topo/tess_overlay.h) with defaults.h's cap. */
inline topo::FlipOptions default_flip_options()
{
  topo::FlipOptions o;
  o.flips_per_edge = defaults::kFlipsPerEdge;
  return o;
}

} // namespace ubertopo::uv
