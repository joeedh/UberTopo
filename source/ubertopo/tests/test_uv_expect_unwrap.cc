/* The seam pipeline against the expectation table (plan 2026-12-03-uv-phase3
 * W14; docs/plans/2026-12-07-uv-w14-cuts-feedback.md): the kUnwrap entries
 * and the floor on every case point of the sweep, in double, float and
 * Lattice. Each point runs uv::unwrap_seams with the default chain (ABF++
 * requested) and is evaluated on the pipeline's final chart set, with a
 * RunReport built from its report:
 *  - refusals: PinsCoincide / PinsUnmet from each piece's last attempt (the
 *    exclusions and forced seams are read from the final set itself);
 *  - charts: the final set's charts;
 *  - pieces: the most final charts of any one input chart (a piece laid out
 *    face by face counts each face); cuts: cuts plus splits;
 *  - fallback_step: the highest step any piece ended on;
 *  - NonDelaunay and Cloned: round 0's flip pass; within_budget: every
 *    attempt's.
 * A failing entry is an error unless it is a known failure below, with its
 * cause (W10b's mechanism). It also prints the totals the built log records:
 * pieces per final step, roots cut, splits, exhausted pieces.
 *
 * The default sweep takes about a minute, so ctest runs it under the long
 * label (test_uv_expect_unwrap_long, --all); the short test runs the cases
 * of kShortCases, which hold most of the Cut, Fallback and overlap entries
 * on small meshes.
 *
 * Usage: test_uv_expect_unwrap [--all | --long] [-v] [--case ID] [--under N] [--reports]
 *  - --all: every case of the default sweep (default: kShortCases);
 *  - --long: the heavy sweep;
 *  - --reports: print every point's pipeline report (format_seam_report);
 *  - --under N: only points with fewer than N polygons (W13's sweep used
 *    10^4), for comparing where charts end. */

#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <string_view>

#include "support/uv_family_test.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/seam_pipeline.h"

using namespace ubertopo;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;
namespace util = litestl::util;

namespace {

/* Known failures (recorded in the built log's W14 section, for the owner). */
using Q = expect::Quantity;
using K = expect::Kind;
const ue::KnownFailure kKnown[] = {
    {"T2", 1, uvcases::kFloat, K::Cut, Q::Metric,
     "ABF++ and LSCM flip triangles; Tutte+SD's layout is over the bound, so feedback starts from it and splits "
     "the annulus into 8 pieces, not 2 (double and Lattice: 2)"},
    {"T9", 1, uvcases::kAllCoords, K::Cut, Q::Metric,
     "ABF++ is accepted at step 1: the inside slit's sides neither cross nor touch in its layout, so nothing "
     "sends the chart to feedback (its SelfOverlaps entry passes)"},
    {"C2", 1, uvcases::kAllCoords, K::Cut, Q::Metric,
     "ABF++ and LSCM flip triangles and Tutte+SD's uncut annulus is within the default bound, so it is accepted "
     "at step 3 and never split"},
    {"C2", 1, uvcases::kAllCoords, K::Exact, Q::Metric,
     "the cylinder stays one uncut annulus (Tutte+SD at step 3, within the bound), which isn't developable"},
};

/* the short test's cases: small meshes that carry the pipeline's entries */
const char *const kShortCases[] = {"T1", "T2", "T4", "T6", "T7", "T9", "G2", "G6", "C2", "C3", "F4", "S1",
                                   "D1", "D2", "D4", "D6"};

bool short_case(std::string_view id)
{
  for (const char *c : kShortCases) {
    if (id == c) {
      return true;
    }
  }
  return false;
}

struct Tally {
  uint32_t runs = 0, pass = 0, fail = 0, known = 0, not_measured = 0, floor_fail = 0, known_passed = 0;
  uint64_t ended_at[uv::kChainSteps] = {};
  uint64_t roots = 0, roots_cut = 0, splits = 0, exhausted = 0, split_failed = 0, pieces = 0, failed = 0;
  uint64_t inconsistent = 0, uncovered = 0;
  double secs = 0.0;
};

void report_of(const uv::SeamResult &r, ue::RunReport &out)
{
  out = ue::RunReport();
  out.charts = int32_t(r.charts.chart_count());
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
        ue::Refusal f;
        f.code = m.e;
        out.refusals.append(f);
      }
    }
  }
}

