/* Automatic charting against the expectation table (plan 2026-12-03-uv-phase3
 * W15; docs/plans/2026-12-07-uv-w15-auto-charting.md): the kAutoChart
 * entries (C4) and the floor on every point of the default sweep that has
 * one, in double, float and Lattice. Each point runs uv::unwrap_auto in Auto
 * mode with the default chain (ABF++ requested) and is evaluated on the
 * pipeline's final chart set, with the RunReport of
 * support/uv_seam_report.h; its Charts are round 0's charts after cuts
 * ("after charting and cuts"), not the final count with feedback splits.
 *
 * A failing entry is an error unless it is a known failure below, with its
 * cause. Per point it prints the chart counts the built log records: base
 * charts, automatic charts, charts after cuts, final charts, coplanar
 * charts, pieces per step, splits, charts sent to feedback by steps 2-3,
 * the worst join angle and the worst chart's angle p95; and the merge pass's
 * counts (W15b): charts before and after it, attempts, merges, rejections by
 * reason, faces solved and work against the budget. Every chart must end at
 * step 1 with no split: a merge the pipeline then rejects would show here.
 *
 * Usage: test_uv_expect_auto [-v] [--case ID] [--reports] */

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string_view>

#include "support/uv_family_test.h"
#include "support/uv_mesh.h"
#include "support/uv_seam_report.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "ubertopo/uv/seam_pipeline.h"

using namespace ubertopo;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;
namespace util = litestl::util;

