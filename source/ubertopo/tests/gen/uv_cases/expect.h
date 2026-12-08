#pragma once

/* Phase 2's expectation table (plan 2026-12-02-uv-generation §8, W8): what
 * each pathological case (registry.h) must show under each phase-3 method
 * family. Phase 3's tests read it; uvlab shows it next to the evidence.
 *
 * An entry names a case, the points of its sweep it covers, the families it
 * applies to, one claim, the evidence behind it and a one-line reason. A
 * case point can have several entries. Every (case, point, family) also has
 * the floor, Survive, without an entry: finite output, no crash, within the
 * iteration budget, and a report that says what happened.
 *
 * The claims (§8.2):
 *  - Exact(tol): max |log2 sigma| <= tol over the chart's good triangles
 *    (uv/param/defaults.h's classes), measured normalized
 *    (uv::Normalization::Normalized, pinned charts too, so the claim is about
 *    shape), on the stored float2 UVs before packing: an unpinned chart as
 *    the solver leaves it (centred on its own origin, at 3-D scale), a pinned
 *    one where its pins put it. Thin and near-degenerate triangles are left
 *    out of the bound, but must not flip unless they are near-degenerate.
 *    The test uses max(tol, 2^-21 U / h), where U is the chart's largest |u|
 *    and h the smallest altitude 2A / L1 of its good triangles: a float2's
 *    rounding moves a corner by up to 2^-24 U, which changes sigma by that
 *    over the triangle's altitude, not its shortest edge.
 *  - Bounded(q <= v): a measured quantity, per family.
 *  - Refuse(code): a specific status in the report, for the faces or charts
 *    named (kCaseNamed: the faces the case's CaseOut names with that code).
 *  - Cut(n): the case's chart ends in at most n pieces after cuts and
 *    feedback, and at least one cut or split was made. (Most such charts are
 *    disks that feedback splits, not charts that topology forces to be cut.)
 *  - Fallback(step): the accepted result comes from at most this step of
 *    §4.6's chain (1 the requested method, 2 LSCM, 3 Tutte+SD, 4 one face per
 *    chart, 5 one triangle per chart).
 *  - Survive: the floor, stated explicitly where it is all a family owes.
 *  - Tbd: no claim yet; the owner decides.
 *
 * Evidence:
 *  - Theory: the reason is analysis (cited in `why`);
 *  - Blender: Blender's measured result (W7), as context only. No entry says
 *    "match Blender"; "no worse than Blender" appears only where Blender's
 *    result is clearly acceptable (P4), and its bound is Blender's value
 *    times kBlenderMargin, rounded up to two digits, because our anchors
 *    and thin-triangle policy differ from Blender's legitimately. Every
 *    point such an entry covers has Blender data, checked by test_uv_expect;
 *  - Baseline: the phase-1 baselines (reference, planar) measured it;
 *  - Judgement: a choice that needs the owner's review.
 *
 * Entries are data: one table per group of cases (expect_*.cc). */

#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>

#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/metrics/tri_metrics.h"

