#pragma once

/* The solver-free baselines of phase 1 (plan 2026-12-02-uv-generation W6).
 * They exercise the harness before any parameterizer exists, and their
 * numbers frame phase 2's expectations.
 *
 * reference: the layout's input UVs, measured per island (ChartMode::Islands,
 * §4.4). Each UV vertex takes its stored UV (gather_uvs: its first coedge's,
 * bit for bit). A chart with a UV vertex whose input is unset or a fault is
 * Refused ("input UVs unset or faulty"), and keeps what was gathered, so the
 * metrics flag exactly those triangles. A layout with no set UV at all is
 * Refused with no_input set. The output is the stored layout, so it is
 * packed: overlaps between islands count.
 *
 * planar: each seam chart projected onto the plane of its area-weighted
 * normal, in double, stored as float. The projection is exact (an isometry) on a planar
 * chart and folds where a curved chart turns away from the mean normal. This
 * baseline exists to show that behavior. It reads no pins and doesn't pack:
 *  - n is the sum over the chart's judge triangles of (p1 - p0) x (p2 - p0),
 *    in their fixed order, on the chart's centred positions (ChartSet::uv_pos).
 *    The triangles are wound with the chart's front, so n points to it.
 *  - A chart whose summed |cross| is 0 is Refused ("chart has no area"). One
 *    whose |n| is at most 2^-40 of it (a closed or balanced chart, where n is
 *    rounding noise) is Refused ("area-weighted normal vanishes").
 *  - The basis (planar_basis): with N = n / |n|, take the world axis a along
 *    which |N| is smallest (ties to the lower axis), e1 = normalize(a - (a.N) N)
 *    and e2 = N x e1. (e1, e2, N) is right-handed, so a triangle facing along
 *    N maps with positive UV area. For N = +z this is e1 = +x, e2 = +y: a chart
 *    in the xy plane keeps its x and y.
 *  - u = (p.e1, p.e2) with p the UV vertex's world offset from the chart's
 *    centre (ChartInfo::centre; uv_pos scaled back by 2^-scale_log2, exactly).
 *    So each chart's centre maps to the UV origin, and every chart sits there:
 *    planar output is unpacked, and overlaps between charts don't count.
 *    Centring keeps float storage accurate for charts far from the world
 *    origin (N1 translates a chart by 2^24); packing (W16) places charts.
 *  - Only sqrt, products and quotients: the result is the same, bit for bit,
 *    on every platform (P1). Charts run in parallel over fixed chunks, each
 *    writing its own UVs. */

#include <span>
#include <string_view>

#include "litestl/math/vector.h"
#include "ubertopo/uv/param/method.h"

namespace ubertopo::uv {

class ReferenceMethod final : public Method {
public:
  const char *name() const override
  {
    return "reference";
  }
  const char *description() const override
  {
    return "the layout's input UVs, measured per island";
  }
  MethodTraits traits() const override
  {
    return {ChartMode::Islands, true};
  }
  void run(const MethodInput &in, MethodOutput &out) const override;
};

class PlanarMethod final : public Method {
public:
  const char *name() const override
  {
    return "planar";
  }
  const char *description() const override
  {
    return "each seam chart projected along its area-weighted normal";
  }
  MethodTraits traits() const override
  {
    return {ChartMode::Seams, false};
  }
  void run(const MethodInput &in, MethodOutput &out) const override;
};

/** The planar baseline's in-plane basis for normal @p n (not necessarily
 * unit; see the header comment). False, with the outputs unchanged, if @p n
 * is zero or not finite. */
bool planar_basis(const litestl::math::double3 &n, litestl::math::double3 &e1, litestl::math::double3 &e2);

/** The baselines, in a fixed order (reference, planar). */
std::span<const Method *const> baseline_methods();
/** The baseline named @p name, or nullptr. */
const Method *find_baseline(std::string_view name);

} // namespace ubertopo::uv
