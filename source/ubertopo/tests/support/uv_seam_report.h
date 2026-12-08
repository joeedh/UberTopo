#pragma once

/* The expectation evaluator's RunReport for a seam pipeline result
 * (uv/seam_pipeline.h): shared by test_uv_expect_unwrap (W14),
 * test_uv_expect_auto (W15) and uvlab's pipeline runs.
 *  - refusals: PinsCoincide / PinsUnmet from each piece's last attempt (the
 *    exclusions and forced seams are read from the final set itself);
 *  - charts: the final set's charts, or with @p charted round 0's charts
 *    after its cut passes ("charts after charting and cuts", expect.h; W15's
 *    kAutoChart entries);
 *  - pieces: the most final charts of any one root (a piece laid out face by
 *    face counts each face); cuts: cuts plus splits;
 *  - fallback_step: the highest step any piece ended on;
 *  - NonDelaunay and Cloned: round 0's flip pass; within_budget: every
 *    attempt's. */

#include <algorithm>

#include "support/uv_expect_eval.h"
#include "ubertopo/uv/seam_pipeline.h"

namespace ubertopo::test::uvexpect {

inline void seam_run_report(const uv::SeamResult &r, RunReport &out, bool charted = false)
{
  out = RunReport();
  out.charts = int32_t(charted ? r.report.charted : r.charts.chart_count());
  if (r.flips.ran) {
    out.nondelaunay = r.flips.nondelaunay;
    out.cloned = r.flips.cloned;
  }
  int32_t pieces = 0, step = 0;
  for (const uv::SeamRoot &x : r.report.root) {
    pieces = std::max(pieces, int32_t(x.pieces));
    step = std::max(step, int32_t(x.step));
  }
  out.pieces = pieces;
  out.cuts = int32_t(r.report.cuts + r.report.splits);
  out.fallback_step = step;
  for (const uv::SeamPiece &p : r.report.piece) {
    for (int i = 0; i < p.chain.attempts; i++) {
      out.within_budget = out.within_budget && p.chain.attempt[size_t(i)].within_budget;
    }
    const uv::ChainAttempt *last = p.chain.last();
    if (!last) {
      continue;
    }
    const struct {
      uv::ParamCode p;
      expect::Code e;
    } map[] = {{uv::ParamCode::PinsCoincide, expect::Code::PinsCoincide},
               {uv::ParamCode::PinsUnmet, expect::Code::PinsUnmet}};
    for (const auto &m : map) {
      if (last->codes & uv::param_code_bit(m.p)) {
        Refusal f;
        f.code = m.e;
        out.refusals.append(f);
      }
    }
  }
}

} // namespace ubertopo::test::uvexpect
