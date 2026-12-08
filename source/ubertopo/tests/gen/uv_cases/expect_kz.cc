/* Expectations for cases K (packing) and Z (size and speed); expect.h
 * explains the table. Wall-time targets are the plan's (§8.3), checked by
 * benchmarks, not here. */

#include "expect.h"

namespace ubertopo::test::uvcases::expect {

namespace {

using Q = Quantity;
using M = uv::Metric;

const Expect kTable[] = {
    /* ---- K1: n^2 charts of two triangles each: points n = 10, 100 ---- */
    {"K1", kAllPoints, kFree, exact(), kTheory, "every chart is two planar triangles"},
    {"K1", kAllPoints, kPack, bounded(Q::PaddingViolations, 0), kTheory, "padding violations must be zero (§4.7)"},
    {"K1", kAllPoints, kPack, bounded(Q::Waste, 0.25), kJudgement,
     "equal small squares pack almost as a grid; the waste is mostly padding"},

    /* ---- K2: one large chart and many tiny ones: points count = 50, 500 ---- */
    {"K2", kAllPoints, kFree, exact(), kTheory, "planar charts"},
    {"K2", kAllPoints, kPack, bounded(Q::TexelCv, 0x1p-10), kTheory,
     "one scale for every chart: exact charts have equal texel density, up to float2 rounding"},
    {"K2", kAllPoints, kPack, bounded(Q::PaddingViolations, 0), kTheory, "padding violations must be zero (§4.7)"},

    /* ---- K3: charts of aspect 1 to 10^4 ---- */
    {"K3", kAllPoints, kFree, exact(), kTheory,
     "planar strips. Context: Blender's Minimum Stretch is off by 1.54 (angle p95) on them"},
    {"K3", kAllPoints, kPack, bounded(Q::PaddingViolations, 0), kTheory, "padding violations must be zero (§4.7)"},
    /* no Waste entry: the 625 m strip sets the density on a square page, so the strips cover about 1e-4
     * of it whatever the packer does (W16; dropped by the owner, 2026-12-08) */

    /* ---- K4: 64 charts of 2 m x 2 m that overflow a page at a fixed density ---- */
    {"K4", kAllPoints, kPack, bounded(Q::Pages, 16), kJudgement,
     "four charts a page, spilling to UDIM 1002 and on; the case's density is 1000 texels a metre (was 1024, "
     "at which four 2048-texel charts fill a 4096 page with no room for padding; §15, W16)"},
    {"K4", kAllPoints, kPack, bounded(Q::PaddingViolations, 0), kTheory, "padding violations must be zero (§4.7)"},

    /* ---- K5: a lightmap of res^2 texels with pad texels of padding:
     * points (res, pad) = (64, 2), (64, 4), (1024, 2), (1024, 4), (4096, 2), (4096, 4) ---- */
    {"K5", kAllPoints, kFree, exact(), kTheory, "11 planar charts"},
    {"K5", kAllPoints, kPack, bounded(Q::PaddingViolations, 0), kTheory,
     "padding in texels, boundaries inset by half a texel (§4.7)"},
    {"K5", kAllPoints, kPack, bounded(Q::Pages, 1), kTheory, "a lightmap fits its density to one page"},
    {"K5", pts({0}), kPack, bounded(Q::Waste, 0.6), kJudgement, "at 64^2 padding takes much of the page"},
    {"K5", pts({1}), kPack, bounded(Q::Waste, 0.75), kJudgement,
     "64^2 with 4 texels of padding: charts 2-20 texels across lose most of the page to coverage, the "
     "half-texel inset and padding (measured 0.704; owner, 2026-12-08)"},
    {"K5", pts({2, 3, 4, 5}), kPack, bounded(Q::Waste, 0.35), kJudgement, "shape packing of 11 charts"},

    /* ---- K6: grouped texture sets (two materials on face sides) ---- */
    {"K6", kAllPoints, kFree, exact(), kTheory, "two planar charts"},
    {"K6", kAllPoints, kPack, bounded(Q::MixedPages, 0), kTheory,
     "charts are grouped by the front side's material, one page set each (P6, §4.7)"},

    /* ---- K7: input UVs with zero area: points all at one point, all on a line ---- */
    {"K7", kAllPoints, kPack, refuse(Code::ZeroAreaChart), kJudgement,
     "packing the input layout as it is: a chart of zero UV area has no scale, so it is refused and "
     "reported"},
    {"K7", kAllPoints, kFree | kUnwrap, exact(), kTheory, "unwrapping ignores input UVs that aren't pinned"},

    /* ---- Z1: a grid or a sphere cut pole to pole of about `tris` triangles:
     * points (kind, tris) = (0, 1e3), (0, 1e4), (0, 1e5, long), (0, 1e6, long), then kind 1 ---- */
    {"Z1", pts({0, 1, 2, 3}), kFree, exact(), kTheory,
     "a flat grid; at 1e6 the float2 floor of expect.h applies"},
    {"Z1", pts({0, 1, 2, 3}), kTutte, bounded(Q::Flipped, 0), kTheory, "Floater's bijectivity"},
    {"Z1", pts({4}), kFree | kTutteSd | kUnwrap, bounded(Q::Flipped, 0), kBlender,
     "no worse than Blender, whose three methods are injective at 1e3"},
    {"Z1", pts({5, 6, 7}), kFree | kTutteSd, bounded(Q::Flipped, 0), kJudgement,
     "as at 1e3, where Blender is injective; no Blender data above 16 384 corners"},
    {"Z1", pts({5, 6, 7}), kUnwrap, bounded(Q::Flipped, 0), kTheory, "acceptance rejects flips (§4.6)"},
    {"Z1", pts({4}), kAbf, bounded(M::Angle, Stat::P95, 0.38), kBlender,
     "no worse than Blender's Angle Based (0.303) plus 25 %"},
    {"Z1", pts({4, 5, 6, 7}), kUnwrap, cut(4), kJudgement,
     "the cut sphere's area p95 (Blender's Angle Based: 2.85, Conformal 2.58) is over the default bound, so "
     "feedback splits it"},

    /* ---- Z2: about `faces` mixed n-gons on a flat grid: points faces = 1e3, 1e4, 1e5 (long) ---- */
    {"Z2", kAllPoints, kFree, exact(), kTheory, "a flat chart of n-gons"},
    {"Z2", kAllPoints, kTutte, bounded(Q::Flipped, 0), kTheory, "Floater's bijectivity"},
    {"Z2", kAllPoints, kUnwrap, fallback(1), kTheory, "the requested method is exact"},
};

} // namespace

std::span<const Expect> expects_kz()
{
  return kTable;
}

} // namespace ubertopo::test::uvcases::expect
