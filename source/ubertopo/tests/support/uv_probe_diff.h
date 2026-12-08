#pragma once

/* Compares two UV results of one case, a reference and a probe (W18;
 * docs/plans/2026-12-08-uv-w18-probes.md): the probe's mesh is the
 * reference's under one of uv_probe.h's transforms, and corners correspond
 * through the probe's corner map (new corner -> reference corner).
 *
 * Per corner, each side's UV vertex is found through the side's coedge_of
 * (UvBuildReport) and its chart set. The UVs are compared per reference
 * chart, the probe's scaled by @p undo_scale first (2^-k under a scale by
 * 2^k), relative to the reference chart's UV diameter D (its UVs' bounding
 * box diagonal):
 *  - direct: max |s u_probe - u_ref| / D;
 *  - aligned: the same after the best 2-D rigid fit (rotation and
 *    translation, least squares) of the probe chart onto the reference's,
 *    the measure of the table's ProbeDiff (§5.3: "the same UVs up to the
 *    applied similarity");
 *  - mirrored: charts that a fit with a reflection matches much better;
 *  - bit-identical: every corner's s u_probe equals u_ref bit for bit.
 *  - direct_ulps, aligned_ulps: the same differences (not divided by D) in
 *    float ulps of D, ulp(D) = 2^(floor(log2 D) - 23). The stored UVs are
 *    float2, so a reordered sum shows up as a few ulps; the table's
 *    ProbeDiff bounds are in these units (expect.h, kProbeUlps; W18b).
 * Structure: chart counts, whether the reference chart -> probe chart map
 * is one to one, and corners in a chart on one side only. Flips: judge
 * triangles whose signed UV area is below -2^-20 D^2 on each side. T(f):
 * with @p rows_match (the probe's vertex and face rows are the reference's,
 * as when IDs are kept), the probe's judge triangles that the reference
 * doesn't have, by face row and vertex rows (a changed diagonal).
 *
 * Measures only: nothing here decides a verdict. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/types.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/layout.h"

namespace ubertopo::test::uvprobe {

/** One side of a comparison. */
struct ProbeSide {
  const uv::ChartSet *cs = nullptr;
  std::span<const litestl::math::float2> uv; /* one per UV vertex of cs */
  std::span<const uint32_t> coedge_of;       /* mesh corner -> coedge row */
};

struct ProbeDiffResult {
  uint32_t charts_ref = 0, charts_probe = 0;
  uint32_t corners = 0;        /* compared: in a chart on both sides */
  uint32_t one_sided = 0;      /* in a chart on one side only */
  uint32_t nonfinite = 0;      /* compared corners with a non-finite UV on either side */
  bool same_structure = true;  /* charts one to one, no one-sided corner */
  bool bit_identical = true;   /* every compared corner equal after the undo */
  double direct = 0.0, aligned = 0.0;
  double direct_ulps = 0.0, aligned_ulps = 0.0; /* in float ulps of D */
  double worst_angle = 0.0;    /* |rotation| of the fit, radians, of the chart with the largest aligned */
  uint32_t mirrored = 0;
  uint32_t flipped_ref = 0, flipped_probe = 0;
  int32_t tf_changed = -1; /* -1: not compared (rows don't match) */
};

