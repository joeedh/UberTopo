/* ARAP (arap.h). */

#include "ubertopo/uv/param/arap.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "litestl/solve/problem.h"
#include "litestl/solve/strategy.h"
#include "ubertopo/uv/param/accept.h"
#include "ubertopo/uv/param/guard.h"
#include "ubertopo/uv/param/nonlinear.h"
#include "ubertopo/uv/param/pins.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace solve = litestl::solve;
using topo::NONE;

namespace {

void add_totals(const ChartReport &from, ChartReport &to)
{
  to.iterations += from.iterations;
  to.evaluations += from.evaluations;
  to.budget_iterations += from.budget_iterations;
  to.budget_evaluations += from.budget_evaluations;
}

int32_t strategy_iterations(const solve::SolveReport &r)
{
  int32_t n = 0;
  for (const solve::StrategyReport &s : r.strategies) {
    n += s.iterations;
  }
  return n;
}

} // namespace

bool arap_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, std::span<const TriClass> judge_cls,
                const ArapOptions &opt, util::Vector<double2> &uv, ChartReport &rep, const char *&reason,
                ArapTrail *trail)
{
  ArapTrail tr_own;
  ArapTrail &tr = trail ? *trail : tr_own;
  tr = ArapTrail();
  const ChartView v = cs.chart(c);
  const int32_t n = int32_t(v.uv_count());
  const uint32_t u0 = v.uv_begin;
  const int32_t sl = cs.info[int(c)].scale_log2;
  const double up = std::ldexp(1.0, sl), down = std::ldexp(1.0, -sl);

  PinPlan plan;
  plan_pins(cs, c, plan);
  if (plan.dropped.size()) {
    rep.codes |= param_code_bit(ParamCode::PinsCoincide);
    rep.unmet_pin = plan.dropped[0];
  }

  /* 1. the start: LSCM's layout, with its pins and its mirroring */
  util::Vector<double2> start;
  {
    ChartReport lrep;
    const bool ok = lscm_chart(cs, c, op_cls, opt.lscm, start, lrep, reason);
    add_totals(lrep, rep);
    if (!ok) {
      return false;
    }
    rep.mirrored = lrep.mirrored;
  }
  const bool mirrored = rep.mirrored != 0;
  const double sv = mirrored ? -1.0 : 1.0;
  /* the solve frame: scaled, v negated for a mirrored chart */
  util::Vector<double> x;
  x.resize(size_t(n) * 2);
  for (int32_t i = 0; i < n; i++) {
    x[i * 2] = start[i][0] * up;
    x[i * 2 + 1] = sv * start[i][1] * up;
  }
  auto target = [&](uint32_t u) {
    const double2 &t = cs.uv_pin_target[int(u)];
    return double2(t[0] * up, sv * t[1] * up);
  };
  util::Vector<uint32_t> counted; /* the pins that define the similarity */
  if (plan.mode == PinMode::Pinned) {
    for (const uint32_t h : plan.hard) {
      counted.append(h);
    }
    for (const uint32_t s : plan.soft) {
      counted.append(s);
    }
  }

  FlipGuard2d guard;
  util::Vector<TriClass> gcls;
  add_guard_rows(cs, c, op_cls, judge_cls, guard, gcls);
  const std::span<const TriClass> gspan(gcls.data(), gcls.size());
  GuardCount g0 = count_invalid(guard, gspan, x.data());
  tr.start_flips = g0.invalid;

  /* Tutte's start, if LSCM's flips */
  if (g0.invalid > 0) {
    util::Vector<double2> tw;
    ChartReport trep;
    const char *treason = nullptr;
    const bool ok = tutte_chart(cs, c, op_cls, opt.tutte, tw, trep, treason);
    add_totals(trep, rep);
    if (ok) {
      util::Vector<double> xt;
      xt.resize(size_t(n) * 2);
      for (int32_t i = 0; i < n; i++) {
        xt[i * 2] = tw[i][0] * up;
        xt[i * 2 + 1] = tw[i][1] * up;
      }
      if (counted.size()) {
        util::Vector<double2> from, to;
        for (const uint32_t u : counted) {
          from.append(double2(xt[int(u - u0) * 2], xt[int(u - u0) * 2 + 1]));
          to.append(target(u));
        }
        const Similarity sim = fit_keep_similarity(std::span<const double2>(from.data(), from.size()),
                                                   std::span<const double2>(to.data(), to.size()));
        if (sim.ok) {
          for (int32_t i = 0; i < n; i++) {
            const double2 p = sim.apply(double2(xt[i * 2], xt[i * 2 + 1]));
            xt[i * 2] = p[0];
            xt[i * 2 + 1] = p[1];
          }
        }
        for (const uint32_t h : plan.hard) {
          const double2 t = target(h);
          xt[int(h - u0) * 2] = t[0];
          xt[int(h - u0) * 2 + 1] = t[1];
        }
      }
      const GuardCount gt = count_invalid(guard, gspan, xt.data());
      if (gt.invalid < g0.invalid) {
        x = xt;
        g0 = gt;
        tr.tutte_start = true;
      }
    }
  }
  rep.start = tr.tutte_start ? StartKind::Tutte : StartKind::Lscm;
  util::Vector<uint8_t> mask0;
  count_invalid(guard, gspan, x.data(), &mask0);

  /* 2. the target scale: the similarity the pins define (§15 item 10) */
  double s = 1.0;
  if (counted.size() >= 2) {
    LscmOptions lo = opt.lscm;
    lo.ignore_pins = true;
    util::Vector<double2> unp;
    ChartReport prep;
    const char *preason = nullptr;
    const bool ok = lscm_chart(cs, c, op_cls, lo, unp, prep, preason);
    add_totals(prep, rep);
    if (ok) {
      util::Vector<double2> from, to;
      for (const uint32_t u : counted) {
        const double2 &p = unp[int(u - u0)];
        from.append(double2(p[0] * up, p[1] * up)); /* the chart's own orientation, as LSCM's reflection test */
        to.append(target(u));
      }
      const Similarity sim = fit_keep_similarity(std::span<const double2>(from.data(), from.size()),
                                                 std::span<const double2>(to.data(), to.size()));
      if (sim.ok && sim.scale > 0.0 && std::isfinite(sim.scale)) {
        s = sim.scale;
      }
    }
  }
  tr.scale = s;
  if (s != 1.0) {
    for (int32_t r = 0; r < guard.rows(); r++) {
      guard.set_margin(r, guard.margin(r) * (s * s));
    }
  }

  uint32_t anchor_a = NONE, anchor_b = NONE;
  if (plan.mode != PinMode::Pinned && !find_anchors(cs, c, anchor_a, anchor_b)) {
    reason = "no anchors: the chart's boundary is a single point";
    return false;
  }

  /* 3. local/global */
  util::Vector<double> xa = x;
  bool lg_ok = false, lg_converged = false;
  {
    const auto t_prepare = std::chrono::steady_clock::now();
    solve::Problem problem(n, 2);
    ArapLocalKind ak(s);
    EdgeSpringLocalKind sk;
    NlSoftPinKind pk;
    const double wa = add_chart_terms(cs, c, op_cls, opt.policy, ak, sk);
    problem.add_kind(&ak);
    if (sk.rows()) {
      problem.add_kind(&sk);
    }
    for (const uint32_t u : plan.soft) {
      if (plan.mode == PinMode::Pinned) {
        pk.add(int32_t(u - u0), target(u), opt.soft_pin_weight);
      }
    }
    if (pk.rows()) {
      problem.add_kind(&pk);
    }
    if (plan.mode == PinMode::Pinned) {
      for (const uint32_t h : plan.hard) {
        problem.fix_block(int32_t(h - u0));
      }
    }
    else {
      problem.fix_block(int32_t(anchor_a - u0));
    }
    ak.local_step(util::IndexRange(0, ak.rows()), xa.data());
    sk.local_step(util::IndexRange(0, sk.rows()), xa.data());
    solve::Solver solver;
    if (solver.prepare(problem) != solve::ProblemError::None) {
      reason = "ARAP's problem failed to prepare";
      return false;
    }
    tr.local_global_prepare_seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - t_prepare).count();
    const solve::StrategySpec spec{solve::StrategyKind::LocalGlobal,
                                   {opt.local_global.iterations, opt.local_global.evaluations}};
    /* the scalar mode: the global matrix is L ⊗ I₂ (linear.h) */
    UvLinearSolver linear(opt.linear, opt.pivot_rel, true);
    const solve::SolveOptions so =
        nl_solve_options(std::span<const solve::StrategySpec>(&spec, 1), linear, opt.energy_floor * wa);
    const solve::SolveReport r = solver.solve(util::span<double>(xa.data(), size_t(xa.size())), so);
    add_solve_totals(r, so, rep);
    lg_ok = r.converged_or_decreasing();
    lg_converged = r.converged();
    tr.local_global_iterations = strategy_iterations(r);
    tr.local_global_scalar = linear.stats().factorizations > 0 && linear.scalar();
    tr.local_global_seconds = r.seconds;
  }

  /* 4. the guarded Newton stage */
  const uint32_t newly = count_new_flips(guard, gspan, std::span<const uint8_t>(mask0.data(), mask0.size()), xa.data());
  tr.local_global_flips = newly;
  const bool run_newton = opt.newton_stage == ArapNewton::Always ||
                          (opt.newton_stage == ArapNewton::IfNeeded && (newly > 0 || !lg_converged));
  util::Vector<double> &xf = xa;
  bool converged = lg_ok;
  if (run_newton) {
    tr.newton = true;
    tr.newton_from_start = newly > 0;
    if (newly > 0) {
      xa = x;
    }
    solve::Problem problem(n, 2);
    IsoKind ik(IsoEnergy::Arap, s);
    EdgeSpringKind sk;
    NlSoftPinKind pk;
    const double wa = add_chart_terms(cs, c, op_cls, opt.policy, ik, sk);
    problem.add_kind(&ik);
    if (sk.rows()) {
      problem.add_kind(&sk);
    }
    for (const uint32_t u : plan.soft) {
      if (plan.mode == PinMode::Pinned) {
        pk.add(int32_t(u - u0), target(u), opt.soft_pin_weight);
      }
    }
    if (pk.rows()) {
      problem.add_kind(&pk);
    }
    guard.cap_margins(xa.data());
    problem.add_kind(&guard);
    if (plan.mode == PinMode::Pinned) {
      for (const uint32_t h : plan.hard) {
        problem.fix_block(int32_t(h - u0));
      }
    }
    else {
      add_gauge(problem, int32_t(anchor_a - u0), int32_t(anchor_b - u0), xa.data());
    }
    solve::Solver solver;
    if (solver.prepare(problem) != solve::ProblemError::None) {
      reason = "ARAP's Newton problem failed to prepare";
      return false;
    }
    const solve::StrategySpec spec{solve::StrategyKind::Newton, {opt.newton.iterations, opt.newton.evaluations}};
    UvLinearSolver linear(opt.newton_linear, opt.pivot_rel);
    const solve::SolveOptions so =
        nl_solve_options(std::span<const solve::StrategySpec>(&spec, 1), linear, opt.energy_floor * wa);
    const solve::SolveReport r = solver.solve(util::span<double>(xa.data(), size_t(xa.size())), so);
    add_solve_totals(r, so, rep);
    tr.newton_iterations = strategy_iterations(r);
    /* from local/global's result, Newton only lowers the energy */
    converged = r.converged_or_decreasing() || (newly == 0 && lg_ok);
  }

  /* 5. back to the chart's frame, placed */
  util::Vector<double2> local;
  local.resize(n);
  for (int32_t i = 0; i < n; i++) {
    local[i] = double2(xf[i * 2], sv * xf[i * 2 + 1]);
  }
  if (plan.mode != PinMode::Pinned) {
    /* turn the anchors back onto +u, as LSCM leaves them */
    const double2 pa = local[int(anchor_a - u0)], pb = local[int(anchor_b - u0)];
    const double dx = pb[0] - pa[0], dy = pb[1] - pa[1];
    const double len = std::sqrt(dx * dx + dy * dy);
    if (len > 0.0 && std::isfinite(len) && dy != 0.0) {
      const double cth = dx / len, sth = dy / len;
      for (double2 &p : local) {
        p = double2(cth * p[0] + sth * p[1], -sth * p[0] + cth * p[1]);
      }
    }
    place_unpinned(cs, c, std::span<double2>(local.data(), size_t(n)), opt.principal_axes);
    if (plan.mode == PinMode::Translate) {
      const double2 &t = cs.uv_pin_target[int(plan.one)];
      const double2 ts(t[0] * up, t[1] * up);
      const double2 at = local[int(plan.one - u0)];
      for (int32_t i = 0; i < n; i++) {
        local[i] = double2(ts[0] + (local[i][0] - at[0]), ts[1] + (local[i][1] - at[1]));
      }
    }
  }
  uv.resize(n);
  for (int32_t i = 0; i < n; i++) {
    uv[i] = double2(local[i][0] * down, local[i][1] * down);
  }
  rep.solved = 1;
  rep.converged = converged;
  const util::Vector<uint32_t> *lists[] = {&plan.soft, &plan.unused};
  check_pins_unmet(cs, lists, u0, std::span<const double2>(uv.data(), size_t(n)), rep);
  return true;
}

void ArapMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  util::Vector<TriClass> op_cls, judge_cls;
  classify_tris(cs, cs.op, op_cls);
  classify_tris(cs, cs.judge, judge_cls);
  const std::span<const TriClass> ops(op_cls.data(), op_cls.size());
  const std::span<const TriClass> js(judge_cls.data(), judge_cls.size());
  AcceptOptions aopt;
  run_single_stage(in, out, js, aopt, [&](uint32_t c, util::Vector<double2> &uv, ChartReport &rep, const char *&reason) {
    return arap_chart(cs, c, ops, js, opt, uv, rep, reason);
  });
}

} // namespace ubertopo::uv
