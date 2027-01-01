#pragma once

/* The seam pipeline (plan 2026-12-02-uv-generation §4.4, §4.6, D7; W14,
 * plan docs/plans/2026-12-07-uv-w14-cuts-feedback.md): a layout's seam
 * charts through topology cuts, the fallback chain (uv/param/chain.h) and
 * feedback, per chart. W17's unwrap() builds on it.
 *
 * Rounds. Round 0 works on every face in scope; each later round only on
 * the faces of the charts the previous round sent to feedback:
 *  1. cut passes: build the seam chart set over the round's faces with the
 *     added seams (ChartOptions::added_seams); each chart that isn't a disk
 *     or a disk with holes gets plan_cut's edges (cut.h); rebuild; until no
 *     pass adds an edge, or max_cut_passes. A chart still not a disk takes
 *     step 4 directly (chain.h);
 *  2. the flip pass, as parameterize() runs it;
 *  3. run_chain with ChainOptions::feedback: a chart rejected at step 1
 *     only for the bound or a self-overlap is left for feedback while its
 *     root has rounds left (round < min(ceil(log2 faces), max_rounds), the
 *     root's faces counted in round 0) and it has more than one face;
 *     otherwise it takes step 4 (§4.6). Every other chart runs W13's chain,
 *     except that a chart steps 2-3 then reject only for the bound or a
 *     self-overlap is also left for feedback before step 4;
 *  4. a chart that ended (accepted at any step, or failed at step 5) is
 *     finished: its corner UVs are kept and its faces are never built or
 *     solved again. Steps 4-5 may lay out a piece face by face. The pipeline then adds the
 *     chart edges of the piece as seams (face_edges), which makes each face a
 *     chart of the final set;
 *  5. each chart left for feedback is split (plan_split, feedback.h) on the
 *     layout that sent it there (the layout of step 1, but the layout of
 *     steps 2-3 if those rejected the chart only for the bound or a self-overlap; chain.h). The edges of the split
 *     become added seams, and the faces of the chart go to the next round. A chart that can't be split gets no more
 *     feedback.
 * The final set is built like round 0's (the caller's scope, Seams,
 * AllNearDegenerate excluded) with every added seam; each UV vertex takes
 * its corners' UV (corners that disagree are counted, `inconsistent`,
 * expected 0). Every UV is finite.
 *
 * Per chart (owner, 2026-12-06): a round's chart set holds only unfinished
 * faces, so a finished chart is never rebuilt, re-solved, demoted or
 * moved, and its layout is what the chain gave it alone. Cuts and splits
 * add seams only inside the chart that needs them.
 *
 * With cuts and feedback off, the pipeline is parameterize() (bit for bit).
 *
 * Automatic charting (W15, unwrap_auto below) feeds it through three
 * options, all off by default: initial_seams (the automatic charts' seams,
 * in the root set, so each automatic chart is a root), ignore_layout_seams
 * (Auto mode) and planar_fast_path (coplanar, unpinned charts take
 * PlaneMethod at step 1, chain.h). */

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/chart/auto.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/chart/cut.h"
#include "ubertopo/uv/param/chain.h"
#include "ubertopo/uv/param/defaults.h"
#include "ubertopo/uv/report.h"

namespace ubertopo::uv {

inline constexpr int kMaxCutPasses = 4;

struct SeamOptions {
  /* the chain's methods and stub acceptance; the pipeline sets its
   * feedback and debug fields itself */
  ChainOptions chain;
  bool cuts = true;
  bool feedback = true;
  int max_rounds = defaults::kMaxFeedbackRounds;
  int max_cut_passes = kMaxCutPasses;
  /* W15 (all off by default, so the pipeline is W14's):
   * seams added before round 0, one byte per edge row (automatic charting's);
   * the root set is built with them, so each chart they make is a root */
  std::span<const uint8_t> initial_seams;
  /* the layout's seam column isn't read (ChartOptions::ignore_layout_seams;
   * cuts and splits read the layout without it): automatic charting's Auto */
  bool ignore_layout_seams = false;
  /* each round's coplanar, unpinned charts take the planar fast
   * path at step 1 (ChainOptions::planar, chart_is_coplanar in auto.h) */
  bool planar_fast_path = false;
  /* W17: Aperture faces are charted (ChartOptions::include_apertures) */
  bool include_apertures = false;
};

/** One seam chart of the input (round 0, before cuts). */
struct SeamRoot {
  ChartClass cls = ChartClass::Disk;
  CutKind cut = CutKind::None; /* the first cut it got */
  uint32_t faces = 0;
  uint32_t cuts = 0;   /* cut passes that added edges to it */
  uint32_t splits = 0; /* feedback splits */
  uint32_t pieces = 0; /* its charts in the final set (each face of a piece laid out face by face is one) */
  uint8_t rounds = 0;  /* feedback rounds it used */
  uint8_t limit = 0;   /* min(ceil(log2 faces), max_rounds) */
  ChainStep step = ChainStep::None;          /* the highest step any of its pieces ended on */
  MethodStatus status = MethodStatus::Ok;    /* Ok iff every piece is */
};

/** A chart that finished in some round. */
struct SeamPiece {
  uint32_t root = 0;
  uint32_t faces = 0;
  uint8_t round = 0;
  uint8_t exhausted = 0; /* wanted feedback, but its rounds were spent (or it couldn't be split): step 4 */
  ChainChartReport chain;
};

struct SeamReport {
  litestl::util::Vector<SeamRoot> root;
  litestl::util::Vector<SeamPiece> piece;
  std::array<uint32_t, kChainSteps> ended_at{}; /* pieces per final step */
  uint32_t rounds = 0;       /* rounds run */
  uint32_t cuts = 0;         /* charts cut (per pass) */
  uint32_t splits = 0;       /* feedback splits */
  uint32_t split_failed = 0; /* charts plan_split couldn't split */
  uint32_t exhausted = 0;    /* pieces that took step 4 after wanting feedback */
  uint32_t failed = 0;       /* pieces not accepted even at step 5 */
  uint32_t zeroed = 0;       /* faces or UVs set to (0, 0) by the chain's last resort, or here */
  uint32_t inconsistent = 0; /* UV vertices of the final set whose corners disagree (0 expected) */
  uint32_t uncovered = 0;    /* corners of the final set no piece wrote (0 expected) */
  uint32_t charted = 0;      /* round 0's charts after its cut passes: charts after charting and cuts */
  uint32_t planar = 0;       /* charts given the planar fast path, over all rounds */
  uint32_t feedback_late = 0; /* charts sent to feedback by steps 2-3 (W14's "feedback before step 4") */
};

struct SeamResult {
  ChartSet charts; /* the final set: the scope with every added seam */
  litestl::util::Vector<litestl::math::float2> uv; /* per UV vertex of charts; all finite */
  /* added seams, ascending edge rows */
  litestl::util::Vector<uint32_t> cut_edges, split_edges, face_edges;
  litestl::util::Vector<uint32_t> auto_edges; /* SeamOptions::initial_seams' edges (W15) */
  /* per face row: the index into report.piece of the piece that laid it out; NONE outside the scope */
  litestl::util::Vector<uint32_t> piece_of_face;
  MethodFlips flips; /* round 0's flip pass */
  SeamReport report;