namespace probe_diff_detail {

using litestl::math::float2;
namespace util = litestl::util;

/* UV vertex of each coedge row (NONE: none) and chart of each UV vertex */
inline void index_side(const uv::ChartSet &cs, util::Vector<uint32_t> &uv_of_coedge, util::Vector<uint32_t> &chart_of_uv)
{
  uint32_t cap = 0;
  for (const uint32_t c : cs.uv_coedges) {
    cap = std::max(cap, c + 1);
  }
  uv_of_coedge.resize(int(cap));
  for (int i = 0; i < uv_of_coedge.size(); i++) {
    uv_of_coedge[i] = topo::NONE;
  }
  for (uint32_t u = 0; u < cs.uv_count(); u++) {
    for (const uint32_t c : cs.coedges_of_uv(u)) {
      uv_of_coedge[int(c)] = u;
    }
  }
  chart_of_uv.resize(int(cs.uv_count()));
  for (uint32_t ch = 0; ch < cs.chart_count(); ch++) {
    for (uint32_t u = cs.uv_off[int(ch)]; u < cs.uv_off[int(ch) + 1]; u++) {
      chart_of_uv[int(u)] = ch;
    }
  }
}

inline uint32_t uv_of_corner(const ProbeSide &s, const util::Vector<uint32_t> &uv_of_coedge, uint32_t corner)
{
  if (corner >= s.coedge_of.size()) {
    return topo::NONE;
  }
  const uint32_t co = s.coedge_of[corner];
  return co < uint32_t(uv_of_coedge.size()) ? uv_of_coedge[int(co)] : topo::NONE;
}

/* UV diameter of each chart */
inline void diameters(const uv::ChartSet &cs, std::span<const float2> uv, util::Vector<double> &out)
{
  out.resize(int(cs.chart_count()));
  for (uint32_t ch = 0; ch < cs.chart_count(); ch++) {
    double lo[2] = {HUGE_VAL, HUGE_VAL}, hi[2] = {-HUGE_VAL, -HUGE_VAL};
    for (uint32_t u = cs.uv_off[int(ch)]; u < cs.uv_off[int(ch) + 1]; u++) {
      for (int a = 0; a < 2; a++) {
        if (std::isfinite(uv[u][a])) {
          lo[a] = std::min(lo[a], double(uv[u][a]));
          hi[a] = std::max(hi[a], double(uv[u][a]));
        }
      }
    }
    const double dx = hi[0] - lo[0], dy = hi[1] - lo[1];
    out[int(ch)] = hi[0] >= lo[0] && hi[1] >= lo[1] ? std::sqrt(dx * dx + dy * dy) : 0.0;
  }
}

/* judge triangles clearly flipped (2A < -2^-20 D^2) */
inline uint32_t flipped(const uv::ChartSet &cs, std::span<const float2> uv, const util::Vector<double> &diam)
{
  uint32_t n = 0;
  for (uint32_t ch = 0; ch < cs.chart_count(); ch++) {
    const double d = diam[int(ch)];
    for (uint32_t t = cs.judge.chart_off[int(ch)]; t < cs.judge.chart_off[int(ch) + 1]; t++) {
      const auto &v = cs.judge.verts[int(t)];
      const double ax = uv[v[0]][0], ay = uv[v[0]][1];
      const double a2 = (double(uv[v[1]][0]) - ax) * (double(uv[v[2]][1]) - ay) -
                        (double(uv[v[1]][1]) - ay) * (double(uv[v[2]][0]) - ax);
      n += a2 < -0x1p-20 * d * d;
    }
  }
  return n;
}

/* each judge triangle as (face row, sorted vertex rows), sorted */
inline void tri_keys(const uv::ChartSet &cs, util::Vector<std::array<uint32_t, 4>> &out)
{
  out.clear();
  for (uint32_t t = 0; t < cs.judge.size(); t++) {
    const auto &v = cs.judge.verts[int(t)];
    std::array<uint32_t, 3> r = {cs.uv_vert[v[0]], cs.uv_vert[v[1]], cs.uv_vert[v[2]]};
    std::sort(r.begin(), r.end());
    out.append({cs.judge.face[int(t)], r[0], r[1], r[2]});
  }
  std::sort(out.begin(), out.end());
}

struct Pair {
  double ax, ay, bx, by; /* probe (undone), reference */
};

/* the best rigid fit of @p ps's a onto b (reflected first if @p mirror):
 * its largest residual and rotation angle */
inline double fit(std::span<const Pair> ps, bool mirror, double &angle)
{
  double ca[2] = {0, 0}, cb[2] = {0, 0};
  for (const Pair &p : ps) {
    ca[0] += p.ax;
    ca[1] += mirror ? -p.ay : p.ay;
    cb[0] += p.bx;
    cb[1] += p.by;
  }
  const double n = double(ps.size());
  for (int i = 0; i < 2; i++) {
    ca[i] /= n;
    cb[i] /= n;
  }
  double sdot = 0.0, scross = 0.0;
  for (const Pair &p : ps) {
    const double ax = p.ax - ca[0], ay = (mirror ? -p.ay : p.ay) - ca[1];
    const double bx = p.bx - cb[0], by = p.by - cb[1];
    sdot += ax * bx + ay * by;
    scross += ax * by - ay * bx;
  }
  angle = std::atan2(scross, sdot);
  const double c = std::cos(angle), s = std::sin(angle);
  double worst = 0.0;
  for (const Pair &p : ps) {
    const double ax = p.ax - ca[0], ay = (mirror ? -p.ay : p.ay) - ca[1];
    const double rx = c * ax - s * ay + cb[0] - p.bx, ry = s * ax + c * ay + cb[1] - p.by;
    worst = std::max(worst, std::sqrt(rx * rx + ry * ry));
  }
  return worst;
}

} // namespace probe_diff_detail

/** Compares @p probe with @p ref (see the header comment). @p corner_src:
 * the reference corner of each probe corner; empty: the same index. */
