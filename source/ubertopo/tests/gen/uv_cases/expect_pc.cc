/* Expectations for cases P (pins and input UVs) and C (charting, seams and
 * editing); expect.h explains the table. */

#include "expect.h"
#include "ubertopo/uv/param/defaults.h"

namespace ubertopo::test::uvcases::expect {

namespace {

using Q = Quantity;
using M = uv::Metric;

const Expect kTable[] = {
    /* The pin cases share one chart: a flat 4 x 4 grid whose input UVs are
     * the isometric layout scaled by 1/8. */

    /* ---- P1: no pin, one pin, two pins at one point: points kind 0, 1, 2 ---- */
    {"P1", kAllPoints, kFree, exact(), kTheory,
     "a flat chart; without pins LSCM anchors the farthest boundary pair (§4.6)"},
    {"P1", pts({1}), kLscm | kAbf | kArap, bounded(Q::PinResidual, 0), kTheory,
     "one pin translates the result onto its target, exactly (§4.6)"},
    {"P1", pts({2}), kLscm | kAbf | kArap | kUnwrap, refuse(Code::PinsCoincide), kTheory,
     "two pins at one point fix no scale: they count as one pin, which translates the result, and the "
     "report names the pin left unmet (§4.6). Context: all three Blender methods collapse the island to "
     "a point (32 zero-area triangles)"},

    /* ---- P2: k collinear pins: points k = 3, 5 ---- */
    {"P2", kAllPoints, kLscm | kAbf, exact(), kTheory,
     "two or more pins that don't coincide are hard; collinear pins on a similarity of the isometry still "
     "fit it"},
    {"P2", kAllPoints, kLscm | kAbf | kArap, bounded(Q::PinResidual, 0), kTheory, "hard pins are fixed variables"},
    {"P2", kAllPoints, kLscm | kAbf | kUnwrap, bounded(Q::Mirrored, 0), kTheory,
     "the pins lie on an orientation-keeping similarity. Context: Blender's Minimum Stretch mirrors the "
     "chart"},

    /* ---- P3: two pins f times their isometric distance apart: points f = 2, 0.5 ---- */
    {"P3", kAllPoints, kLscm | kAbf, exact(), kTheory,
     "any two pins fit a similarity, so LSCM is exact at the pins' scale. Blender's Angle Based and "
     "Conformal agree (angle p95 3.8e-7, context)"},
    {"P3", kAllPoints, kLscm | kAbf | kArap, bounded(Q::PinResidual, 0), kTheory, "hard pins are fixed variables"},
    {"P3", kAllPoints, kArap, exact(), kJudgement, "as S5: needs ARAP to fit the pins' scale first"},

    /* ---- P4: three pins met only by a reflection ---- */
    {"P4", kAllPoints, kLscm | kAbf | kArap | kUnwrap, exact(), kJudgement,
     "if the owner accepts solving a chart mirrored when its pins demand a reflection (§15): the chart is "
     "solved with one UV axis negated, so the reflection is exact. Context: Blender's Angle Based and "
     "Conformal flip a triangle and overlap; Minimum Stretch mirrors the chart (angle p95 0.068)"},
    {"P4", kAllPoints, kLscm | kAbf | kArap | kUnwrap, bounded(Q::Mirrored, 1), kJudgement,
     "the result is reported as one mirrored chart, with no flips"},
    {"P4", kAllPoints, kTutteSd, refuse(Code::PinsUnmet), kTheory,
     "Tutte+SD keeps Tutte's orientation, so pins that need a reflection stay unmet and are reported (§4.6)"},

    /* ---- P5: interior pins only: points k = 1, 4 ---- */
    {"P5", kAllPoints, kLscm | kAbf, exact(), kTheory, "pins on a similarity of the isometry"},
    {"P5", kAllPoints, kLscm | kAbf | kArap, bounded(Q::PinResidual, 0), kTheory, "hard pins are fixed variables"},

    /* ---- P6: one UV vertex's coedges pinned to 2 or 4 targets: points targets = 2, 4 ---- */
    {"P6", kAllPoints, kSingle | kUnwrap, refuse(Code::PinConflict), kTheory,
     "the pins disagree, so the UV vertex gets a soft pin at their mean, reported (§4.2)"},
    {"P6", kAllPoints, kFree, exact(), kTheory,
     "a single pinned UV vertex only translates the result. Context: Blender's Minimum Stretch fails to "
     "solve targets = 4 and moves the pins"},

    /* ---- P7: non-finite input UVs and pin targets ---- */
    {"P7", kAllPoints, kSingle | kUnwrap, refuse(Code::PinIgnored), kTheory,
     "two pins have non-finite targets: ignored and reported; one hard pin remains (§4.2)"},
    {"P7", kAllPoints, kFree, exact(), kTheory, "one hard pin translates a flat chart"},

    /* ---- P8: a pinned chart beside an unpinned one, through packing ---- */
    {"P8", kAllPoints, kFree, exact(), kTheory, "two flat charts; the left one's two pins are on its isometry"},
    {"P8", kAllPoints, kPack, bounded(Q::PinnedRescaled, 0), kTheory,
     "a pinned chart keeps its scale and is only translated (§4.7)"},
    {"P8", kAllPoints, kPack, bounded(Q::PaddingViolations, 0), kTheory, "padding violations must be zero (§4.7)"},

    /* ---- C1: every edge a seam: points (kind, n) = (0, 4), (0, 16), (1, 8) ---- */
    {"C1", pts({0}), kSingle | kUnwrap, bounded(Q::Charts, 16), kTheory, "one chart per face"},
    {"C1", pts({1}), kSingle | kUnwrap, bounded(Q::Charts, 256), kTheory, "one chart per face"},
    {"C1", pts({2}), kSingle | kUnwrap, bounded(Q::Charts, 128), kTheory, "one chart per face"},
    {"C1", kAllPoints, kFree, exact(), kTheory, "every face is planar"},

    /* ---- C2: no seams: points a grid (disk), a cylinder (annulus), a holed torus (handle) ---- */
    {"C2", pts({0}), kFree, exact(), kTheory, "a flat disk"},
    {"C2", pts({1}), kUnwrap, bounded(M::Angle, Stat::P95, uv::defaults::kBoundAngleP95), kJudgement,
     "the default bound holds: Tutte+SD lays the uncut annulus out within it at step 3, so feedback never "
     "splits it (W14; owner, 2026-12-07)"},
    {"C2", pts({1}), kUnwrap, bounded(M::Area, Stat::P95, uv::defaults::kBoundAreaP95), kJudgement,
     "as the angle entry"},
    {"C2", pts({2}), kSingle, refuse(Code::NotDisk), kTheory, "a handle"},
    {"C2", pts({2}), kUnwrap, cut(4), kJudgement,
     "a tree-cotree cut, then feedback. Context: Blender unwraps it uncut and flips 101 triangles"},
    {"C2", kAllPoints, kUnwrap, bounded(Q::Flipped, 0), kTheory, "acceptance rejects flips (§4.6)"},

    /* ---- C3: seams that leave a handle: points torus with a patch, genus-2 slab with a rim seam,
     * the slab without seams ---- */
    {"C3", kAllPoints, kSingle, refuse(Code::NotDisk), kTheory, "a chart with a handle (or closed, genus 2)"},
    {"C3", pts({0, 1}), kUnwrap, cut(4), kJudgement, "a tree-cotree cut to a disk, then at most two feedback splits"},
    {"C3", pts({2}), kUnwrap, cut(8), kJudgement,
     "a closed genus-2 slab: a cut graph of two loops, then feedback at its cone vertices"},
    {"C3", kAllPoints, kUnwrap, bounded(Q::Flipped, 0), kTheory,
     "acceptance rejects flips. Context: Blender flips 26 to 89 triangles on the handle charts and fails "
     "to solve the closed slab"},

    /* ---- C4: meshes for automatic charting (W15): points cube, capped cylinder, sphere, torus,
     * terrain, massing model ---- */
    {"C4", pts({0}), kAutoChart, bounded(Q::Charts, 6), kJudgement, "a cube: one chart per side at most"},
    {"C4", pts({0, 5}), kAutoChart, exact(), kJudgement,
     "if W15 never merges faces across a box's edges, every chart is planar and takes the planar fast "
     "path; a chart around a cube corner has a cone of 3 pi / 2 and isn't developable"},
    {"C4", pts({1}), kAutoChart, bounded(Q::Charts, 4), kJudgement,
     "two caps and the side, cut once or twice"},
    {"C4", pts({2, 3}), kAutoChart, bounded(Q::Charts, 8), kJudgement, "a sphere or torus in a few charts"},
    {"C4", pts({4}), kAutoChart, bounded(Q::Charts, 2), kJudgement,
     "the height field is already a disk of low distortion (Blender's Angle Based: angle p95 0.028)"},
    {"C4", pts({5}), kAutoChart, bounded(Q::Charts, 11), kJudgement,
     "no more charts than K5's seams make on the same model (11 planar charts)"},
    {"C4", kAllPoints, kAutoChart, bounded(M::Angle, Stat::P95, uv::defaults::kBoundAngleP95), kJudgement,
     "every chart meets the default bound (§15)"},
    {"C4", kAllPoints, kAutoChart, bounded(Q::Flipped, 0), kTheory, "acceptance rejects flips (§4.6)"},
    {"C4", pts({0, 1, 2, 3, 5}), kSingle, refuse(Code::NotDisk), kTheory,
     "without charting the closed meshes are refused. Context: Blender fails to solve "
     "them"},

    /* ---- C5: excluded faces (no T(f)) that punch holes in a chart: points h = 1, 4 ---- */
    {"C5", kAllPoints, kSingle | kUnwrap, refuse(Code::NoTess, kCaseNamed), kTheory,
     "each face without T(f) is excluded and reported (D2)"},
    {"C5", kAllPoints, kFree, exact(), kTheory, "the rest is a planar disk with holes"},

    /* ---- C6: unwrap, edit, unwrap again (the edits are W17's test procedure, test_uv_expect_edit) ---- */
    {"C6", kAllPoints, kFree | kUnwrap, exact(), kTheory, "planar charts, before and after the edits"},
    {"C6", kAllPoints, kUnwrap, bounded(Q::UntouchedChanged, 0), kJudgement,
     "the owner (2026-12-03, plan §15 item 16): an unwrap given only the edited faces leaves every chart it "
     "doesn't touch bit for bit (coord, chart and page of the faces outside its scope, and the seams of edges "
     "with no coedge in it)"},
    {"C6", kAllPoints, kUnwrap, bounded(Q::RerunDiff, 0), kJudgement,
     "the owner (2026-12-03, plan §15 item 16): a full re-unwrap is deterministic but may differ from the "
     "first; through the editor (its kept cache) and in bulk on a fresh copy, the layouts are equal bit for "
     "bit"},
};

} // namespace

std::span<const Expect> expects_pc()
{
  return kTable;
}

} // namespace ubertopo::test::uvcases::expect
