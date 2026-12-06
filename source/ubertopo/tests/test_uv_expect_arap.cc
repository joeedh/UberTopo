/* ARAP against the expectation table (plan 2026-12-03-uv-phase3, W12): the
 * ARAP family's entries and the floor on every case point of the sweep, in
 * double, float and Lattice. One entry is a known failure (below).
 *
 * Usage: test_uv_expect_arap [--long] [-v] [--case ID] [--newton off|ifneeded|always]
 * [--trail] (--newton picks when the guarded Newton stage runs; the default
 * is ArapOptions's, IfNeeded. --trail prints, for the double runs of the
 * sweep, every chart whose start flipped or that ARAP left unconverged: its
 * ArapTrail.) Local/global must factor the scalar Laplacian on every chart it
 * factors (linear.h's scalar mode). */

#include <string_view>

#include "support/uv_family_test.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/param/arap.h"

using namespace ubertopo;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;

namespace {

/* --trail: what arap_chart did on the charts that needed more than
 * local/global (see the usage) */
void print_trails(const uv::ArapMethod &m, const ue::FamilyArgs &args)
{
  const uvcases::Sweep sweep = args.heavy ? uvcases::Sweep::Heavy : uvcases::Sweep::Default;
  uint32_t charts = 0, tutte = 0, newton = 0, from_start = 0, unconverged = 0;
  for (const uvcases::CaseRun &run : uvcases::enumerate(sweep)) {
    if (args.only && std::string_view(args.only) != run.def->id) {
      continue;
    }
    ue::EvalResult r;
    ue::CaseKeep keep;
    if (!ue::run_case(run, uvcases::Coord::Double, m, 0, r, nullptr, &keep)) {
      continue;
    }
    const uv::ChartSet &cs = keep.cs;
    litestl::util::Vector<uv::TriClass> op_cls, judge_cls;
    uv::classify_tris(cs, cs.op, op_cls);
    uv::classify_tris(cs, cs.judge, judge_cls);
    for (uint32_t c = 0; c < cs.chart_count(); c++) {
      const uv::ChartReport &cr = keep.mo.report[int(c)];
      if (!cr.solved) {
        continue;
      }
      charts++;
      litestl::util::Vector<litestl::math::double2> uv;
      uv::ChartReport rep;
      const char *reason = nullptr;
      uv::ArapTrail tr;
      uv::arap_chart(cs, c, std::span<const uv::TriClass>(op_cls.data(), op_cls.size()),
                     std::span<const uv::TriClass>(judge_cls.data(), judge_cls.size()), m.opt, uv, rep, reason, &tr);
      tutte += tr.tutte_start;
      newton += tr.newton;
      from_start += tr.newton_from_start;
      unconverged += !rep.converged;
      if (tr.start_flips || !rep.converged) {
        printf("TRAIL %s chart %u: start flips %u%s, scale %g, local/global %d iterations, %u new flips; "
               "Newton %s%s, %d iterations; %s, accept %s\n",
               uvcases::label(run).c_str(), c, tr.start_flips, tr.tutte_start ? " (Tutte's start)" : "", tr.scale,
               tr.local_global_iterations, tr.local_global_flips, tr.newton ? "ran" : "skipped",
               tr.newton_from_start ? " from the start" : "", tr.newton_iterations,
               rep.converged ? "converged" : "NOT converged", uv::accept_code_name(cr.accept));
      }
    }
  }
  printf("trails: %u charts, %u from Tutte's start, %u ran the Newton stage (%u from the start), %u unconverged\n",
         charts, tutte, newton, from_start, unconverged);
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  uv::ArapMethod m;
  for (int i = 1; i + 1 < argc; i++) {
    if (std::string_view(argv[i]) == "--newton") {
      const std::string_view v(argv[i + 1]);
      m.opt.newton_stage = v == "off" ? uv::ArapNewton::Off :
                           v == "always" ? uv::ArapNewton::Always : uv::ArapNewton::IfNeeded;
    }
  }
  bool trail = false;
  for (int i = 1; i < argc; i++) {
    trail |= std::string_view(argv[i]) == "--trail";
  }
  if (trail) {
    print_trails(m, args);
    return ut_test_end();
  }
  /* local/global factors the scalar Laplacian (W9b step 6): no fallback to
   * L ⊗ I₂ anywhere in the sweep */
  uv::LinearStats lin;
  m.opt.linear.stats = &lin;
  ue::run_family(m, expect::kArap, args, {});
  printf("arap local/global: %d scalar factorizations, %d fell back to the whole matrix\n", lin.scalar,
         lin.scalar_fallbacks);
  UT_CHECK(lin.scalar > 0 && lin.scalar_fallbacks == 0);
  return ut_test_end();
}
