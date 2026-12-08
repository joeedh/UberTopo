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
 *     solved again. A piece laid out face by face (steps 4-5) has its chart
 *     edges added as seams (face_edges), so its faces are charts of the
 *     final set;
 *  5. each chart left for feedback is split (plan_split, feedback.h) on the
 *     layout that sent it there (step 1's, or for a chart steps 2-3
 *     rejected only for the bound or a self-overlap, theirs: chain.h); the split's edges are added seams, and its faces go to
 *     the next round. A chart that can't be split gets no more feedback.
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
 * With cuts and feedback off, the pipeline is parameterize() (bit for bit). */

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/tess_cache.h"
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
};

struct SeamResult {
  ChartSet charts; /* the final set: the scope with every added seam */
  litestl::util::Vector<litestl::math::float2> uv; /* per UV vertex of charts; all finite */
  /* added seams, ascending edge rows */
  litestl::util::Vector<uint32_t> cut_edges, split_edges, face_edges;
  MethodFlips flips; /* round 0's flip pass */
  SeamReport report;

  /** Every added seam (cut, split and face edges), ascending, unique. */
  litestl::util::Vector<uint32_t> added_seams() const;
};

/** Runs the pipeline (see the header comment) on layout @p layout of @p k
 * over @p faces (empty: every live face). @p cache must be current for
 * @p k. Returns the round-0 build's code; on anything but Ok @p out is
 * empty. */
template <geom::CoordType C>
ChartBuildCode unwrap_seams(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                            const SeamOptions &opt, SeamResult &out, std::span<const uint32_t> faces = {});

/** Sets layout @p layout's seam bit on each edge row in @p edges, creating
 * the seam column if it is missing: an outside write (P5), as
 * create_layout(k, ...) is. False if the layout doesn't exist. */
bool write_added_seams(topo::ComplexBase &k, std::string_view layout, std::span<const uint32_t> edges);

/** One line per root and per piece, for tests and debugging. */
void format_seam_report(const SeamReport &r, litestl::util::string &out);

#define UT_SEAM_EXTERN(C)                                                                                          \
  extern template ChartBuildCode unwrap_seams<C>(const topo::Complex<C> &, std::string_view,                       \
                                                 const topo::TessCache<C> &, const SeamOptions &, SeamResult &,   \
                                                 std::span<const uint32_t>);
UT_SEAM_EXTERN(double)
UT_SEAM_EXTERN(float)
UT_SEAM_EXTERN(geom::Lattice)
#undef UT_SEAM_EXTERN

} // namespace ubertopo::uv
