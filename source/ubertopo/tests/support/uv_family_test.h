#pragma once

/* The phase-3 family tests' sweep (plan 2026-12-03-uv-phase3 §1, W10b): run
 * a method on every case point of a sweep, in every coordinate type the
 * point applies to, and check the table's entries for one family plus the
 * floor (Survive) on every point.
 *
 * A failing entry is an error unless it is listed as a known failure, with
 * its cause, by the test (the done criterion of W10b: each failure is
 * recorded with its cause, and the table changes only with the owner's
 * agreement). A known failure that passes is reported too, so the list
 * can't go stale. ProbeDiff entries and codes only W13's report carries are
 * NotMeasured, and are counted, not failed.
 *
 * K1 n=100 (10^4 charts) is a default-sweep point, but it is about 90 % of a
 * family's default sweep, so the family tests run it with the heavy points
 * (--long) instead (W20, P1; test_uv_expect_pack does the same). */

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "support/uv_expect_eval.h"
#include "support/uv_sample.h"
#include "ut_test.h"

namespace ubertopo::test::uvexpect {

/** A known failure: case, point (-1: every point), coordinate types (bits,
 * uvcases::kAllCoords for all), the claim's kind and the cause. */
struct KnownFailure {
  const char *id;
  int32_t point;
  uint8_t coords;
  expect::Kind kind;
  expect::Quantity q;
  const char *cause;
};

struct FamilyTally {
  uint32_t runs = 0, pass = 0, fail = 0, known = 0, not_measured = 0, floor_fail = 0, known_passed = 0;
  /* the stage's charts: refused, failed to solve, and by acceptance code */
  uint64_t refused = 0, unsolved = 0, accept[8] = {};
  uint64_t start[3] = {}; /* solved charts by ChartReport::start (ARAP, Tutte+SD) */
  int64_t max_iterations = 0;
};

inline bool known_matches(const KnownFailure &k, const uvcases::CaseRun &run, uvcases::Coord coord,
                          const expect::Expect &e)
{
  return std::string_view(k.id) == run.def->id && (k.point < 0 || uint32_t(k.point) == run.point) &&
         (k.coords & uvcases::coord_bit(coord)) && k.kind == e.claim.kind &&
         (k.kind != expect::Kind::Bounded || k.q == e.claim.q);
}

/** A default-sweep point the family tests run with the heavy points: K1
 * n=100 (see the header comment). */
inline bool family_long_point(const uvcases::CaseRun &run)
{
  return std::string_view(run.def->id) == "K1" && run.point == 1;
}

/** The command line of a family test: --long (the heavy sweep and K1 n=100), -v (every
 * run, with its time), --case ID (only that case) and --sample N R (uv_sample.h). */
struct FamilyArgs {
  bool heavy = false, verbose = false;
  const char *only = nullptr;
  uvcases::Sample sample;