namespace {

/* Known failures, with their cause (none since W15b's merge pass: the
 * cylinder's and torus's chart counts, W15's two, now pass). */
const std::span<const ue::KnownFailure> kKnown;

struct Point {
  uv::SeamResult sr;
  uv::AutoChartReport ar;
  double worst_p95 = 0.0;
};

template <geom::CoordType C>
bool run_point(const uvcases::CaseRun &run, uvcases::Coord coord, ue::EvalResult &er, Point &pt)
{
  uvcases::CaseOut o;
  if (!uvcases::generate(run, o) || !(o.coords & uvcases::coord_bit(coord))) {
    return false;
  }
  topo::Complex<C> k;
  test::UvBuildReport br;
  if (!test::build_complex(o.mesh, k, br, o.frame(coord))) {
    return false;
  }
  topo::TessCache<C> tc;
  tc.build(k);
  const std::string_view layout = o.mesh.layouts.size() ? std::string_view(o.mesh.layouts[0].name.c_str()) : "main";
  uv::AutoOptions ao;
  ao.mode = uv::ChartingMode::Auto;
  if (uv::unwrap_auto(k, layout, tc, ao, pt.sr, &pt.ar) != uv::ChartBuildCode::Ok) {
    return false;
  }
  const uv::SeamResult &r = pt.sr;
  util::Vector<const expect::Expect *> entries;
  ue::entries_for(run, expect::kAutoChart, entries, uvcases::coord_bit(coord));
  ue::RunReport rep;
  ue::seam_run_report(r, rep, true);
  ue::EvalInput in;
  in.k = &k;
  in.cs = &r.charts;
  in.uv = std::span<const float2>(r.uv.data(), r.uv.size());
  in.report = &rep;
  in.case_out = &o;
  in.face_of = std::span<const uint32_t>(br.face_of.data(), br.face_of.size());
  ue::evaluate(in, std::span<const expect::Expect *const>(entries.data(), entries.size()), er);
  /* the worst chart's angle p95 (the entry is a layout aggregate) */
  uv::MetricOptions mo;
  mo.overlaps = false;
  uv::MetricsReport mr;
  uv::measure(k, r.charts, in.uv, mo, mr);
  for (const uv::ChartMetrics &cm : mr.chart) {
    pt.worst_p95 = std::max(pt.worst_p95, cm.stat[int(uv::Metric::Angle)].p95);
  }
  return true;
}

bool run_point(const uvcases::CaseRun &run, uvcases::Coord coord, ue::EvalResult &er, Point &pt)
{
  switch (coord) {
    case uvcases::Coord::Double: return run_point<double>(run, coord, er, pt);
    case uvcases::Coord::Float: return run_point<float>(run, coord, er, pt);
    case uvcases::Coord::Lattice: return run_point<geom::Lattice>(run, coord, er, pt);
  }
  return false;
}

bool has_auto_entries(const uvcases::CaseRun &run)
{
  util::Vector<const expect::Expect *> e;
  ue::entries_for(run, expect::kAutoChart, e);
  return e.size() != 0;
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  bool reports = false;
  for (int i = 1; i < argc; i++) {
    reports |= std::string_view(argv[i]) == "--reports";
  }
  uint32_t runs = 0, pass = 0, fail = 0, known = 0, not_measured = 0, floor_fail = 0, known_passed = 0;
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  const auto t_all = std::chrono::steady_clock::now();
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    if (args.only ? std::string_view(args.only) != run.def->id : !has_auto_entries(run)) {
      continue;
    }
    for (const uvcases::Coord coord : coords) {
      ue::EvalResult r;
      Point pt;
      if (!run_point(run, coord, r, pt)) {
        continue;
      }
      runs++;
      const uv::SeamReport &sp = pt.sr.report;
      UT_CHECK(sp.inconsistent == 0 && sp.uncovered == 0 && sp.zeroed == 0);
      const util::string lab = uvcases::label(run);
      printf("%s [%s]: base %u, auto %u (first %u, Lloyd passes %u), after cuts %u, final %u, coplanar %u; pieces at "
             "1-5 %u %u %u %u %u; splits %u, feedback from steps 2-3 %u; worst join %.1f deg, worst chart angle p95 "
             "%.3f\n",
             lab.c_str(), uvcases::coord_name(coord), pt.ar.base, pt.ar.charts, pt.ar.seeds_first, pt.ar.passes,
             sp.charted, pt.sr.charts.chart_count(), sp.planar, sp.ended_at[1], sp.ended_at[2], sp.ended_at[3],
             sp.ended_at[4], sp.ended_at[5], sp.splits, sp.feedback_late,
             std::acos(std::min(1.0, pt.ar.worst_join_dot)) * 180.0 / 3.14159265358979323846, pt.worst_p95);
      const uv::MergeReport &mg = pt.ar.merge;
      printf("  merge: %u -> %u charts; attempts %u, merges %u; rejected: build %u, class %u, fold %u, status %u, "
             "not converged %u, flipped %u, zero area %u, overlaps %u, over bound %u, over merge bound %u, stretched %u; excluded %u, "
             "left small %u; "
             "faces solved %llu, work %llu of %llu%s%s\n",
             mg.before, mg.after, mg.attempts, mg.merges, mg.rejected_build, mg.rejected_class, mg.rejected_fold,
             mg.rejected_status, mg.rejected_accept[int(uv::AcceptCode::NotConverged)],
             mg.rejected_accept[int(uv::AcceptCode::Flipped)], mg.rejected_accept[int(uv::AcceptCode::ZeroArea)],
             mg.rejected_accept[int(uv::AcceptCode::Overlaps)], mg.rejected_accept[int(uv::AcceptCode::OverBound)], mg.rejected_merge_bound,
             mg.rejected_stretch,
             mg.excluded, mg.left_small, (unsigned long long)mg.faces_solved, (unsigned long long)mg.work,
             (unsigned long long)mg.budget, mg.out_of_attempts ? ", out of attempts" : "",
             mg.out_of_work ? ", out of work" : "");
      UT_CHECK(mg.before < 2 || mg.ran == 1);
      UT_CHECK(sp.splits == 0 && sp.ended_at[1] == uint32_t(sp.piece.size()));
      if (!r.survive) {
        floor_fail++;
        printf("FLOOR %s [%s]: %s\n", lab.c_str(), uvcases::coord_name(coord), r.survive_msg.c_str());
        UT_CHECK(r.survive);
      }
      for (const ue::EntryResult &er : r.entries) {
        const ue::KnownFailure *kf = nullptr;
        for (const ue::KnownFailure &k : kKnown) {
          if (ue::known_matches(k, run, coord, *er.e)) {
            kf = &k;
          }
        }
        switch (er.verdict) {
          case ue::Verdict::Pass:
            pass++;
            if (kf) {
              known_passed++;
              printf("KNOWN FAILURE PASSES %s [%s] %s\n", lab.c_str(), uvcases::coord_name(coord),
                     expect::claim_text(er.e->claim).c_str());
            }
            break;
          case ue::Verdict::NotMeasured: not_measured++; break;
          case ue::Verdict::Fail:
            if (kf) {
              known++;
              printf("  known %s: %s (%s)\n", expect::claim_text(er.e->claim).c_str(), er.msg.c_str(), kf->cause);
            }
            else {
              fail++;
              printf("FAIL %s [%s] %s: %s\n", lab.c_str(), uvcases::coord_name(coord), expect::describe(*er.e).c_str(),
                     er.msg.c_str());
              UT_CHECK(er.verdict != ue::Verdict::Fail);
            }
            break;
        }
      }
      if (reports || (args.verbose && !r.ok())) {
        util::string s;
        uv::format_seam_report(sp, s);
        printf("%s", s.c_str());
      }
      if (args.verbose) {
        printf("%s", r.text().c_str());
      }
    }
  }
  const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t_all).count();
  printf("auto: %u runs in %.1f s; entries %u pass, %u fail, %u known failures, %u not measured; floor failures %u\n",
         runs, secs, pass, fail, known, not_measured, floor_fail);
  UT_CHECK(runs > 0);
  UT_CHECK(known_passed == 0);
  return ut_test_end();
}
