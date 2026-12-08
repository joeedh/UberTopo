/* The parameterization report (report.h). */

#include "ubertopo/uv/report.h"

#include <cstdio>

namespace ubertopo::uv {

const char *chain_step_name(ChainStep s)
{
  switch (s) {
    case ChainStep::None: return "none";
    case ChainStep::Requested: return "requested";
    case ChainStep::Lscm: return "lscm";
    case ChainStep::TutteSd: return "tutte-sd";
    case ChainStep::Faces: return "faces";
    case ChainStep::Projection: return "projection";
  }
  return "?";
}

void format_report(const ParamReport &r, litestl::util::string &out)
{
  char buf[512];
  for (int c = 0; c < r.chart.size(); c++) {
    const ChainChartReport &cr = r.chart[c];
    snprintf(buf, sizeof(buf), "chart %d [%s]: %s at step %d (%s)%s\n", c, chart_class_name(cr.cls),
             method_status_name(cr.status), int(cr.step), chain_step_name(cr.step),
             cr.to_feedback ? ", left for feedback" : cr.wants_feedback ? ", wants feedback" : "");
    out += buf;
    for (int i = 0; i < cr.attempts; i++) {
      const ChainAttempt &a = cr.attempt[size_t(i)];
      if (a.pieces) {
        snprintf(buf, sizeof(buf), "  %d %s: %s, %u/%u faces%s%s\n", int(a.step), a.method ? a.method : "?",
                 method_status_name(a.status), a.pieces_ok, a.pieces, a.reason ? ": " : "", a.reason ? a.reason : "");
      }
      else {
        snprintf(buf, sizeof(buf), "  %d %s: %s%s%s\n", int(a.step), a.method ? a.method : "?",
                 method_status_name(a.status), a.reason ? ": " : "", a.reason ? a.reason : "");
      }
      out += buf;
    }
  }
  snprintf(buf, sizeof(buf), "ended at: 1:%u 2:%u 3:%u 4:%u 5:%u none:%u; failed %u, zeroed faces %u\n",
           r.ended_at[1], r.ended_at[2], r.ended_at[3], r.ended_at[4], r.ended_at[5], r.ended_at[0], r.failed,
           r.zeroed);
  out += buf;
}

} // namespace ubertopo::uv
