/* The method interface (method.h): run_method's sizing, timing, contract
 * check and tally. */

#include "ubertopo/uv/param/method.h"

#include "litestl/platform/time.h"
#include "ubertopo/topo/tess_overlay.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/param/classes.h"

namespace ubertopo::uv {

const char *method_status_name(MethodStatus s)
{
  switch (s) {
    case MethodStatus::Ok: return "ok";
    case MethodStatus::Refused: return "refused";
    case MethodStatus::Failed: return "failed";
  }
  return "?";
}

const char *param_code_name(ParamCode c)
{
  switch (c) {
    case ParamCode::NotDisk: return "NotDisk";
    case ParamCode::PinsCoincide: return "PinsCoincide";
    case ParamCode::PinsUnmet: return "PinsUnmet";
  }
  return "?";
}

const char *accept_code_name(AcceptCode c)
{
  switch (c) {
    case AcceptCode::Ok: return "accepted";
    case AcceptCode::NotSolved: return "not solved";
    case AcceptCode::NotFinite: return "rejected: a UV isn't finite";
    case AcceptCode::NotConverged: return "rejected: the solve didn't converge";
    case AcceptCode::Flipped: return "rejected: flipped triangles";
    case AcceptCode::ZeroArea: return "rejected: zero UV area";
    case AcceptCode::Overlaps: return "rejected: the chart overlaps itself";
    case AcceptCode::OverBound: return "rejected: over the distortion bound";
  }
  return "?";
}

const char *start_kind_name(StartKind s)
{
  switch (s) {
    case StartKind::None: return "none";
    case StartKind::Lscm: return "lscm";
    case StartKind::Tutte: return "tutte";
  }
  return "?";
}

void run_method(const Method &m, const MethodInput &in, MethodOutput &out)
{
  out = MethodOutput();
  if (!in.k || !in.cs) {
    out.status = MethodStatus::Failed;
    out.reason = "no complex or chart set";
    return;
  }
  const ChartSet &cs = *in.cs;
  out.uv.resize(cs.uv_count());
  for (int i = 0; i < out.uv.size(); i++) {
    out.uv[i] = unset_uv();
  }
  out.chart.resize(cs.chart_count());
  for (int i = 0; i < out.chart.size(); i++) {
    out.chart[i] = ChartOutcome();
  }

  const uint64_t t0 = litestl::time::now_ns();
  m.run(in, out);
  out.ns = litestl::time::now_ns() - t0;

  if (uint32_t(out.uv.size()) != cs.uv_count() || uint32_t(out.chart.size()) != cs.chart_count()) {
    const bool had_reason = out.reason != nullptr;
    out.uv.resize(cs.uv_count());
    out.chart.resize(cs.chart_count());
    for (int i = 0; i < out.uv.size(); i++) {
      out.uv[i] = unset_uv();
    }
    for (int i = 0; i < out.chart.size(); i++) {
      out.chart[i] = {MethodStatus::Failed, "the method resized its output"};
    }
    if (!had_reason) {
      out.reason = "the method resized its output";
    }
  }
  /* the contract: an Ok chart's UVs are all finite */
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    ChartOutcome &o = out.chart[int(c)];
    if (o.status != MethodStatus::Ok) {
      if (!o.reason) {
        o.reason = "no reason given";
      }
      continue;
    }
    for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
      if (!finite_uv(out.uv[int(u)])) {
        o = {MethodStatus::Failed, "non-finite output"};
        break;
      }
    }
  }
  const char *first_bad = nullptr;
  for (const ChartOutcome &o : out.chart) {
    switch (o.status) {
      case MethodStatus::Ok: out.charts_ok++; break;
      case MethodStatus::Refused: out.charts_refused++; break;
      case MethodStatus::Failed: out.charts_failed++; break;
    }
    if (o.status != MethodStatus::Ok && !first_bad) {
      first_bad = o.reason;
    }
  }
  if (out.charts_failed) {
    out.status = MethodStatus::Failed;
  }
  else if (out.charts_refused || out.no_input) {
    out.status = MethodStatus::Refused;
  }
  else {
    out.status = MethodStatus::Ok;
  }
  if (!out.reason && out.status != MethodStatus::Ok) {
    out.reason = first_bad;
  }
}

template <geom::CoordType C>
ChartBuildCode build_method_chart_set(const Method &m, const topo::Complex<C> &k, std::string_view layout,
                                      const topo::TessCache<C> &cache, ChartSet &out, MethodFlips *flips)
{
  const MethodTraits tr = m.traits();
  ChartOptions opt;
  opt.mode = tr.charts;
  opt.exclude_near_degenerate = tr.param;
  const ChartBuildCode code = build_chart_set(k, layout, opt, out, {}, &cache);
  if (code != ChartBuildCode::Ok || !tr.param) {
    return code;
  }
  topo::TessOverlay<C> ov(cache);
  const std::span<const uint32_t> faces(out.faces.data(), out.faces.size());
  const topo::FlipReport fr = ov.flip(k, faces, default_flip_options());
  if (fr.code == topo::FlipCode::Ok) {
    apply_overlay(ov, out);
  }
  if (flips) {
    flips->ran = fr.code == topo::FlipCode::Ok;
    flips->nondelaunay = fr.nondelaunay;
    flips->cloned = ov.cloned_count();
    flips->flips = fr.flips;
  }
  return code;
}

template ChartBuildCode build_method_chart_set<double>(const Method &, const topo::Complex<double> &,
                                                       std::string_view, const topo::TessCache<double> &, ChartSet &,
                                                       MethodFlips *);
template ChartBuildCode build_method_chart_set<float>(const Method &, const topo::Complex<float> &, std::string_view,
                                                      const topo::TessCache<float> &, ChartSet &, MethodFlips *);
template ChartBuildCode build_method_chart_set<geom::Lattice>(const Method &, const topo::Complex<geom::Lattice> &,
                                                              std::string_view,
                                                              const topo::TessCache<geom::Lattice> &, ChartSet &,
                                                              MethodFlips *);

} // namespace ubertopo::uv
