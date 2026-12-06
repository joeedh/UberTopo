#pragma once

/* Tutte's embedding (plan 2026-12-02-uv-generation §4.4, §4.6, W10b): the
 * chart's outer boundary on a circle by arc length, every other vertex a
 * convex combination of its neighbours, with uniform or mean-value weights.
 * It is a baseline (the table's Tutte family) and the start of Tutte+SD
 * (W12). Tutte ignores pins.
 *
 * - **The boundary.** The outer loop is the chart's longest boundary loop
 *   by 3-D length (ties: the loop holding the smaller persistent ID). Its
 *   vertices go onto a circle of the same length, at angles 2 pi s / L, s
 *   the 3-D arc length from the loop's vertex with the smallest persistent
 *   ID, in the loop's order. A loop runs the way the triangles beside it
 *   wind (chart_set.h), so the circle is traversed counter-clockwise and the
 *   map keeps the chart's orientation. Angles go through detmath (P1).
 * - **Holes.** Every other loop is filled with a temporary fan to a virtual
 *   vertex at the mean of the loop's 3-D positions (§4.4), used only inside
 *   the solve. Its vertices are then interior, and the map stays a
 *   convex-combination map (Floater).
 * - **Weights**, per operator triangle and its fans, scaled by the policy
 *   (classes.h, the Linear recipe: good 1, thin kThinWeight, near-degenerate
 *   the stand-in at kSpringWeight times the chart's mean term weight):
 *   - Uniform: the triangle adds w/2 to each of its edges, both ways;
 *   - MeanValue (Floater 2003): at corner i between edges to j and k, the
 *     triangle adds w tan(alpha_i / 2) / |p_j - p_i| to w_ij, and likewise
 *     to w_ik. tan(alpha / 2) = |e1 x e2| / (|e1||e2| + e1.e2), from the
 *     triangle's isometric frame. At caps and near-degenerate triangles,
 *     whose largest angle nears pi, the angles are clamped to
 *     [abf_min_angle, pi - abf_min_angle] (§4.6: "mean-value weights at caps
 *     are clamped the same way") through detmath.
 *   Mean-value weights reproduce a planar chart whose boundary is already
 *   on the circle (linear precision), as long as no policy weight scales
 *   them: thin and near-degenerate triangles break it.
 * - **The solve.** Row i of the interior system is
 *   sum_j w_ij (x_i - x_j) = 0, with the boundary moved to the right. With
 *   mean-value weights w_ij != w_ji, so the system isn't symmetric and isn't
 *   an energy's: LDLT can't solve it directly (the plan assumed a direct
 *   solve; W10b's deviation). It is solved per coordinate by restarted
 *   GMRES (Saad and Schultz 1986; litestl's solve::gmres, which has the
 *   stopping rule's reasons), right-preconditioned by the LDLT of the
 *   symmetrized system (weights (w_ij + w_ji) / 2: an SPD Laplacian with
 *   the boundary fixed), from the preconditioner's solution, until the
 *   residual relative to |b| or the componentwise backward error is at most
 *   kTutteResidualRel, within kTutteKrylov iterations (defaults.h has why
 *   the second test). With uniform weights the preconditioner is the system
 *   and no iteration is needed. Products and dot products are serial, in a
 *   fixed order (P1).
 * - **Placement:** as LSCM's unpinned charts (lscm.h's place_unpinned), so
 *   its UV area equals its 3-D area and it is centred. */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/defaults.h"
#include "ubertopo/uv/param/linear.h"
#include "ubertopo/uv/param/method.h"

namespace ubertopo::uv {

using litestl::math::double2;

enum class TutteWeights : uint8_t { Uniform, MeanValue };
const char *tutte_weights_name(TutteWeights w);

struct TutteOptions {
  TutteWeights weights = TutteWeights::MeanValue;
  Policy policy = default_policy(RecipeKind::Linear);
  double residual_rel = defaults::kTutteResidualRel;
  defaults::Budget budget = defaults::kTutteKrylov; /* per coordinate */
  int32_t restart = defaults::kTutteRestart;
  double pivot_rel = defaults::kPivotRel;
  LinearOptions linear; /* the preconditioner's factorization */
};

/** Chart @p c's outer loop (see the header comment), or NONE without one. */
uint32_t tutte_outer_loop(const ChartSet &cs, uint32_t c);

/** Solves chart @p c by Tutte (see the header comment), as lscm_chart:
 * @p uv one UV per UV vertex of the chart, world UV units. */
bool tutte_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const TutteOptions &opt,
                 litestl::util::Vector<double2> &uv, ChartReport &rep, const char *&reason);

/** The uvlab methods "tutte" (mean-value weights, the table's Tutte family)
 * and "tutte-uniform". */
class TutteMethod final : public Method {
public:
  TutteOptions opt;

  explicit TutteMethod(TutteWeights w = TutteWeights::MeanValue)
  {
    opt.weights = w;
  }
  const char *name() const override
  {
    return opt.weights == TutteWeights::MeanValue ? "tutte" : "tutte-uniform";
  }
  const char *description() const override
  {
    return opt.weights == TutteWeights::MeanValue ? "Tutte onto a circle, mean-value weights (W10b)"
                                                   : "Tutte onto a circle, uniform weights (W10b)";
  }
  MethodTraits traits() const override
  {
    MethodTraits t;
    t.charts = ChartMode::Seams;
    t.param = true;
    return t;
  }
  void run(const MethodInput &in, MethodOutput &out) const override;
};

} // namespace ubertopo::uv