inline void probe_diff(const ProbeSide &ref, const ProbeSide &probe, std::span<const uint32_t> corner_src,
                       double undo_scale, ProbeDiffResult &out, bool rows_match = false)
{
  using namespace probe_diff_detail;
  out = ProbeDiffResult();
  out.charts_ref = ref.cs->chart_count();
  out.charts_probe = probe.cs->chart_count();
  util::Vector<uint32_t> ruv, rchart, puv, pchart;
  index_side(*ref.cs, ruv, rchart);
  index_side(*probe.cs, puv, pchart);
  util::Vector<double> rdiam, pdiam;
  diameters(*ref.cs, ref.uv, rdiam);
  diameters(*probe.cs, probe.uv, pdiam);
  out.flipped_ref = flipped(*ref.cs, ref.uv, rdiam);
  out.flipped_probe = flipped(*probe.cs, probe.uv, pdiam);

  if (rows_match) {
    util::Vector<std::array<uint32_t, 4>> kr, kp;
    tri_keys(*ref.cs, kr);
    tri_keys(*probe.cs, kp);
    int32_t n = 0;
    int i = 0;
    for (const auto &key : kp) {
      while (i < kr.size() && kr[i] < key) {
        i++;
      }
      if (i < kr.size() && kr[i] == key) {
        i++;
      }
      else {
        n++;
      }
    }
    out.tf_changed = n;
  }

  const uint32_t nref = out.charts_ref;
  util::Vector<uint32_t> map_rp, map_pr; /* chart maps */
  map_rp.resize(int(nref));
  for (int i = 0; i < map_rp.size(); i++) {
    map_rp[i] = topo::NONE;
  }
  map_pr.resize(int(out.charts_probe));
  for (int i = 0; i < map_pr.size(); i++) {
    map_pr[i] = topo::NONE;
  }
  util::Vector<util::Vector<Pair>> pairs;
  pairs.resize(int(nref));
  if (out.charts_ref != out.charts_probe) {
    out.same_structure = false;
  }
  const uint32_t ncorner = uint32_t(probe.coedge_of.size());
  for (uint32_t cp = 0; cp < ncorner; cp++) {
    const uint32_t cr = corner_src.size() ? corner_src[cp] : cp;
    const uint32_t ur = uv_of_corner(ref, ruv, cr), up = uv_of_corner(probe, puv, cp);
    if ((ur == topo::NONE) != (up == topo::NONE)) {
      out.one_sided++;
      out.same_structure = false;
      continue;
    }
    if (ur == topo::NONE) {
      continue;
    }
    const uint32_t chr = rchart[int(ur)], chp = pchart[int(up)];
    if (map_rp[int(chr)] == topo::NONE && map_pr[int(chp)] == topo::NONE) {
      map_rp[int(chr)] = chp;
      map_pr[int(chp)] = chr;
    }
    else if (map_rp[int(chr)] != chp || map_pr[int(chp)] != chr) {
      out.same_structure = false;
    }
    out.corners++;
    const float2 a = probe.uv[up], b = ref.uv[ur];
    if (!std::isfinite(a[0]) || !std::isfinite(a[1]) || !std::isfinite(b[0]) || !std::isfinite(b[1])) {
      out.nonfinite++;
      out.bit_identical = false;
      continue;
    }
    const float2 au(float(double(a[0]) * undo_scale), float(double(a[1]) * undo_scale));
    out.bit_identical = out.bit_identical && memcmp(&au, &b, sizeof(float2)) == 0;
    Pair p{double(a[0]) * undo_scale, double(a[1]) * undo_scale, double(b[0]), double(b[1])};
    pairs[int(chr)].append(p);
  }
  for (uint32_t ch = 0; ch < nref; ch++) {
    const util::Vector<Pair> &ps = pairs[int(ch)];
    if (ps.size() == 0) {
      continue;
    }
    const double d = rdiam[int(ch)] > 0.0 ? rdiam[int(ch)] : 1.0;
    double direct = 0.0;
    for (const Pair &p : ps) {
      const double dx = p.ax - p.bx, dy = p.ay - p.by;
      direct = std::max(direct, std::sqrt(dx * dx + dy * dy));
    }
    const double ulp = std::ldexp(1.0, std::ilogb(d) - 23); /* float ulp of D */
    out.direct = std::max(out.direct, direct / d);
    out.direct_ulps = std::max(out.direct_ulps, direct / ulp);
    double angle = 0.0, angle_m = 0.0;
    const std::span<const Pair> sp(ps.data(), ps.size());
    const double plain = std::min(fit(sp, false, angle), direct);
    const double mirrored = fit(sp, true, angle_m);
    if (ps.size() >= 3 && plain > 0x1p-10 * d && mirrored < 0.5 * plain) {
      out.mirrored++;
    }
    out.aligned_ulps = std::max(out.aligned_ulps, plain / ulp);
    if (plain / d >= out.aligned) {
      out.aligned = plain / d;
      out.worst_angle = plain < direct ? std::fabs(angle) : 0.0;
    }
  }
}

} // namespace ubertopo::test::uvprobe