template <geom::CoordType C>
bool run_point(const uvcases::CaseRun &run, uvcases::Coord coord, ue::EvalResult &er, uv::SeamResult &r,
               uint32_t under)
{
  uvcases::CaseOut o;
  if (!uvcases::generate(run, o) || !(o.coords & uvcases::coord_bit(coord))) {
    return false;
  }
  if (under && o.mesh.polygons.size() >= under) {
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
  uv::SeamOptions so;
  if (uv::unwrap_seams(k, layout, tc, so, r) != uv::ChartBuildCode::Ok) {
    return false;
  }
  util::Vector<const expect::Expect *> entries;
  ue::entries_for(run, expect::kUnwrap, entries, uvcases::coord_bit(coord));
  ue::RunReport rep;
  report_of(r, rep);
  ue::EvalInput in;
  in.k = &k;
  in.cs = &r.charts;
  in.uv = std::span<const float2>(r.uv.data(), r.uv.size());
  in.report = &rep;
  in.case_out = &o;
  in.face_of = std::span<const uint32_t>(br.face_of.data(), br.face_of.size());
  ue::evaluate(in, std::span<const expect::Expect *const>(entries.data(), entries.size()), er);
  return true;
}

bool run_point(const uvcases::CaseRun &run, uvcases::Coord coord, ue::EvalResult &er, uv::SeamResult &r,
               uint32_t under)
{
  switch (coord) {
    case uvcases::Coord::Double: return run_point<double>(run, coord, er, r, under);
    case uvcases::Coord::Float: return run_point<float>(run, coord, er, r, under);
    case uvcases::Coord::Lattice: return run_point<geom::Lattice>(run, coord, er, r, under);
  }
  return false;
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  bool all = args.heavy, reports = false;
  uint32_t under = 0;
  for (int i = 1; i < argc; i++) {
    const std::string_view a(argv[i]);
    all |= a == "--all";
    reports |= a == "--reports";
    if (a == "--under" && i + 1 < argc) {
      under = uint32_t(atoi(argv[++i]));
    }
  }
  Tally t;
  const uvcases::Sweep sweep = args.heavy ? uvcases::Sweep::Heavy : uvcases::Sweep::Default;
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  const auto t_all = std::chrono::steady_clock::now();
  for (const uvcases::CaseRun &run : uvcases::enumerate(sweep)) {
    if (args.only ? std::string_view(args.only) != run.def->id : !all && !short_case(run.def->id)) {
      continue;
    }
    for (const uvcases::Coord coord : coords) {
      ue::EvalResult r;
      uv::SeamResult sr;
      const auto t0 = std::chrono::steady_clock::now();
      if (!run_point(run, coord, r, sr, under)) {
        continue;
      }
      const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      t.runs++;
      const uv::SeamReport &sp = sr.report;
      for (int i = 0; i < uv::kChainSteps; i++) {
        t.ended_at[i] += sp.ended_at[size_t(i)];
      }
      t.roots += sp.root.size();
      for (const uv::SeamRoot &x : sp.root) {
        t.roots_cut += x.cuts > 0;
      }
      t.splits += sp.splits;
      t.exhausted += sp.exhausted;
      t.split_failed += sp.split_failed;
      t.pieces += sp.piece.size();
      t.failed += sp.failed;
      t.inconsistent += sp.inconsistent;
      t.uncovered += sp.uncovered;
      UT_CHECK(sp.inconsistent == 0 && sp.uncovered == 0);
      const util::string lab = uvcases::label(run);
      if (!r.survive) {
        t.floor_fail++;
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
            t.pass++;
            if (kf) {
              t.known_passed++;
              printf("KNOWN FAILURE PASSES %s [%s] %s\n", lab.c_str(), uvcases::coord_name(coord),
                     expect::claim_text(er.e->claim).c_str());
            }
            break;
          case ue::Verdict::NotMeasured: t.not_measured++; break;
          case ue::Verdict::Fail:
            if (kf) {
              t.known++;
              if (args.verbose) {
                printf("known %s [%s] %s: %s (%s)\n", lab.c_str(), uvcases::coord_name(coord),
                       expect::claim_text(er.e->claim).c_str(), er.msg.c_str(), kf->cause);
              }
            }
            else {
              t.fail++;
              printf("FAIL %s [%s] %s: %s\n", lab.c_str(), uvcases::coord_name(coord), expect::describe(*er.e).c_str(),
                     er.msg.c_str());
              UT_CHECK(er.verdict != ue::Verdict::Fail);
            }
            break;
        }
      }
      if ((args.verbose && !r.ok()) || reports) {
        util::string s;
        uv::format_seam_report(sp, s);
        printf("%s", s.c_str());
      }
      if (args.verbose) {
        printf("%s [%s] %.3fs: pieces at 1-5 %u %u %u %u %u, cuts %u, splits %u, exhausted %u; %s", lab.c_str(),
               uvcases::coord_name(coord), secs, sp.ended_at[1], sp.ended_at[2], sp.ended_at[3], sp.ended_at[4],
               sp.ended_at[5], sp.cuts, sp.splits, sp.exhausted, r.text().c_str());
      }
    }
  }
  t.secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t_all).count();
  printf("unwrap: %u runs in %.1f s; entries %u pass, %u fail, %u known failures, %u not measured; floor failures %u\n",
         t.runs, t.secs, t.pass, t.fail, t.known, t.not_measured, t.floor_fail);
  printf("unwrap pieces: %llu, ended at 1: %llu, 2: %llu, 3: %llu, 4: %llu, 5: %llu; failed %llu\n",
         (unsigned long long)t.pieces, (unsigned long long)t.ended_at[1], (unsigned long long)t.ended_at[2],
         (unsigned long long)t.ended_at[3], (unsigned long long)t.ended_at[4], (unsigned long long)t.ended_at[5],
         (unsigned long long)t.failed);
  printf("unwrap roots: %llu, cut %llu; splits %llu (could not split %llu); exhausted pieces %llu\n",
         (unsigned long long)t.roots, (unsigned long long)t.roots_cut, (unsigned long long)t.splits,
         (unsigned long long)t.split_failed, (unsigned long long)t.exhausted);
  UT_CHECK(t.known_passed == 0);
  return ut_test_end();
}
