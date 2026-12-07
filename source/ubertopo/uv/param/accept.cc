/* Acceptance and the single stages' driver (accept.h). */

#include "ubertopo/uv/param/accept.h"

#include <cmath>

#include "litestl/math/predicates.h"
#include "litestl/util/task.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/metrics/metrics.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace task = litestl::task;
using litestl::math::double2;
using litestl::math::float2;

void count_flips(const ChartSet &cs, uint32_t c, std::span<const float2> uv, std::span<const TriClass> judge_cls,
                 int orientation, uint32_t &flipped, uint32_t &near_degenerate)
{
  flipped = 0;
  near_degenerate = 0;
  const ChartView v = cs.chart(c);
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    const auto &tv = cs.judge.verts[int(t)];
    const float2 &a = uv[tv[0]], &b = uv[tv[1]], &d = uv[tv[2]];
    if (!finite_uv(a) || !finite_uv(b) || !finite_uv(d)) {
      continue;
    }
    /* floats convert to double exactly, so this is orient2d on the stored values */
    const int o = litestl::math::pred::orient2d(double2(a[0], a[1]), double2(b[0], b[1]), double2(d[0], d[1]));
    if (o * orientation > 0) {
      continue;
    }
    if (judge_cls[t] == TriClass::NearDegenerate) {
      near_degenerate++;
    }
    else {
      flipped++;
    }
  }
}

void accept_charts(const topo::ComplexBase &k, const ChartSet &cs, std::span<const TriClass> judge_cls,
                   const AcceptOptions &opt, MethodOutput &out)
{
  const std::span<const float2> uv(out.uv.data(), out.uv.size());
  MetricOptions mo;
  mo.norm = Normalization::Normalized;
  mo.overlap.between_charts = false;
  MetricsReport rep;
  measure(k, cs, uv, mo, rep);
  const bool truncated = rep.layout.overlap_truncated != 0;
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    ChartReport &r = out.report[int(c)];
    if (!r.solved) {
      continue;
    }
    AcceptCode code = AcceptCode::Ok;
    bool finite = true;
    for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1] && finite; u++) {
      finite = finite_uv(uv[u]);
    }
    count_flips(cs, c, uv, judge_cls, r.mirrored ? -1 : 1, r.flipped, r.near_degenerate_flipped);
    const ChartMetrics &m = rep.chart[int(c)];
    if (!finite) {
      code = AcceptCode::NotFinite;
    }
    else if (!r.converged) {
      code = AcceptCode::NotConverged;
    }
    else if (r.flipped) {
      code = AcceptCode::Flipped;
    }
    else if (!(m.counts.area_uv > 0.0)) {
      code = AcceptCode::ZeroArea;
    }
    else if (truncated || m.self_cross || m.self_touch) {
      code = AcceptCode::Overlaps;
    }
    else if (opt.bound && (m.stat[int(Metric::Angle)].p95 > opt.angle_p95 || m.stat[int(Metric::Area)].p95 > opt.area_p95)) {
      code = AcceptCode::OverBound;
    }
    r.accept = code;
    if (code != AcceptCode::Ok && out.chart[int(c)].status == MethodStatus::Ok) {
      const bool why = code == AcceptCode::NotConverged && r.not_converged_reason;
      out.chart[int(c)] = {MethodStatus::Failed, why ? r.not_converged_reason : accept_code_name(code)};
    }
  }
}

namespace {
constexpr int kChartChunk = 16;
}

void run_single_stage(const MethodInput &in, MethodOutput &out, std::span<const TriClass> judge_cls,
                      const AcceptOptions &opt, ChartSolveFn solve)
{
  const ChartSet &cs = *in.cs;
  out.report.clear();
  out.report.resize(cs.chart_count());
  task::parallel_for_chunks(util::IndexRange(0, int(cs.chart_count())), kChartChunk, [&](int, util::IndexRange r) {
    util::Vector<double2> uv;
    for (const int ci : r) {
      const uint32_t c = uint32_t(ci);
      ChartReport &rep = out.report[ci];
      rep = ChartReport();
      if (!in.solve.empty() && !in.solve[size_t(ci)]) {
        out.chart[ci] = {MethodStatus::Refused, "not in scope (MethodInput::solve)"};
        continue;
      }
      const ChartClass k = cs.info[ci].cls;
      if (k != ChartClass::Disk && k != ChartClass::DiskWithHoles) {
        rep.codes |= param_code_bit(ParamCode::NotDisk);
        out.chart[ci] = {MethodStatus::Refused, "NotDisk: the chart is closed, has handles or isn't orientable"};
        continue;
      }
      const char *reason = nullptr;
      uv.clear();
      if (!solve(c, uv, rep, reason) || uv.size() != int(cs.uv_off[ci + 1] - cs.uv_off[ci])) {
        rep.solved = 0;
        out.chart[ci] = {MethodStatus::Failed, reason ? reason : "the solve failed"};
        continue;
      }
      for (uint32_t u = cs.uv_off[ci]; u < cs.uv_off[ci + 1]; u++) {
        const double2 &p = uv[int(u - cs.uv_off[ci])];
        out.uv[int(u)] = float2(float(p[0]), float(p[1]));
      }
    }
  });
  accept_charts(*in.k, cs, judge_cls, opt, out);
}

} // namespace ubertopo::uv