  FamilyArgs(int argc, char **argv) : sample(argc, argv)
  {
    for (int i = 1; i < argc; i++) {
      const std::string_view a(argv[i]);
      heavy |= a == "--long";
      verbose |= a == "-v";
      if (a == "--case" && i + 1 < argc) {
        only = argv[++i];
      }
    }
    if (verbose) {
      setvbuf(stdout, nullptr, _IONBF, 0);
    }
  }
};

/** Runs @p m over the sweep @p args names (see the header comment); prints
 * every failure and, with -v, every run. */
inline FamilyTally run_family(const uv::Method &m, uint16_t family, const FamilyArgs &args,
                              std::span<const KnownFailure> known)
{
  FamilyTally t;
  const bool verbose = args.verbose;
  uvcases::Sample sample = args.sample;
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::All)) {
    if (args.only && std::string_view(args.only) != run.def->id) {
      continue;
    }
    /* --long: the heavy points and family_long_point; otherwise the rest */
    const bool in_long = run.def->sweep[run.point].heavy || family_long_point(run);
    if (in_long != args.heavy) {
      continue;
    }
    for (const uvcases::Coord coord : coords) {
      if (!sample.take(run)) {
        continue;
      }
      EvalResult r;
      CaseKeep keep;
      const auto t0 = std::chrono::steady_clock::now();
      if (!run_case(run, coord, m, family, r, nullptr, &keep)) {
        continue;
      }
      for (const uv::ChartReport &cr : keep.mo.report) {
        if (cr.codes & uv::param_code_bit(uv::ParamCode::NotDisk)) {
          t.refused++;
        }
        else if (!cr.solved) {
          t.unsolved++;
          if (args.verbose) {
            const uv::ChartOutcome &co = keep.mo.chart[int(&cr - keep.mo.report.data())];
            printf("UNSOLVED %s [%s] chart %d: %s\n", uvcases::label(run).c_str(), uvcases::coord_name(coord),
                   int(&cr - keep.mo.report.data()), co.reason ? co.reason : "?");
          }
        }
        else {
          t.accept[int(cr.accept)]++;
          t.start[int(cr.start)]++;
          if (args.verbose && cr.accept != uv::AcceptCode::Ok) {
            /* the chart's reason: the code's name, or the stage's own for NotConverged */
            const char *why = keep.mo.chart[int(&cr - keep.mo.report.data())].reason;
            printf("REJECT %s [%s] chart %d: %s (flipped %u, iterations %d)\n", uvcases::label(run).c_str(),
                   uvcases::coord_name(coord), int(&cr - keep.mo.report.data()),
                   why ? why : uv::accept_code_name(cr.accept), cr.flipped, cr.iterations);
          }
        }
        t.max_iterations = std::max<int64_t>(t.max_iterations, cr.iterations);
      }
      const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      t.runs++;
      const litestl::util::string lab = uvcases::label(run);
      if (!r.survive) {
        t.floor_fail++;
        printf("FLOOR %s [%s]: %s\n", lab.c_str(), uvcases::coord_name(coord), r.survive_msg.c_str());
        UT_CHECK(r.survive);
      }
      for (const EntryResult &er : r.entries) {
        const KnownFailure *kf = nullptr;
        for (const KnownFailure &k : known) {
          if (known_matches(k, run, coord, *er.e)) {
            kf = &k;
          }
        }
        switch (er.verdict) {
          case Verdict::Pass:
            t.pass++;
            if (kf) {
              t.known_passed++;
              printf("KNOWN FAILURE PASSES %s [%s] %s\n", lab.c_str(), uvcases::coord_name(coord),
                     expect::claim_text(er.e->claim).c_str());
            }
            break;
          case Verdict::NotMeasured: t.not_measured++; break;
          case Verdict::Fail:
            if (kf) {
              t.known++;
              if (verbose) {
                printf("known %s [%s] %s: %s (%s)\n", lab.c_str(), uvcases::coord_name(coord),
                       expect::claim_text(er.e->claim).c_str(), er.msg.c_str(), kf->cause);
              }
            }
            else {
              t.fail++;
              printf("FAIL %s [%s] %s: %s\n", lab.c_str(), uvcases::coord_name(coord),
                     expect::describe(*er.e).c_str(), er.msg.c_str());
              UT_CHECK(er.verdict != Verdict::Fail);
            }
            break;
        }
      }
      if (verbose) {
        printf("%s [%s] %.3fs: %s", lab.c_str(), uvcases::coord_name(coord), secs, r.text().c_str());
      }
    }
  }
  printf("%s: %u runs; entries %u pass, %u fail, %u known failures, %u not measured; floor failures %u\n", m.name(),
         t.runs, t.pass, t.fail, t.known, t.not_measured, t.floor_fail);
  printf("%s charts: %llu refused, %llu unsolved; accepted as", m.name(), (unsigned long long)t.refused,
         (unsigned long long)t.unsolved);
  for (int i = 0; i < 8; i++) {
    if (t.accept[i]) {
      printf(" %s %llu", uv::accept_code_name(uv::AcceptCode(i)), (unsigned long long)t.accept[i]);
    }
  }
  printf("; most iterations of one chart %lld\n", (long long)t.max_iterations);
  if (t.start[int(uv::StartKind::Lscm)] || t.start[int(uv::StartKind::Tutte)]) {
    printf("%s starts: LSCM %llu, Tutte %llu\n", m.name(), (unsigned long long)t.start[int(uv::StartKind::Lscm)],
           (unsigned long long)t.start[int(uv::StartKind::Tutte)]);
  }
  UT_CHECK(t.known_passed == 0);
  return t;
}

} // namespace ubertopo::test::uvexpect
