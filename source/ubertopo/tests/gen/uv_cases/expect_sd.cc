/* Expectations for cases S (shapes that flatten without distortion) and D
 * (shapes with unavoidable distortion); expect.h explains the table. */

#include "expect.h"
#include "ubertopo/uv/param/defaults.h"

namespace ubertopo::test::uvcases::expect {

namespace {

using Q = Quantity;
using M = uv::Metric;

const Expect kTable[] = {
    /* ---- S1: a planar grid, quads or random diagonals (seeded):
     * points (n, random) = (4, 0), (16, 0), (4, 1), (16, 1) ---- */
    {"S1", kAllPoints, kFree, exact(), kTheory,
     "LSCM is exact on any planar chart, and so are ABF++ and ARAP (§8.1). Context: Blender's Angle Based "
     "and Conformal reach 2.3e-6, Minimum Stretch about 1e-3 at 10 iterations"},
    {"S1", kAllPoints, kTutte, bounded(Q::Flipped, 0), kTheory,
     "mean-value weights are positive, so Tutte onto a convex boundary is bijective (Floater 2003); it is "
     "not exact, since the square boundary goes onto a circle"},
    {"S1", kAllPoints, kTutteSd, bounded(M::LogSigma, Stat::P95, 0x1p-8), kJudgement,
     "symmetric Dirichlet from Tutte approaches the isometry within its Newton budget"},
    {"S1", kAllPoints, kUnwrap, fallback(1), kTheory, "the requested method is exact"},

    /* ---- S2: a cylinder strip cut along a ruling: points nu = 8, 32 ---- */
    {"S2", kAllPoints, kFree, exact(), kTheory,
     "developable (every quad is planar). Planar refuses it (the normal vanishes); Blender's Angle Based "
     "and Conformal reach 2.4e-6 (context)"},

    /* ---- S3: a cone with a seam to its apex, and a frustum cut along a ruling ---- */
    {"S3", kAllPoints, kFree, exact(), kTheory,
     "developable: the apex is on the boundary. Planar folds it over itself (13 and 10 pairs)"},
    {"S3", kAllPoints, kFree | kUnwrap, bounded(Q::SelfOverlaps, 0), kTheory,
     "a cone's development spans less than 2 pi, so it doesn't overlap"},

    /* ---- S4: folded paper: points (kind, n) = (0, 4), (0, 32), (1, 4), (1, 8) ---- */
    {"S4", kAllPoints, kFree, exact(), kTheory, "piecewise planar and developable"},

    /* ---- S5: a planar chart with k pins on its isometric layout (scaled by 1/8 and turned):
     * points k = 2, 3, 5 ---- */
    {"S5", kAllPoints, kLscm | kAbf, exact(), kTheory,
     "two or more pins are hard (§4.6), and the pinned layout is a similarity of the isometry, so the "
     "result is that similarity"},
    {"S5", kAllPoints, kLscm | kAbf | kArap, bounded(Q::PinResidual, 0), kTheory,
     "hard pins are fixed variables, so each stored pin is its target bit for bit"},
    {"S5", kAllPoints, kArap, exact(), kJudgement,
     "ARAP's energy wants scale 1 while the pins fix 1/8; exact only if the ARAP recipe first fits the "
     "pins' similarity scale (v3 proposes it, W12)"},
    {"S5", kAllPoints, kTutteSd, refuse(Code::PinsUnmet), kJudgement,
     "Tutte+SD adds pins as soft terms and its energy wants scale 1, so pins at scale 1/8 stay partly unmet "
     "and are reported. Context: Blender's Minimum Stretch is off by 4.15 (angle p95) at k = 2"},

    /* ---- D1: a hemisphere: points nv = 4, 16 ---- */
    {"D1", kAllPoints, kLscm | kAbf, bounded(M::Area, Stat::P95, 1.0), kTheory,
     "the conformal (stereographic) map of a hemisphere scales area by 4 from pole to rim, so |log2 area| "
     "stays within 1 of the mean. Blender: 0.89 (nv = 4) and 0.95 (nv = 16)"},
    {"D1", pts({0}), kAbf, bounded(M::Angle, Stat::P95, 0.48), kBlender,
     "no worse than Blender's Angle Based (0.383, injective) plus 25 %"},
    {"D1", pts({1}), kAbf, bounded(M::Angle, Stat::P95, 0.13), kBlender,
     "no worse than Blender's Angle Based (0.0962, injective) plus 25 %"},
    {"D1", pts({0}), kLscm, bounded(M::Angle, Stat::P95, 0.45), kBlender,
     "no worse than Blender's Conformal (0.353, injective) plus 25 %"},
    {"D1", pts({1}), kLscm, bounded(M::Angle, Stat::P95, 0.12), kBlender,
     "no worse than Blender's Conformal (0.0948, injective) plus 25 %"},
    {"D1", kAllPoints, kArap, bounded(M::Area, Stat::P95, 0.5), kJudgement,
     "ARAP trades angle for area. Context: Minimum Stretch (SLIM, 10 iterations) 0.41"},
    {"D1", kAllPoints, kFree | kTutteSd | kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "a hemisphere is far from closed; every Blender method is injective here"},
    {"D1", kAllPoints, kUnwrap, fallback(1), kJudgement, "ABF++ is accepted"},

    /* ---- D2: a sphere with a hole of radius r: points r = 0.1, 0.01, 0.001, 0.0001 ---- */
    {"D2", kAllPoints, kFree, survive(), kJudgement,
     "a nearly closed chart: LSCM blows the boundary up and ABF's reconstruction folds. Context: Blender's "
     "Angle Based and Conformal flip 288 to 974 triangles, Minimum Stretch 20 to 34"},
    {"D2", kAllPoints, kUnwrap, bounded(Q::Flipped, 0), kTheory, "acceptance rejects flips (§4.6)"},
    {"D2", kAllPoints, kUnwrap, cut(4), kJudgement,
     "the default bound splits the sphere into a few caps like D1"},

    /* ---- D3: a saddle and a monkey saddle: points (kind, n) = (0, 8), (0, 32), (1, 8), (1, 32) ---- */
    {"D3", pts({0}), kAbf, bounded(M::Angle, Stat::P95, 0.12), kBlender, "Angle Based: 0.0954, plus 25 %"},
    {"D3", pts({1}), kAbf, bounded(M::Angle, Stat::P95, 0.030), kBlender, "Angle Based: 0.0238, plus 25 %"},
    {"D3", pts({2}), kAbf, bounded(M::Angle, Stat::P95, 0.38), kBlender, "Angle Based: 0.299, plus 25 %"},
    {"D3", pts({3}), kAbf, bounded(M::Angle, Stat::P95, 0.099), kBlender, "Angle Based: 0.0792, plus 25 %"},
    {"D3", pts({0}), kLscm, bounded(M::Angle, Stat::P95, 0.13), kBlender, "Conformal: 0.101, plus 25 %"},
    {"D3", pts({1}), kLscm, bounded(M::Angle, Stat::P95, 0.031), kBlender, "Conformal: 0.0244, plus 25 %"},
    {"D3", pts({2}), kLscm, bounded(M::Angle, Stat::P95, 0.46), kBlender, "Conformal: 0.364, plus 25 %"},
    {"D3", pts({3}), kLscm, bounded(M::Angle, Stat::P95, 0.12), kBlender, "Conformal: 0.0903, plus 25 %"},
    {"D3", pts({0, 1, 3}), kArap, bounded(M::Area, Stat::P95, 0.3), kJudgement,
     "context: Minimum Stretch 0.15 to 0.29"},
    {"D3", pts({2}), kArap, bounded(M::Area, Stat::P95, 0.35), kJudgement,
     "ARAP's minimizer on the steep saddle measures 0.330 (0.3297 with Newton run to convergence): it trades "
     "area for angle more than Minimum Stretch (0.15 to 0.29) does. Widened from 0.3 (owner, 2026-12-05)"},
    {"D3", kAllPoints, kFree | kTutteSd | kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "open height fields; every Blender method is injective here"},

    /* ---- D4: a spike of height H in a flat grid: points H = 1, 8, 64, 512 ---- */
    {"D4", pts({0}), kAbf | kUnwrap, bounded(M::Angle, Stat::P95, 0.53), kBlender,
     "no worse than Blender's Angle Based (0.422, injective) plus 25 %"},
    {"D4", pts({1, 2, 3}), kUnwrap, cut(3), kJudgement,
     "a tall spike can't flatten within the default bound (Angle Based: angle p95 2.8 to 8.8); a split "
     "through it puts the apex on a boundary, like S3's cone"},
    {"D4", kAllPoints, kAbf | kArap | kTutteSd | kUnwrap, bounded(Q::Flipped, 0), kJudgement,
     "Blender's Angle Based stays injective at every height (Conformal flips 4 from H = 64)"},

    /* ---- D5: a planar spiral strip and a helix strip: points (kind, turns) = (0, 10), (0, 100),
     * (0, 1000, long), (1, 10), (1, 100), (1, 1000, long) ---- */
    {"D5", pts({0}), kFree, exact(), kTheory, "the spiral is planar"},
    {"D5", pts({1, 2}), kFree, exact(kExactLoose), kTheory,
     "planar, with error accumulating along 1600 quads (planar baseline 1.9e-5 at 100 turns; Blender's "
     "Angle Based 2.4e-4 after packing, context)"},
    {"D5", pts({0, 1, 2}), kFree | kUnwrap, bounded(Q::SelfOverlaps, 0), kTheory,
     "the spiral's turns don't overlap"},
    {"D5", pts({3}), kFree, exact(), kTheory,
     "a one-row strip has no interior vertex, so it is developable (Blender's Angle Based: 6.2e-4)"},
    {"D5", pts({4, 5}), kFree, exact(kExactLoose), kTheory,
     "developable as p3, with error accumulating along 1600 and 16000 quads, as for the spiral"},
    {"D5", pts({3, 4, 5}), kUnwrap, bounded(Q::SelfOverlaps, 0), kTheory,
     "the exact development curls more than once a turn (Angle Based: 2880 pairs at 10 turns); acceptance "
     "rejects that, and the chain ends in charts of one triangle"},
    {"D5", pts({3}), kUnwrap, cut(16), kJudgement, "a piece per turn, rounded up to a power of two (each feedback round splits every failing piece)"},
    {"D5", pts({4}), kUnwrap, cut(128), kJudgement, "a piece per turn, rounded up to a power of two (each feedback round splits every failing piece)"},
    {"D5", pts({5}), kUnwrap, cut(1024), kJudgement, "a piece per turn, rounded up to a power of two (each feedback round splits every failing piece)"},

    /* ---- D6: a cusp z = h sqrt(rho): points h = 1, 4 ---- */
    {"D6", kAllPoints, kLscm | kAbf, survive(), kJudgement,
     "the cusp's metric is singular at the pole. Context: Angle Based flips 15 and 107 triangles, "
     "Conformal 50 and 107"},
    {"D6", kAllPoints, kTutteSd | kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "the flip guard keeps Tutte's flip-free start flip-free (§4.6); acceptance rejects flips"},
    {"D6", pts({0}), kTutteSd, bounded(M::Angle, Stat::P95, 0.87), kBlender,
     "no worse than Blender's Minimum Stretch (0.693, injective) plus 25 %; Minimum Stretch stops at 10 "
     "iterations, so Tutte+SD converged should do better"},
    {"D6", pts({1}), kUnwrap, bounded(M::Angle, Stat::P95, uv::defaults::kBoundAngleP95), kJudgement,
     "the default bound holds after feedback puts the cusp on a boundary. Context: Minimum Stretch is "
     "injective but at 2.65, which isn't clearly acceptable"},
};

} // namespace

std::span<const Expect> expects_sd()
{
  return kTable;
}

} // namespace ubertopo::test::uvcases::expect
