/* Tutte+SD against the expectation table (plan 2026-12-03-uv-phase3, W12):
 * the Tutte+SD family's entries and the floor on every case point of the
 * sweep, in double, float and Lattice.
 *
 * Usage: test_uv_expect_tutte_sd [--long] [-v] [--case ID] [--start auto|tutte]
 * [--lscm-pins ignore|honour] [--trail]
 *  - --start tutte starts every chart from Tutte's layout, as W12 built the
 *    stage (TutteSdOptions::lscm_start off); auto, the default, from LSCM's
 *    when it is valid;
 *  - --lscm-pins honour computes the LSCM start with the chart's pins (the
 *    default ignores them, sd_lscm_options);
 *  - --trail prints, for every coordinate type, the charts that didn't start
 *    from LSCM (and why), the unconverged ones, and the pinned ones with
 *    their pins: the farthest counted pin from its target, relative to the
 *    chart's UV diameter. Then the starts by kind. */

#include <cmath>
#include <string_view>

#include "support/uv_family_test.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/param/pins.h"
#include "ubertopo/uv/param/tutte_sd.h"

using namespace ubertopo;
using litestl::math::double2;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;

namespace {

/* the farthest of @p pins from its target, over chart @p c's UV diameter
 * (box diagonal); @p uv is the chart's, world units */
double pin_error_rel(const uv::ChartSet &cs, uint32_t c, const litestl::util::Vector<uint32_t> &pins,
                     const litestl::util::Vector<double2> &uv)
{
  const uint32_t u0 = cs.uv_off[int(c)];
  double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
  for (const double2 &p : uv) {
    x0 = std::fmin(x0, p[0]);
    y0 = std::fmin(y0, p[1]);
    x1 = std::fmax(x1, p[0]);
    y1 = std::fmax(y1, p[1]);
  }
  const double diam = std::hypot(x1 - x0, y1 - y0);
  double worst = 0.0;
  for (const uint32_t u : pins) {
    const double2 &t = cs.uv_pin_target[int(u)];
    const double2 &p = uv[int(u - u0)];
    worst = std::fmax(worst, std::hypot(p[0] - t[0], p[1] - t[1]));
  }
  return diam > 0.0 ? worst / diam : worst;
}

void print_trails(const uv::TutteSdMethod &m, const ue::FamilyArgs &args)
{
  const uvcases::Sweep sweep = args.heavy ? uvcases::Sweep::Heavy : uvcases::Sweep::Default;
  const uvcases::Coord coords[] = {uvcases::Coord::Double, uvcases::Coord::Float, uvcases::Coord::Lattice};
  uint32_t charts = 0, by_lscm[7] = {}, lscm_starts = 0, tutte_starts = 0;
  for (const uvcases::CaseRun &run : uvcases::enumerate(sweep)) {
    if (args.only && std::string_view(args.only) != run.def->id) {
      continue;
    }
    for (const uvcases::Coord coord : coords) {
      ue::EvalResult r;
      ue::CaseKeep keep;
      if (!ue::run_case(run, coord, m, 0, r, nullptr, &keep)) {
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
        litestl::util::Vector<double2> uv;
        uv::ChartReport rep;
        const char *reason = nullptr;
        uv::TutteSdTrail tr;
        uv::tutte_sd_chart(cs, c, std::span<const uv::TriClass>(op_cls.data(), op_cls.size()),
                           std::span<const uv::TriClass>(judge_cls.data(), judge_cls.size()), m.opt, uv, rep, reason,
                           &tr);
        by_lscm[int(tr.lscm)]++;
        lscm_starts += tr.start == uv::StartKind::Lscm;
        tutte_starts += tr.start == uv::StartKind::Tutte;
        uv::PinPlan plan;
        uv::plan_pins(cs, c, plan);
        const bool pinned = plan.mode != uv::PinMode::Anchors;
        if (tr.lscm != uv::SdLscmStart::Used || pinned || !rep.converged) {
          printf("TRAIL %s [%s] chart %u: start %s (LSCM: %s, %u flips, %u overlaps); %d iterations, strategy %d, "
                 "energy %.6g to %.6g, %s, %s",
                 uvcases::label(run).c_str(), uvcases::coord_name(coord), c, uv::start_kind_name(tr.start),
                 uv::sd_lscm_start_name(tr.lscm), tr.lscm_flips, tr.lscm_overlaps, tr.iterations, tr.strategy,
                 tr.energy_first, tr.energy, rep.converged ? "converged" : "NOT converged",
                 uv::accept_code_name(cr.accept));
          if (pinned) {
            litestl::util::Vector<uint32_t> pins;
            if (plan.mode == uv::PinMode::Translate) {
              pins.append(plan.one);
            }
            for (const uint32_t u : plan.hard) {
              pins.append(u);
            }
            for (const uint32_t u : plan.soft) {
              pins.append(u);
            }
            printf("; pins %s, %d counted, farthest %.3e of the diameter%s", uv::pin_mode_name(plan.mode),
                   int(pins.size()), pin_error_rel(cs, c, pins, uv),
                   (rep.codes & uv::param_code_bit(uv::ParamCode::PinsUnmet)) ? ", PinsUnmet" : "");
          }
          printf("\n");
        }
      }
    }
  }
  printf("trails: %u charts; starts LSCM %u, Tutte %u; LSCM start:", charts, lscm_starts, tutte_starts);
  for (int i = 0; i < 7; i++) {
    if (by_lscm[i]) {
      printf(" %s %u", uv::sd_lscm_start_name(uv::SdLscmStart(i)), by_lscm[i]);
    }
  }
  printf("\n");
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const ue::FamilyArgs args(argc, argv);
  uv::TutteSdMethod m;
  bool trail = false;
  for (int i = 1; i < argc; i++) {
    const std::string_view a(argv[i]);
    trail |= a == "--trail";
    if (i + 1 < argc && a == "--start") {
      m.opt.lscm_start = std::string_view(argv[i + 1]) != "tutte";
    }
    if (i + 1 < argc && a == "--lscm-pins") {
      m.opt.lscm.ignore_pins = std::string_view(argv[i + 1]) != "honour";
    }
  }
  if (trail) {
    print_trails(m, args);
    return ut_test_end();
  }
  ue::run_family(m, expect::kTutteSd, args, {});
  return ut_test_end();
}
