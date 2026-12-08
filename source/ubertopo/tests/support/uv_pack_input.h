#pragma once

/* Inputs for packing tests (W16): a layout's UVs per UV vertex of a chart
 * set, the front side's material per face row as pack groups, and the
 * isometric layout of a flat chart set. */

#include <cmath>
#include <string_view>

#include "litestl/attr/column.h"
#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/layout.h"

namespace ubertopo::test {

/** Layout @p layout's UV at each UV vertex's first coedge. */
inline void layout_uvs(const topo::ComplexBase &k, std::string_view layout, const uv::ChartSet &cs,
                       litestl::util::Vector<litestl::math::float2> &out)
{
  out.clear();
  const uv::LayoutView v = uv::LayoutView::of(k, layout);
  for (uint32_t u = 0; u < cs.uv_count(); u++) {
    const auto co = cs.coedges_of_uv(u);
    out.append(v && co.size() ? v.uv(co[0]) : uv::unset_uv());
  }
}

/** The front side's material (kUvTestMaterial) per face row; empty if the
 * mesh has none. */
template <typename K> void front_groups(K &k, litestl::util::Vector<uint32_t> &out)
{
  out.clear();
  const auto *mat = k.faces.sides().group().template find<litestl::attr::Column<uint32_t>>(kUvTestMaterial);
  if (!mat) {
    return;
  }
  const uint32_t n = uint32_t(k.faces.capacity());
  for (uint32_t f = 0; f < n; f++) {
    out.append((*mat)[2 * f]);
  }
}

/** Each UV vertex at its chart's centred position (x, y) in world units: the
 * isometric layout of a chart set on the plane z = 0. */
inline void iso_uvs(const uv::ChartSet &cs, litestl::util::Vector<litestl::math::float2> &out)
{
  out.clear();
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    const double s = std::ldexp(1.0, -cs.info[int(c)].scale_log2);
    for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
      out.append(litestl::math::float2(float(cs.uv_pos[int(u)][0] * s), float(cs.uv_pos[int(u)][1] * s)));
    }
  }
}

} // namespace ubertopo::test
