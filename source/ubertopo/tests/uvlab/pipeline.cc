/* uvlab: the seam pipeline and automatic charting as runs (lab.h,
 * PipelineMethod; W15). */

#include <algorithm>
#include <cmath>

#include "lab.h"
#include "text.h"
#include "support/uv_seam_report.h"

namespace ubertopo::test::uvlab {

using litestl::math::float2;

namespace {

const PipelineMethod kUnwrap("unwrap", uv::ChartingMode::Seams, uvcases::expect::kUnwrap,
                             "the seam pipeline: cuts, the fallback chain and feedback (W14)");
const PipelineMethod kAuto("auto", uv::ChartingMode::Auto, uvcases::expect::kAutoChart,
                           "automatic charting, then the seam pipeline (W15)");
const PipelineMethod *const kPipelineMethods[] = {&kUnwrap, &kAuto};

/* The charts of @p cs at @p uv, moved apart in rows by their bounding boxes
 * (for the renders only): each chart's box placed left to right with a gap
 * of 5 % of the largest box side, a new row past sqrt(total box area) * 1.5. */
void spread(const uv::ChartSet &cs, std::span<const float2> uv, util::Vector<float2> &out)
{
  const uint32_t nc = cs.chart_count();
  out.resize(int(uv.size()));
  for (size_t i = 0; i < uv.size(); i++) {
    out[int(i)] = uv[i];
  }
  util::Vector<std::array<double, 4>> box; /* min u, min v, max u, max v */
  box.resize(int(nc));
  double area = 0.0, side = 0.0;
  for (uint32_t c = 0; c < nc; c++) {
    std::array<double, 4> b = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
      if (!uv::finite_uv(uv[u])) {
        continue;
      }
      b[0] = std::min(b[0], double(uv[u][0]));
      b[1] = std::min(b[1], double(uv[u][1]));
      b[2] = std::max(b[2], double(uv[u][0]));
      b[3] = std::max(b[3], double(uv[u][1]));
    }
    if (!(b[0] <= b[2])) {
      b = {0.0, 0.0, 0.0, 0.0};
    }
    box[int(c)] = b;
    area += (b[2] - b[0]) * (b[3] - b[1]);
    side = std::max(side, std::max(b[2] - b[0], b[3] - b[1]));
  }
  const double gap = 0.05 * side;
  const double row_width = std::max(side, 1.5 * std::sqrt(area));
  double x = 0.0, y = 0.0, row_h = 0.0;
  for (uint32_t c = 0; c < nc; c++) {
    const std::array<double, 4> &b = box[int(c)];
    const double w = b[2] - b[0], h = b[3] - b[1];
    if (x > 0.0 && x + w > row_width) {
      x = 0.0;
      y += row_h + gap;
      row_h = 0.0;
    }
    const double du = x - b[0], dv = y - b[1];
    for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
      if (uv::finite_uv(uv[u])) {
        out[int(u)] = float2(float(double(uv[u][0]) + du), float(double(uv[u][1]) + dv));
      }
    }
    x += w + gap;
    row_h = std::max(row_h, h);
  }
}

} // namespace

std::span<const PipelineMethod *const> pipeline_methods()
{
  return kPipelineMethods;
}

const PipelineMethod *find_pipeline_method(std::string_view name)
{
  for (const PipelineMethod *m : kPipelineMethods) {
    if (name == m->name()) {
      return m;
    }
  }
  return nullptr;
}

const PipelineMethod *as_pipeline_method(const uv::Method *m)
{
  for (const PipelineMethod *p : kPipelineMethods) {
    if (m == p) {
      return p;
    }
  }
  return nullptr;
}

template <geom::CoordType C>
void run_pipeline(const Lab &lab, const CaseInfo &info, const Row &row, const topo::Complex<C> &k,
                  const topo::TessCache<C> &tc, const PipelineMethod &m, const uvcases::CaseOut *gen,
                  std::span<const uint32_t> face_of, RunResult &res)
{
  uv::AutoOptions ao;
  ao.mode = m.mode();
  uv::SeamResult sr;
  const uint64_t t0 = now_ns();
  const uv::ChartBuildCode bc = uv::unwrap_auto(k, std::string_view(row.layout_name), tc, ao, sr);
  const uint64_t pipeline_ns = now_ns() - t0;
  if (bc != uv::ChartBuildCode::Ok) {
    res.method = to_string(m.name());
    res.error = "the pipeline's chart set failed to build";
    return;
  }
  const uv::ChartSet &cs = sr.charts;
  /* the output: the pipeline's UVs; each final chart's status from the piece
   * that laid out its first face */
  uv::MethodOutput mo;
  mo.ns = pipeline_ns; /* the whole pipeline, for timing.json */
  mo.uv = sr.uv;
  mo.chart.resize(cs.chart_count());
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    const uint32_t f = cs.chart_faces(c)[0];
    const uint32_t p = f < uint32_t(sr.piece_of_face.size()) ? sr.piece_of_face[int(f)] : topo::NONE;
    uv::ChartOutcome o;
    if (p == topo::NONE) {
      o = {uv::MethodStatus::Failed, "no piece laid out the chart"};
    }
    else if (sr.report.piece[int(p)].chain.status != uv::MethodStatus::Ok) {
      const uv::ChainAttempt *last = sr.report.piece[int(p)].chain.last();
      o = {sr.report.piece[int(p)].chain.status, last && last->reason ? last->reason : "not accepted"};
    }
    mo.chart[int(c)] = o;
    switch (o.status) {
      case uv::MethodStatus::Ok: mo.charts_ok++; break;
      case uv::MethodStatus::Refused: mo.charts_refused++; break;
      case uv::MethodStatus::Failed: mo.charts_failed++; break;
    }
    if (o.status != uv::MethodStatus::Ok && !mo.reason) {
      mo.reason = o.reason;
    }
  }
  mo.status = mo.charts_failed ? uv::MethodStatus::Failed
                               : mo.charts_refused ? uv::MethodStatus::Refused : uv::MethodStatus::Ok;
  uvexpect::RunReport report;
  uvexpect::seam_run_report(sr, report, m.mode() != uv::ChartingMode::Seams);
  util::Vector<float2> shown;
  spread(cs, std::span<const float2>(sr.uv.data(), sr.uv.size()), shown);
  RunInput in;
  in.lab = &lab;
  in.info = &info;
  in.row = &row;
  in.k = &k;
  in.cs = &cs;
  in.method = &m;
  in.flips = &sr.flips;
  in.gen = gen;
  in.face_of = face_of;
  in.precomputed = &mo;
  in.report = &report;
  in.display_uv = std::span<const float2>(shown.data(), shown.size());
  run_one(in, res);
}

template void run_pipeline<double>(const Lab &, const CaseInfo &, const Row &, const topo::Complex<double> &,
                                   const topo::TessCache<double> &, const PipelineMethod &, const uvcases::CaseOut *,
                                   std::span<const uint32_t>, RunResult &);
template void run_pipeline<float>(const Lab &, const CaseInfo &, const Row &, const topo::Complex<float> &,
                                  const topo::TessCache<float> &, const PipelineMethod &, const uvcases::CaseOut *,
                                  std::span<const uint32_t>, RunResult &);
template void run_pipeline<geom::Lattice>(const Lab &, const CaseInfo &, const Row &,
                                          const topo::Complex<geom::Lattice> &, const topo::TessCache<geom::Lattice> &,
                                          const PipelineMethod &, const uvcases::CaseOut *, std::span<const uint32_t>,
                                          RunResult &);

} // namespace ubertopo::test::uvlab
