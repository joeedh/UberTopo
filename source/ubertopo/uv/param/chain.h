#pragma once

/* The fallback chain (plan 2026-12-02-uv-generation §4.6 "Fallback", D8;
 * W13 at the owner's narrowed scope, plan 2026-12-03-uv-phase3 W13 and
 * docs/plans/2026-12-07-uv-w13-fallback.md) and parameterize(), the stage
 * entry point of §4.8.
 *
 * The chain runs per chart. A chart accepted at a step keeps that step's
 * layout; later steps run only on the charts still pending (MethodInput::
 * solve), and the chain reads only pending charts' results, so a method that
 * writes other charts can't change an accepted one. The steps:
 *  1. the requested method (ABF++ unless ChainOptions::requested says
 *     otherwise);
 *  2. LSCM;
 *  3. Tutte+SD;
 *  4. one face per chart (ChartMode::Faces): a planar face projected onto
 *     the plane of its area vector, isometric for a planar face; a
 *     non-planar face by Tutte+SD (FaceMethod);
 *  5. each face still rejected, projected along T(f)'s own axis
 *     (ProjectionMethod).
 * Steps 1-3 read the seam chart set. A chart that isn't a disk or a disk
 * with holes skips them (§4.6: it takes step 4 directly). A step whose
 * method is the same object as an earlier step's is skipped; a method that
 * doesn't read the seam chart set (MethodTraits: Seams, param) is refused
 * for every pending chart. Steps 4 and 5 run on a Faces chart set over the
 * pending charts' faces, with acceptance's distortion bound off (validity
 * only); each face is laid out front up, even where its seam chart had
 * reversed it.
 *
 * Why step 5 isn't "one triangle per chart": UVs are stored per corner, so a
 * face of several triangles can't be split into triangle charts. T(f) is a
 * valid triangulation in its own axis projection (face_tess.h's contract),
 * so projecting the face along that axis keeps every triangle valid in C's
 * exact coordinates, which is what one triangle per chart was meant to give.
 * The chart set's positions are already rounded (Lattice to double) and the
 * UVs are stored as float2, so a very thin triangle can still be rejected;
 * such a face keeps its finite UVs and its chart ends Failed.
 *
 * The feedback order of §4.6 (a chart rejected only for the bound or a
 * self-overlap goes to feedback, not to steps 2-3): the chain marks such a
 * chart (ChainChartReport::wants_feedback, from step 1's verdict). With
 * ChainOptions::feedback (the seam pipeline, W14) it is left for feedback,
 * or takes step 4 once its rounds are spent; without it, it goes on to
 * steps 2-3 (W13).
 *
 * Overlap truncation: acceptance runs one overlap test over the whole chart
 * set, and a truncated test rejects every chart (accept.cc). So that one
 * chart's truncation can't move another chart on, a chart rejected Overlaps
 * whose own boundary passes find_chart_overlaps is re-run alone, and that
 * verdict counts (ParamReport::leak_reruns).
 *
 * No path leaves a UV that isn't finite: a face whose layout isn't finite
 * after step 5 gets (0, 0) at every UV vertex (zero_if_not_finite) and is
 * counted (ParamReport::zeroed). Pins: the projections ignore them, Tutte+SD
 * at step 4 keeps them (ChainChartReport::pinned_faces_projected).
 *
 * Determinism (P1): the steps run in a fixed order, the methods are
 * deterministic, and the chain's own loops are sequential. */

#include <cstdint>
#include <span>
#include <string_view>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/accept.h"
#include "ubertopo/uv/param/method.h"
#include "ubertopo/uv/param/tutte_sd.h"
#include "ubertopo/uv/report.h"

namespace ubertopo::uv {

/** Every step's MethodOutput, for debugging (strategy trails, iterations,
 * energies stay here, not in the report). Index: step - 1. Steps 1-3 are on
 * ParamResult::charts, 4 and 5 on ParamResult::faces. */
struct ChainDebug {
  MethodOutput step[5];
};

struct ChainOptions {
  /* null: the registry's ABF++, LSCM, Tutte+SD and the built-in FaceMethod.
   * Tests put stub methods here to force each step. */
  const Method *requested = nullptr;
  const Method *lscm = nullptr;
  const Method *tutte_sd = nullptr;
  const Method *faces = nullptr; /* step 4; must read ChartMode::Faces */
  /* Acceptance for a method that returns no ChartReport (a test stub), as
   * if each Ok chart were solved and converged. The real stages run their
   * own acceptance, bound on. */
  AcceptOptions stub_accept;
  ChainDebug *debug = nullptr;
  /* §4.6's feedback order (W14), one byte per chart of the seam set. A chart
   * that step 1 rejects only for the bound or a self-overlap
   * (wants_feedback) stops there and is left for feedback if its byte is 1
   * (ChainChartReport::to_feedback), or skips steps 2-3 and takes step 4 if
   * it is 0 (its feedback rounds are spent). A chart that step 1 rejected
   * for another reason goes on to steps 2-3; if they reject it only for the
   * bound or a self-overlap, it too is left for feedback (byte 1) before
   * step 4 (ChainChartReport::feedback_step). Empty: W13's order, steps
   * 2-3 first, no feedback. The seam pipeline (seam_pipeline.h) sets it. */
  std::span<const uint8_t> feedback;
  /* The planar fast path (§4.4, W15), one byte per chart of the seam set: a
   * chart whose byte is 1 takes PlaneMethod at step 1 instead of the
   * requested method (the two run on their own charts and are merged into
   * one step-1 output, which ChainDebug::step[0] holds). A chart the plane
   * method rejects goes on as any step-1 rejection does. Empty: none. The
   * seam pipeline sets it for coplanar, unpinned charts (chart_is_coplanar). */
  std::span<const uint8_t> planar;
};

struct ParamResult {
  ChartSet charts;        /* the seam charts (steps 1-3) */
  ChartSet faces;         /* one-face charts over the charts that reached step 4 */
  MethodFlips flips;      /* the seam chart set's flip pass (parameterize) */
  litestl::util::Vector<litestl::math::float2> uv;      /* per UV vertex of charts; unset where a chart reached step 4 */
  litestl::util::Vector<litestl::math::float2> face_uv; /* per UV vertex of faces */
  litestl::util::Vector<litestl::math::float2> corner_uv; /* the final layout, per corner of charts; all finite */
  ParamReport report;
};

/** Step 4's method: a planar face projected onto the plane of its area
 * vector, a bent one by Tutte+SD; acceptance with the bound off. Reads
 * ChartMode::Faces. A face is planar if face_proj_axis < 0, or if @p flat
 * says so. */
class FaceMethod final : public Method {
public:
  TutteSdOptions sd;
  /** One byte per chart: its face isn't bent, though it may have a projection
   * axis (topo/flat_enough.h). Empty: the axis decides. */
  std::span<const uint8_t> flat;

