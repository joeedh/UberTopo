/* Expectations for cases T (topology and orientation); expect.h explains the
 * table. */

#include "expect.h"
#include "ubertopo/uv/param/defaults.h"

namespace ubertopo::test::uvcases::expect {

namespace {

using Q = Quantity;
using M = uv::Metric;

const Expect kTable[] = {
    /* ---- T1: a closed sphere, no seams: points nv = 4, 16 ---- */
    {"T1", kAllPoints, kSingle, refuse(Code::NotDisk), kTheory,
     "a closed chart: a single stage refuses it; only the pipeline cuts (§4.4)"},
    {"T1", kAllPoints, kUnwrap, cut(2), kJudgement,
     "one cut (a shortest path between far vertices) leaves a nearly closed disk far over the default bound, "
     "so feedback splits it once into two caps, each like D1 (within the bound). Blender fails to solve it "
     "(context)"},
    {"T1", kAllPoints, kUnwrap, bounded(Q::Flipped, 0), kTheory, "acceptance rejects flips (§4.6)"},

    /* ---- T2: a torus with 0, 1 or 2 seam loops: points seams = 0, 1, 2 ---- */
    {"T2", pts({0}), kSingle, refuse(Code::NotDisk), kTheory, "a closed torus has a handle"},
    {"T2", pts({0}), kUnwrap, cut(1), kTheory,
     "a tree-cotree cut graph opens a torus into one disk (§4.4)"},
    {"T2", pts({2}), kAbf | kUnwrap, bounded(M::Angle, Stat::P95, 0.48), kBlender,
     "no worse than Blender's Angle Based on the torus opened by two seams (0.383, injective) plus 25 %"},
    {"T2", pts({0}), kUnwrap, bounded(M::Angle, Stat::P95, uv::defaults::kBoundAngleP95), kJudgement,
     "the tree-cotree cut isn't the case's two seams, so p2's Blender number doesn't carry over; the default "
     "bound holds after feedback (Blender fails to solve the closed torus)"},
    {"T2", pts({1}), kFree, survive(), kJudgement,
     "one meridian loop leaves an annulus that the free-boundary methods accept, but its conformal map "
     "spans a radius ratio of about e^(2 pi R/r); Blender flips 57 (Angle Based) and 70 (Conformal) "
     "triangles here (context)"},
    {"T2", pts({1}), kUnwrap, cut(2), kJudgement,
     "the annulus is far over the default bound, so feedback splits it into two half-tubes"},
    {"T2", kAllPoints, kUnwrap, bounded(Q::Flipped, 0), kTheory, "acceptance rejects flips (§4.6)"},

    /* ---- T3: a disk with h holes: points (h, kind) = (1, 0), (3, 0), (20, 0), (1, 1), (3, 1), (20, 1);
     * kind 1 is one face with h holes (Blender n/a) ---- */
    {"T3", kAllPoints, kFree, exact(), kTheory,
     "planar disk with holes: the free-boundary methods take it as it is (§4.4)"},
    {"T3", kAllPoints, kTutte | kTutteSd, bounded(Q::Flipped, 0), kTheory,
     "Tutte fills each hole with a temporary fan, which keeps the map a convex-combination map (Floater)"},
    {"T3", kAllPoints, kUnwrap, fallback(1), kTheory, "exact on the first try"},

    /* ---- T4: bow-ties: points kind 0 (one chart pinched at a vertex), kind 1 (two charts) ---- */
    {"T4", pts({0}), kFree, exact(), kTheory, "a planar strip"},
    {"T4", pts({0}), kUnwrap, cut(2), kJudgement,
     "the exact map puts the pinch's two UV vertices at one point, a touch (planar, Angle Based and "
     "Conformal: 4 touching pairs), which counts against injectivity (owner, 2026-12-03), so feedback "
     "splits the chart"},
    {"T4", pts({0}), kUnwrap, bounded(Q::SelfOverlaps, 0), kTheory,
     "acceptance rejects a touch, and the chain ends in charts of one triangle"},
    {"T4", pts({1}), kSingle | kUnwrap, bounded(Q::Charts, 2), kTheory, "two charts touching at a vertex"},
    {"T4", pts({1}), kFree, exact(), kTheory, "two planar triangles"},

    /* ---- T5: an edge with three faces ---- */
    {"T5", kAllPoints, kSingle | kUnwrap, refuse(Code::ForcedSeam), kTheory,
     "the edge with three faces becomes a seam and is reported (§4.4)"},
    {"T5", kAllPoints, kFree, exact(), kTheory, "each page is a planar chart"},
    {"T5", kAllPoints, kPack, bounded(Q::NotInjective, 0), kTheory,
     "packed pages don't touch (Blender's packed pages touch once, context)"},

    /* ---- T6: a Moebius strip: points (n, cut) = (8, 0), (32, 0), (8, 1) ---- */
    {"T6", pts({0, 1}), kSingle, refuse(Code::NotDisk), kTheory, "not orientable"},
    {"T6", pts({0, 1}), kUnwrap, cut(1), kTheory,
     "one cut across the strip makes it orientable and a disk (§4.4)"},
    {"T6", pts({2}), kAbf, bounded(M::Angle, Stat::P95, 0.15), kBlender,
     "cut along a rung it is a twisted strip; no worse than Blender's Angle Based (0.115, injective) plus "
     "25 %"},
    {"T6", kAllPoints, kUnwrap, bounded(Q::Flipped, 0), kTheory, "acceptance rejects flips (§4.6)"},

    /* ---- T7: random fronts (seeded): points base 0 (a grid), base 1 (a sphere) ---- */
    {"T7", pts({0}), kFree, exact(), kTheory,
     "orientation comes from the breadth-first search, so random fronts cost nothing (§4.4)"},
    {"T7", pts({0}), kSingle | kUnwrap, bounded(Q::Mirrored, 0), kTheory,
     "the solve follows the chart's orientation, so nothing is mirrored (Blender mirrors seed 1's chart, "
     "context)"},
    {"T7", pts({1}), kSingle, refuse(Code::NotDisk), kTheory, "closed, as T1"},
    {"T7", pts({1}), kUnwrap, cut(2), kJudgement, "as T1"},

    /* ---- T8: a single face: points triangle, convex 7-gon, square with a hole (Blender n/a) ---- */
    {"T8", kAllPoints, kFree, exact(), kTheory, "one planar face"},
    {"T8", pts({0, 1}), kTutte, bounded(Q::Flipped, 0), kTheory,
     "no interior vertex: Tutte puts the corners on the circle in order, and any triangulation of a convex "
     "polygon is valid"},

    /* ---- T9: slits on a grid: points kind 0 (from the boundary), 1 (inside), 2 (one interior edge) ---- */
    {"T9", kAllPoints, kFree, exact(), kTheory, "a planar grid"},
    {"T9", pts({0, 1}), kUnwrap, cut(2), kJudgement,
     "the exact map closes the slit, so its two sides touch (planar: 7 and 4 pairs), and feedback splits the "
     "chart (D7)"},
    {"T9", pts({0, 1}), kUnwrap, bounded(Q::SelfOverlaps, 0), kTheory,
     "acceptance rejects a touch, and the chain ends in charts of one triangle"},
    {"T9", pts({2}), kFree | kUnwrap, bounded(Q::SelfOverlaps, 0), kTheory,
     "a one-edge slit's sides share their UV vertices, so there is no boundary to touch"},

    /* ---- T10: a closed seam loop inside a chart: an annulus and a disk ---- */
    {"T10", kAllPoints, kSingle | kUnwrap, bounded(Q::Charts, 2), kTheory, "two charts"},
    {"T10", kAllPoints, kFree, exact(), kTheory, "both planar"},

    /* ---- T11: a two-sided wall between two rooms (P6, OI-UV-7) ---- */
    {"T11", kAllPoints, kSingle | kUnwrap, refuse(Code::ForcedSeam), kTheory,
     "the wall's four edges have three faces each (§4.4)"},
    {"T11", kAllPoints, kSingle, bounded(Q::Charts, 3), kTheory,
     "the wall and two open boxes; charts per side are OI-UV-7. The pipeline makes more: the boxes exceed "
     "the default bound"},
    {"T11", kAllPoints, kUnwrap, bounded(M::Angle, Stat::P95, uv::defaults::kBoundAngleP95), kJudgement,
     "each open box has four cone vertices of 3 pi / 2; the default bound must hold, splitting a box if "
     "needed. Blender context: Angle Based 9.49 (L2 stretch 162), Minimum Stretch 2.20"},
    {"T11", kAllPoints, kUnwrap, bounded(Q::Flipped, 0), kTheory, "acceptance rejects flips (§4.6)"},

    /* ---- T12: Virtual and Aperture faces in the scope ---- */
    {"T12", kAllPoints, kSingle | kUnwrap, refuse(Code::Virtual, kCaseNamed), kTheory,
     "Virtual faces are always out of scope (§4.4)"},
    {"T12", kAllPoints, kSingle | kUnwrap, refuse(Code::Aperture, kCaseNamed), kTheory,
     "an Aperture is out of scope unless include_apertures is set"},
    {"T12", kAllPoints, kFree, exact(), kTheory, "the rest is a planar grid with a hole"},
};

} // namespace

std::span<const Expect> expects_t()
{
  return kTable;
}

} // namespace ubertopo::test::uvcases::expect
