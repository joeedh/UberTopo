/* Expectations for cases F (faces and tessellation); expect.h explains the
 * table. */

#include "expect.h"

#include "registry.h"

namespace ubertopo::test::uvcases::expect {

namespace {

using Q = Quantity;
using M = uv::Metric;

const Expect kTable[] = {
    /* ---- F1: one planar face: points L hexagon, star 5, star 16, comb 4, comb 32 ---- */
    {"F1", kAllPoints, kFree, exact(), kTheory,
     "one planar face. Context: Blender's Conformal on the 32-tooth comb is 1.9e-4 after packing, and "
     "Minimum Stretch folds it (1 flip, 6 overlaps)"},
    {"F1", kAllPoints, kTutte, bounded(Q::Flipped, 0), kTheory,
     "no interior vertex: the corners go onto the circle in order, so even a concave polygon's "
     "triangulation stays valid"},
    {"F1", kAllPoints, kFree | kUnwrap, bounded(Q::SelfOverlaps, 0), kTheory,
     "the isometric image of a simple polygon is simple"},

    /* ---- F2: planar faces whose loops cross or touch (no T(f), D2): points kind 0 to 5;
     * kind 0 (a pentagram) stands alone ---- */
    {"F2", kAllPoints, kSingle | kUnwrap, refuse(Code::NoTess, kCaseNamed), kTheory,
     "the face has no T(f): excluded and reported, its UVs left as they were (D2, §4.8)"},
    {"F2", pts({1, 2, 3, 4, 5}), kFree, exact(), kTheory, "the good quad beside it"},

    /* ---- F3: sheared planar rhombi whose T(f) diagonals fail the 3-D Delaunay test:
     * points (a, axis) = (0.5, z), (0.75, z), (0.9375, z), (0.75, x), (0.75, y) ---- */
    {"F3", kAllPoints, kFree, exact(), kTheory,
     "planar chart; flips change only the operator, and T(f) is judged (P3)"},
    {"F3", kAllPoints, kSingle | kUnwrap, bounded(Q::NonDelaunay, 0), kTheory,
     "Lawson flips on planar faces make every interior edge pass the 3-D test (W5 counts 16 failing edges "
     "before)"},
    {"F3", pts({3, 4}), kSingle | kUnwrap, probe("F3-p1", kProbeUlps), kTheory,
     "the axis permutation is exact and ties break by persistent ID, so these equal p1 up to the "
     "permutation and the rounding of dot products summed in another order"},

    /* ---- F4: a non-planar quad strip: points h = 1/16, 1/4, 1 ---- */
    {"F4", kAllPoints, kSingle | kUnwrap, bounded(Q::Cloned, 0), kTheory,
     "projected faces are never flipped (P3)"},
    {"F4", kAllPoints, kFree, exact(), kTheory,
     "a strip of triangles has no interior vertex, so it is developable. Context: Blender's Angle Based and "
     "Conformal are exact at h = 1/16 and 1/4 (1.2e-6)"},
    {"F4", pts({2}), kUnwrap, bounded(Q::SelfOverlaps, 0), kTheory,
     "at h = 1 the exact unfolding overlaps itself (Angle Based and Conformal: 8 pairs); acceptance rejects "
     "that, and the chain ends in charts of one triangle, which can't overlap themselves"},
    {"F4", pts({2}), kUnwrap, cut(4), kJudgement, "a few pieces suffice"},

    /* ---- F5: one regular n-gon: points planar n = 3, 4, 8, 64, 1000, then wavy n = 8, 64, 1000 ---- */
    {"F5", kAllPoints, kFree, exact(), kTheory,
     "a planar n-gon is a planar chart; a wavy one has no interior vertex in T(f), so it is developable"},
    {"F5", pts({0, 1}), kTutte, exact(), kTheory, "a regular polygon is already on its circle, by arc length"},
    {"F5", pts({2, 3, 4}), kTutte, exact(), kTheory,
     "a regular polygon is already on its circle, by arc length. Double and float only: the Lattice snap "
     "moves the 8-, 64- and 1000-gon's corners beyond Exact's tolerance (owner, 2026-12-04)",
     kDouble | kFloat},
    {"F5", kAllPoints, kFree | kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "the exact map has no flip; at n = 1000 every triangle is thin. Context: Blender's Angle Based and "
     "Conformal flip 132 triangles of the planar 1000-gon"},
    {"F5", pts({5, 6, 7}), kAbf, bounded(M::Angle, Stat::P95, kExactTol), kTheory,
     "Blender's numbers on the wavy n-gons (0.33 to 0.55, with flips) aren't evidence: it triangulates "
     "the n-gon its own way (P4), and a non-planar n-gon's surface depends on its triangulation"},

    /* ---- F6: a face with h holes inside a chart: points h = 1, 2 (Blender n/a) ---- */
    {"F6", kAllPoints, kFree, exact(), kTheory, "a planar chart with holes in one face"},
    {"F6", kAllPoints, kTutte | kTutteSd, bounded(Q::Flipped, 0), kTheory, "holes are filled for Tutte (§4.4)"},
};

} // namespace

std::span<const Expect> expects_f()
{
  return kTable;
}

} // namespace ubertopo::test::uvcases::expect