  const char *name() const override
  {
    return "faces";
  }
  const char *description() const override
  {
    return "one face per chart: planar faces projected isometrically, others by Tutte+SD (chain step 4, W13)";
  }
  MethodTraits traits() const override
  {
    MethodTraits t;
    t.charts = ChartMode::Faces;
    t.param = true;
    return t;
  }
  void run(const MethodInput &in, MethodOutput &out) const override;
};

/** The planar fast path (W15): each chart projected onto the plane of its
 * area vector (layout_plane: an isometry on a planar chart), acceptance with
 * the bound on. Ignores pins. Reads the seam chart set. */
class PlaneMethod final : public Method {
public:
  const char *name() const override
  {
    return "plane";
  }
  const char *description() const override
  {
    return "a coplanar chart projected onto its plane (the planar fast path, W15)";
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

/** Step 5's method: each face chart projected along @p axis[chart] (0-2;
 * anything else fails the chart); acceptance with the bound off. */
class ProjectionMethod final : public Method {
public:
  std::span<const int8_t> axis; /* one per chart of the Faces set */

  const char *name() const override
  {
    return "projection";
  }
  const char *description() const override
  {
    return "each face along T(f)'s own axis (chain step 5, W13)";
  }
  MethodTraits traits() const override
  {
    MethodTraits t;
    t.charts = ChartMode::Faces;
    t.param = true;
    return t;
  }
  void run(const MethodInput &in, MethodOutput &out) const override;
};

/** Chart @p c of @p cs projected onto the plane of its area vector (the sum
 * of its judge triangles' cross products), wound so the judge triangles are
 * positive, placed as place_unpinned places a layout, in world UV units.
 * False if the area vector is zero or not finite. */
bool layout_plane(const ChartSet &cs, uint32_t c, litestl::util::Vector<double2> &uv);

/** Chart @p c projected along axis @p axis (0-2), mirrored if its judge
 * triangles' signed area is negative, then placed as layout_plane. False if
 * @p axis isn't 0-2. */
bool layout_axis(const ChartSet &cs, uint32_t c, int axis, litestl::util::Vector<double2> &uv);

/** One step of the chain on the charts of @p mask (one byte per chart of
 * @p cs): @p m runs once, a method without a ChartReport is judged by
 * @p stub_accept, and a chart rejected Overlaps whose own boundary doesn't
 * overlap is re-run alone (counted in @p leak_reruns). What run_chain does
 * at each of steps 1-3; the merge pass (chart/merge.h) judges a candidate
 * chart with it. @p judge_cls is classify_tris over cs.judge. */
void run_chain_step(const Method &m, const topo::ComplexBase &k, std::string_view layout, const ChartSet &cs,
                    std::span<const TriClass> judge_cls, std::span<const uint8_t> mask,
                    const AcceptOptions &stub_accept, MethodOutput &out, uint32_t &leak_reruns);

/** The last resort: if any UV in @p uv isn't finite, sets every one to
 * (0, 0) and returns true. */
bool zero_if_not_finite(std::span<litestl::math::float2> uv);

/** Runs the chain (see the header comment) on the seam chart set @p cs of
 * layout @p layout of @p k, built over @p cache (moved into out.charts).
 * Fills @p out. */
template <geom::CoordType C>
void run_chain(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache, ChartSet &&cs,
               const ChainOptions &opt, ParamResult &out);

/** The stage entry point (§4.8): builds the seam chart set of @p layout
 * over @p faces (empty: every live face) as a phase-3 stage does
 * (build_method_chart_set: AllNearDegenerate excluded, the flip pass), then
 * runs the chain. @p cache must be current for @p k. Returns the build's
 * code; on anything but Ok @p out is empty. */
template <geom::CoordType C>
ChartBuildCode parameterize(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                            const ChainOptions &opt, ParamResult &out, std::span<const uint32_t> faces = {});

#define UT_CHAIN_EXTERN(C)                                                                                         \
  extern template void run_chain<C>(const topo::Complex<C> &, std::string_view, const topo::TessCache<C> &,         \
                                    ChartSet &&, const ChainOptions &, ParamResult &);                             \
  extern template ChartBuildCode parameterize<C>(const topo::Complex<C> &, std::string_view,                        \
                                                 const topo::TessCache<C> &, const ChainOptions &, ParamResult &,   \
                                                 std::span<const uint32_t>);
UT_CHAIN_EXTERN(double)
UT_CHAIN_EXTERN(float)
UT_CHAIN_EXTERN(geom::Lattice)
#undef UT_CHAIN_EXTERN

} // namespace ubertopo::uv