namespace ubertopo::test::uvcases::expect {

namespace util = litestl::util;

/** Phase 3's method families (§4.6, §4.4, §4.7), as bits. */
enum Family : uint16_t {
  kTutte = 1u << 0,   /* Tutte onto a circle, mean-value weights (a shared part and a baseline) */
  kLscm = 1u << 1,    /* LSCM, free boundary */
  kAbf = 1u << 2,     /* ABF++, then the LSCM-like reconstruction */
  kArap = 1u << 3,    /* ARAP from LSCM (Tutte if LSCM flips) */
  kTutteSd = 1u << 4, /* Tutte, then symmetric Dirichlet under the flip guard */
  kUnwrap = 1u << 5,  /* the pipeline: seams, cuts, the default chain, acceptance and feedback */
  kAutoChart = 1u << 6, /* automatic charting (W15), then the pipeline */
  kPack = 1u << 7,      /* packing (W16) */
};
inline constexpr uint16_t kFree = kLscm | kAbf | kArap; /* the free-boundary methods */
inline constexpr uint16_t kSingle = kTutte | kLscm | kAbf | kArap | kTutteSd; /* one stage, no fallback */
inline constexpr uint16_t kAllFamilies = 0xFF;

enum class Kind : uint8_t { Exact, Bounded, Refuse, Cut, Fallback, Survive, Tbd };
enum class Evidence : uint8_t { Theory, Blender, Baseline, Judgement };
inline constexpr Evidence kTheory = Evidence::Theory;
inline constexpr Evidence kBlender = Evidence::Blender;
inline constexpr Evidence kBaseline = Evidence::Baseline;
inline constexpr Evidence kJudgement = Evidence::Judgement;

/** What Bounded limits (always quantity <= v). */
enum class Quantity : uint8_t {
  Metric,        /* a uv::Metric aggregated by Stat (area-weighted, default normalization) */
  StretchGlobal, /* Sander's global L2 stretch */
  Flipped,       /* triangles flipped against their chart, near-degenerate ones not counted */
  NotInjective,  /* charts that aren't injective */
  SelfOverlaps,  /* crossing or touching boundary pairs within a chart */
  Mirrored,      /* charts mirrored as a whole */
  Charts,        /* charts after charting and cuts */
  PinResidual,   /* max |u - target| over hard pins, UV units */
  NonDelaunay,   /* interior T(f) edges of Ok planar faces that fail the 3-D test after the flip pass */
  Cloned,        /* faces cloned into the overlay (flipped) */
  ProbeDiff,     /* max |u - u_ref| in float ulps of the chart diameter against `ref`, after the undo */
  Pages,         /* atlas pages (UDIM tiles) used */
  PaddingViolations,
  Waste,         /* 1 - occupancy, over the pages used */
  TexelCv,       /* coefficient of variation of texel density over charts */
  TexelQuant,    /* max float2 rounding of a packed UV, in texels */
  MixedPages,    /* pages that hold charts of two face-side groups */
  PinnedRescaled, /* pinned charts whose scale packing changed */
  /* W17, C6 (the owner's decision, plan §15 item 16): */
  UntouchedChanged, /* rows outside a partial unwrap's scope whose coord, chart, page or seam changed, bit for bit */
  RerunDiff         /* rows whose coord, chart, page or seam differ, bit for bit, between two full re-unwraps */
};

enum class Stat : uint8_t { Max, P99, P95, P50, Mean };

/** The status a Refuse claim names. */
enum class Code : uint8_t {
  None,
  NoTess,            /* excluded: no T(f) (D2) */
  Virtual,           /* excluded: a Virtual face (§4.4) */
  Aperture,          /* excluded: an Aperture face, include_apertures off */
  AllNearDegenerate, /* excluded: every triangle of the face is near-degenerate (§4.8) */
  ForcedSeam,        /* an edge with more than two faces in scope became a seam (reported) */
  NotDisk,           /* a single stage refuses a chart that is closed, has handles or isn't orientable */
  PinConflict,       /* a UV vertex's pins disagree: a soft pin at their mean (§4.2) */
  PinIgnored,        /* a pin whose target isn't finite is ignored (§4.2) */
  PinsCoincide,      /* pins at one UV point: treated as one pin (§4.6) */
  PinsUnmet,         /* pins left unmet because meeting them needs a flip (Tutte+SD, §4.6) */
  ZeroAreaChart,     /* packing an input chart whose UV area is zero */
};

/** Refuse's poly: none, or the faces the case's CaseOut names with the code. */
inline constexpr int32_t kNoPoly = -1;
inline constexpr int32_t kCaseNamed = -2;

struct Claim {
  Kind kind = Kind::Survive;
  Quantity q = Quantity::Metric;
  uv::Metric metric = uv::Metric::LogSigma;
  Stat stat = Stat::Max;
  double v = 0.0; /* Exact: tol; Bounded: the limit; Cut: pieces; Fallback: step */
  Code code = Code::None;
  int32_t poly = kNoPoly; /* Refuse: a polygon of the case's mesh, kNoPoly or kCaseNamed */
  const char *ref = nullptr; /* ProbeDiff: the reference run, "N2-p3" */
};

/** The points a claim covers, as a mask over CaseDef::sweep. */
inline constexpr uint16_t kAllPoints = 0xFFFF;
constexpr uint16_t pts(std::initializer_list<int> l)
{
  uint16_t m = 0;
  for (const int p : l) {
    m = uint16_t(m | (1u << p));
  }
  return m;
}

struct Expect {
  const char *id = nullptr; /* the case */
  uint16_t points = kAllPoints;
  uint16_t families = 0;
  Claim claim;
  Evidence ev = Evidence::Judgement;
  const char *why = nullptr;
  /* the coordinate types the claim covers (registry.h's coord bits), of
   * those the case builds in; all by default */
  uint8_t coords = 0x7;
};

/* ---- the classes, as constructors ---- */

/** Tolerances. kExactTol: 2^-14 = 6.1e-5 in log2 sigma. The planar baseline,
 * an isometry rounded to float2, stays below 2e-5 on every planar case (D5's
 * 100-turn spiral, 1.9e-5, is the largest; F5's 64-gon 1.5e-5), and
 * Blender's Angle Based and Conformal below 5.1e-6 on S, T and F (context). */
inline constexpr double kExactTol = 0x1p-14;
/** Looser, for long accumulations (D5's strips at 100 and 1000 turns) and
 * the graded N3. */
inline constexpr double kExactLoose = 0x1p-10;
/** "No worse than Blender": the bound is Blender's value times this (review
 * finding 10; owner review §15). */
inline constexpr double kBlenderMargin = 1.25;
/** §5.3's invariance probes. ProbeDiff bounds are in float ulps of the
 * reference chart's UV diameter D, ulp(D) = 2^(floor(log2 D) - 23)
 * (uv_probe_diff.h; the owner's decision, W18b): the UVs are stored as
 * float2, so a relative bound below float resolution (W18's 2^-30) would fail
 * on a single rounding flip. A power-of-two scale or a representable
 * translation gives bit-identical UVs (0). Other exact transforms (axis
 * permutations, reordering) change the order of sums, so they get
 * kProbeUlps: one storage rounding of each coordinate of a UV within 4 D of
 * the origin is at most 4 ulp(D) per axis, under 6 ulp(D) in all, plus slack
 * for the rigid fit. That is about 2^-21 to 2^-20 of D. */
inline constexpr double kProbeUlps = 8.0;

constexpr Claim exact(double tol = kExactTol)
{
  Claim c;
  c.kind = Kind::Exact;
  c.metric = uv::Metric::LogSigma;
  c.v = tol;
  return c;
}
constexpr Claim bounded(Quantity q, double v)
{
  Claim c;
  c.kind = Kind::Bounded;
  c.q = q;
  c.v = v;
  return c;
}
constexpr Claim bounded(uv::Metric m, Stat s, double v)
{
  Claim c;
  c.kind = Kind::Bounded;
  c.q = Quantity::Metric;
  c.metric = m;
  c.stat = s;
  c.v = v;
  return c;
}
constexpr Claim probe(const char *ref, double v)
{
  Claim c;
  c.kind = Kind::Bounded;
  c.q = Quantity::ProbeDiff;
  c.ref = ref;
  c.v = v;
  return c;
}
constexpr Claim refuse(Code code, int32_t poly = kNoPoly)
{
  Claim c;
  c.kind = Kind::Refuse;
  c.code = code;
  c.poly = poly;
  return c;
}
constexpr Claim cut(int pieces)
{
  Claim c;
  c.kind = Kind::Cut;
  c.v = double(pieces);
  return c;
}
constexpr Claim fallback(int step)
{
  Claim c;
  c.kind = Kind::Fallback;
  c.v = double(step);
  return c;
}
constexpr Claim survive()
{
  return Claim{};
}
constexpr Claim tbd()
{
  Claim c;
  c.kind = Kind::Tbd;
  return c;
}

/* ---- the table ---- */

/** Every entry, in catalogue order (G, N, T, F, S, D, P, C, K, Z). */
std::span<const Expect> all_expects();

/** The entries for @p id that cover sweep point @p point. */
void find(std::string_view id, uint32_t point, util::Vector<const Expect *> &out);

/** Checks one entry: a known case, points within its sweep, a family, a
 * well-formed claim (a finite positive tolerance, a step in 1..5, a code for
 * Refuse, a reference for ProbeDiff), and a reason. Empty if fine, else what
 * is wrong. */
util::string check(const Expect &e);

/* ---- names, for reports ---- */
const char *kind_name(Kind k);
const char *evidence_name(Evidence e);
const char *quantity_name(Quantity q);
const char *stat_name(Stat s);
const char *code_name(Code c);
/** "LSCM, ABF++, ARAP" */
util::string family_names(uint16_t families);
/** The claim alone: "Exact 2^-14", "angle p95 <= 0.4", "Refuse NotDisk". */
util::string claim_text(const Claim &c);
/** One line: "LSCM, ABF++, ARAP: Exact 2^-14 [Theory] why". */
util::string describe(const Expect &e);

/* the group tables (expect_*.cc) */
std::span<const Expect> expects_gn();
std::span<const Expect> expects_t();
std::span<const Expect> expects_f();
std::span<const Expect> expects_sd();
std::span<const Expect> expects_pc();
std::span<const Expect> expects_kz();

} // namespace ubertopo::test::uvcases::expect
