/* The method interface (method.h): run_method's sizing, timing, contract
 * check and tally. */

#include "ubertopo/uv/param/method.h"

#include "litestl/platform/time.h"
#include "ubertopo/uv/layout.h"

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

} // namespace ubertopo::uv
