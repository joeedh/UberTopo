/* The phase 1 baselines (baseline.h): reference and planar. */

#include "ubertopo/uv/param/baseline.h"

#include <cmath>

#include "litestl/util/task.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/metrics/metrics.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace task = litestl::task;
using litestl::math::double3;
using litestl::math::float2;

/* ---- reference ---- */

void ReferenceMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  UvGather g;
  util::Vector<float2> uv;
  if (!gather_uvs(*in.k, in.layout, cs, uv, &g)) {
    out.no_input = true;
    out.reason = "no such layout";
    for (int c = 0; c < out.chart.size(); c++) {
      out.chart[c] = {MethodStatus::Refused, "no such layout"};
    }
    return;
  }
  uint32_t set = 0;
  for (int u = 0; u < uv.size(); u++) {
    out.uv[u] = uv[u];
    set += finite_uv(uv[u]);
  }
  if (set == 0 && cs.uv_count() != 0) {
    out.no_input = true;
    out.reason = "no input UVs";
  }
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
      if (!finite_uv(out.uv[int(u)])) {
        out.chart[int(c)] = {MethodStatus::Refused, out.no_input ? "no input UVs" : "input UVs unset or faulty"};
        break;
      }
    }
  }
}

/* ---- planar ---- */

bool planar_basis(const double3 &n, double3 &e1, double3 &e2)
{
  const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  if (!(len > 0.0) || !std::isfinite(len)) {
    return false;
  }
  const double3 N(n[0] / len, n[1] / len, n[2] / len);
  int a = 0;
  for (int i = 1; i < 3; i++) {
    if (std::fabs(N[i]) < std::fabs(N[a])) {
      a = i;
    }
  }
  /* e1 = a - (a.N) N, normalized; N[a] is the smallest component, so
   * |e1| >= sqrt(2/3) before normalizing */
  double3 t(-N[a] * N[0], -N[a] * N[1], -N[a] * N[2]);
  t[a] += 1.0;
  const double tl = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
  e1 = double3(t[0] / tl, t[1] / tl, t[2] / tl);
  e2 = double3(N[1] * e1[2] - N[2] * e1[1], N[2] * e1[0] - N[0] * e1[2], N[0] * e1[1] - N[1] * e1[0]);
  return true;
}

namespace {

constexpr int kChartChunk = 16;
/* |n| at or below this fraction of the summed |cross| is rounding noise */
constexpr double kVanishingNormal = 0x1p-40;

void planar_chart(const ChartSet &cs, uint32_t c, MethodOutput &out)
{
  const ChartView v = cs.chart(c);
  double3 n(0.0, 0.0, 0.0);
  double area = 0.0;
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    const auto &tv = cs.judge.verts[int(t)];
    const double3 &p0 = cs.uv_pos[int(tv[0])], &p1 = cs.uv_pos[int(tv[1])], &p2 = cs.uv_pos[int(tv[2])];
    const double ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
    const double bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
    const double cx = ay * bz - az * by, cy = az * bx - ax * bz, cz = ax * by - ay * bx;
    n[0] += cx;
    n[1] += cy;
    n[2] += cz;
    area += std::sqrt(cx * cx + cy * cy + cz * cz);
  }
  if (!(area > 0.0)) {
    out.chart[int(c)] = {MethodStatus::Refused, "chart has no area"};
    return;
  }
  const double nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  double3 e1, e2;
  if (!(nl > kVanishingNormal * area) || !planar_basis(n, e1, e2)) {
    out.chart[int(c)] = {MethodStatus::Refused, "area-weighted normal vanishes"};
    return;
  }
  const double s = std::ldexp(1.0, -cs.info[int(c)].scale_log2);
  for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
    const double3 &q = cs.uv_pos[int(u)];
    const double3 p(q[0] * s, q[1] * s, q[2] * s);
    const double x = p[0] * e1[0] + p[1] * e1[1] + p[2] * e1[2];
    const double y = p[0] * e2[0] + p[1] * e2[1] + p[2] * e2[2];
    out.uv[int(u)] = float2(float(x), float(y));
  }
}

} // namespace

void PlanarMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  task::parallel_for_chunks(util::IndexRange(0, int(cs.chart_count())), kChartChunk,
                            [&](int, util::IndexRange r) {
                              for (int c : r) {
                                planar_chart(cs, uint32_t(c), out);
                              }
                            });
}

/* ---- the table ---- */

namespace {
const ReferenceMethod kReference;
const PlanarMethod kPlanar;
const Method *const kBaselines[] = {&kReference, &kPlanar};
} // namespace

std::span<const Method *const> baseline_methods()
{
  return kBaselines;
}

const Method *find_baseline(std::string_view name)
{
  for (const Method *m : kBaselines) {
    if (name == m->name()) {
      return m;
    }
  }
  return nullptr;
}

} // namespace ubertopo::uv
