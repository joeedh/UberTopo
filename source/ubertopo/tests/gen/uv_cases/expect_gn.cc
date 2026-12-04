/* Expectations for cases G (thin and nearly degenerate geometry) and N
 * (numeric range); expect.h explains the table. */

#include "expect.h"

namespace ubertopo::test::uvcases::expect {

namespace {

using Q = Quantity;
using M = uv::Metric;

const Expect kTable[] = {
    /* ---- G1: near-collinear triangle (polygon 2) in a planar strip, apex height h:
     * points h = 1e-1, 1e-2, 1e-4, 1e-6, 1e-8, 1e-10, 1e-12 ---- */
    {"G1", kAllPoints, kFree, exact(), kTheory,
     "planar chart: LSCM, ABF++ and ARAP reproduce the isometry; the sliver is left out of the bound once it "
     "is thin or near-degenerate"},
    {"G1", kAllPoints, kFree | kTutteSd | kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "the isometry has no flip; near-degenerate triangles' flips are counted apart (§4.6)"},
    {"G1", pts({4, 5, 6}), kSingle | kUnwrap, refuse(Code::AllNearDegenerate, 2), kTheory,
     "h <= 2^-20 L: the sliver face's only triangle is near-degenerate, so the face is excluded (§4.8). "
     "Planar stores the sliver with zero area from h = 1e-8; Blender context: Angle Based and Conformal "
     "keep angle p95 <= 0.0097, but the sliver's log2 sigma reaches 31.6 at 1e-12"},

    /* ---- G2: a C-shaped disk whose two ends are d apart:
     * points d = 1e-3, 1e-4, 1e-6, 1e-8, 1e-10, 1e-12 ---- */
    {"G2", kAllPoints, kFree, exact(), kTheory, "planar disk: the free-boundary methods are exact"},
    {"G2", pts({0, 1, 2}), kFree | kUnwrap, bounded(Q::SelfOverlaps, 0), kBaseline,
     "the ends stay apart in float2 down to d = 1e-6: planar has no touching pair there"},
    {"G2", pts({3, 4, 5}), kUnwrap, cut(2), kJudgement,
     "an exact map makes the ends touch in float2 (planar, Angle Based and Conformal: 7 touching pairs), so "
     "the chart overlaps its own boundary and feedback splits it (D7); one split if W14's rule separates the "
     "ends"},
    {"G2", pts({3, 4, 5}), kUnwrap, bounded(Q::SelfOverlaps, 0), kTheory,
     "acceptance rejects a chart that touches itself, and the chain ends in charts of one triangle, which "
     "can't"},

    /* ---- G3: a needle (polygon 1) with a short edge s at the origin:
     * points s = 1e-1 ... 1e-12 as G1. Blender n/a (float32 positions). ---- */
    {"G3", kAllPoints, kFree, exact(), kTheory, "planar chart; the needle is left out of the bound once thin"},
    {"G3", kAllPoints, kFree | kTutteSd | kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "a needle that isn't near-degenerate must not flip"},
    {"G3", pts({4, 5, 6}), kSingle | kUnwrap, refuse(Code::AllNearDegenerate, 1), kJudgement,
     "s <= 2^-20: the needle face is excluded by the proposed threshold, although planar (centred on the "
     "needle) still stores it exactly; the owner reviews the threshold"},

    /* ---- G4: a cap (polygon 2) with an angle of pi - eps, h = tan(eps/2)/2:
     * points eps = 1e-1 ... 1e-12. Blender n/a (float32). ---- */
    {"G4", kAllPoints, kFree, exact(), kTheory, "planar chart; the cap is left out of the bound once thin"},
    {"G4", kAllPoints, kFree | kTutteSd | kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "a cap that isn't near-degenerate must not flip"},
    {"G4", pts({3, 4, 5, 6}), kSingle | kUnwrap, refuse(Code::AllNearDegenerate, 2), kTheory,
     "h = eps/4 <= 2^-20 from eps = 1e-6: the cap face is excluded (§4.8). Planar: log2 sigma off by 0.10 "
     "at eps = 1e-6, zero area from 1e-8"},

    /* ---- G5: a fan of n thin triangles: points n = 10, 100, 1000, 10000 ---- */
    {"G5", pts({0, 1}), kFree, exact(), kTheory, "planar disk of good triangles"},
    {"G5", pts({2, 3}), kFree, bounded(M::LogSigma, Stat::Max, 0x1p-10), kBaseline,
     "every triangle is a needle (2 pi / n < 2^-6), so Exact covers none; planar's float2 rounding gives "
     "1.3e-5 (n = 1000) and 1.7e-4 (n = 10^4). Blender context: Angle Based and Conformal 4.9e-5 at "
     "n = 1000, Minimum Stretch 0.77"},
    {"G5", kAllPoints, kFree | kTutte | kTutteSd | kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "planar disk; a Tutte fan with one interior vertex is convex"},

    /* ---- G6: a grid with random near-degenerate triangles (5 %), seeded ---- */
    {"G6", kAllPoints, kFree, exact(), kTheory,
     "planar chart: the isometry has zero energy whatever the weights, so the policy's springs and lower "
     "weights don't move it"},
    {"G6", kAllPoints, kFree | kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "no thin triangle flips; near-degenerate ones (k >= 20) are counted apart. Context: planar stores 6-7 "
     "slivers with zero area; Blender's Angle Based reaches angle p95 0.20 (what no policy looks like) and "
     "Conformal flips 3"},
    {"G6", kAllPoints, kUnwrap, fallback(1), kJudgement, "the requested method is accepted: no fallback"},
    /* ---- N1: the paraboloid chart translated by 2^k: points k = 10, 20, 24 ---- */
    {"N1", kAllPoints, kSingle | kUnwrap, probe("N2-p3", 0.0), kTheory,
     "the chart is centred on a point that moves with the translation (W10a's frame: the box midpoint "
     "rounded to a power-of-two grid), so its UVs are bit-identical to the untranslated chart's (N2 k = 0). "
     "W3a's centre, the mean, rounds differently once translated, so W10a must change it"},

    /* ---- N2: the paraboloid chart scaled by 2^k:
     * points k = -40, -20, -10, 0, 10, 20, 40 ---- */
    {"N2", kAllPoints, kSingle | kUnwrap, probe("N2-p3", 0.0), kTheory,
     "the chart is scaled by a power of two to a mean edge in [0.75, 1.5) (W3a), so the normalized UVs are "
     "bit-identical to k = 0's"},
    {"N2", pts({3}), kFree | kUnwrap, bounded(Q::Flipped, 0), kJudgement, "a mildly curved disk"},
    {"N2", pts({3}), kAbf | kLscm, bounded(M::Angle, Stat::P95, 0.16), kBaseline,
     "no worse than planar's 0.1502, rounded up; Blender n/a (float32)"},

    /* ---- N3: a graded planar disk, edges 4e-7 to 5e2 ---- */
    {"N3", kAllPoints, kFree, exact(), kTheory,
     "planar disk; the tiny centre rings sit at the chart's centre, where float2 holds them (planar: 7.2e-7)"},
    {"N3", kAllPoints, kTutte, exact(kExactLoose), kTheory,
     "mean-value weights reproduce a planar chart whose boundary is already on the circle (linear "
     "precision, Floater 2003); the boundary is a regular 16-gon. Looser for the 2^30 range of edges"},

    /* ---- N4: input UVs at UDIM tile t at 8 k: points t = 0, 11, 99 ---- */
    {"N4", kAllPoints, kFree, exact(), kTheory, "a flat grid"},
    {"N4", kAllPoints, kPack, bounded(Q::TexelQuant, 0x1p-7), kTheory,
     "packed into tile 99 at 8 k a texel is 2^-13 and a float ulp at 9.x is 2^-20, so rounding is at most "
     "2^-7 texel; the packer documents where this falls below 2^-4"},
};

} // namespace

std::span<const Expect> expects_gn()
{
  return kTable;
}

} // namespace ubertopo::test::uvcases::expect