  /** Every added seam (auto, cut, split and face edges), ascending, unique. */
  litestl::util::Vector<uint32_t> added_seams() const;
};

/** Runs the pipeline (see the header comment) on layout @p layout of @p k
 * over @p faces (empty: every live face). @p cache must be current for
 * @p k. Returns the round-0 build's code; on anything but Ok @p out is
 * empty. */
template <geom::CoordType C>
ChartBuildCode unwrap_seams(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                            const SeamOptions &opt, SeamResult &out, std::span<const uint32_t> faces = {});

/** How charts are made (§4.4 "Modes", W15). */
enum class ChartingMode : uint8_t {
  Seams,         /* the layout's seam charts: unwrap_seams as W14 built it */
  Auto,          /* the layout's seams ignored; automatic charting over the scope's components */
  SeamsThenAuto, /* the seam charts, each split further by automatic charting */
};
const char *charting_mode_name(ChartingMode m);

struct AutoOptions {
  ChartingMode mode = ChartingMode::Auto;
  AutoChartOptions charting;
  /* Controls the merge pass that follows charting (chart/merge.h, W15b), enabled by default. */
  MergeOptions merge;
  /* the pipeline's options; unwrap_auto sets initial_seams,
   * ignore_layout_seams and planar_fast_path itself for Auto and
   * SeamsThenAuto */
  SeamOptions seam;
};

/** Automatic charting, then the seam pipeline (W15, plan
 * docs/plans/2026-12-07-uv-w15-auto-charting.md). Seams: unwrap_seams with
 * opt.seam unchanged. Auto and SeamsThenAuto: the base set is built as
 * round 0's (Auto ignoring the layout's seams), auto_chart (chart/auto.h)
 * splits it, and unwrap_seams runs with its seams as initial_seams and the
 * planar fast path on, so each automatic chart is a root. Between the
 * two, the merge pass (chart/merge.h, W15b) merges neighbouring charts
 * unless opt.merge.enabled is false; it reads opt.seam.chain's requested
 * method and stub acceptance. @p charting, if given, gets auto_chart's
 * report after merging (empty in Seams mode). */
template <geom::CoordType C>
ChartBuildCode unwrap_auto(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                           const AutoOptions &opt, SeamResult &out, AutoChartReport *charting = nullptr,
                           std::span<const uint32_t> faces = {});

/** Sets layout @p layout's seam bit on each edge row in @p edges, creating
 * the seam column if it is missing: an outside write (P5), as
 * create_layout(k, ...) is. False if the layout doesn't exist. */
bool write_added_seams(topo::ComplexBase &k, std::string_view layout, std::span<const uint32_t> edges);

/** One line per root and per piece, for tests and debugging. */
void format_seam_report(const SeamReport &r, litestl::util::string &out);

#define UT_SEAM_EXTERN(C)                                                                                          \
  extern template ChartBuildCode unwrap_seams<C>(const topo::Complex<C> &, std::string_view,                       \
                                                 const topo::TessCache<C> &, const SeamOptions &, SeamResult &,   \
                                                 std::span<const uint32_t>);                                      \
  extern template ChartBuildCode unwrap_auto<C>(const topo::Complex<C> &, std::string_view,                        \
                                                const topo::TessCache<C> &, const AutoOptions &, SeamResult &,    \
                                                AutoChartReport *, std::span<const uint32_t>);
UT_SEAM_EXTERN(double)
UT_SEAM_EXTERN(float)
UT_SEAM_EXTERN(geom::Lattice)
#undef UT_SEAM_EXTERN

} // namespace ubertopo::uv
