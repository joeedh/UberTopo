/* Tutte+SD (tutte_sd.h). */

#include "ubertopo/uv/param/tutte_sd.h"

#include <cmath>

#include "litestl/solve/problem.h"
#include "litestl/solve/strategy.h"
#include "ubertopo/uv/param/accept.h"
#include "ubertopo/uv/param/guard.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/nonlinear.h"
#include "ubertopo/uv/param/pins.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace solve = litestl::solve;
using topo::NONE;

bool tutte_sd_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls,
                    std::span<const TriClass> judge_cls, const TutteSdOptions &opt, util::Vector<double2> &uv,
                    ChartReport &rep, const char *&reason, TutteSdTrail *trail)
{
  TutteSdTrail tr_own;
  TutteSdTrail &tr = trail ? *trail : tr_own;
  tr = TutteSdTrail();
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

  /* the start: Tutte's layout, in the scaled frame */
  util::Vector<double2> tw;
  {
    ChartReport trep;
    const bool ok = tutte_chart(cs, c, op_cls, opt.tutte, tw, trep, reason);
    rep.iterations += trep.iterations;
    rep.evaluations += trep.evaluations;
    rep.budget_iterations += trep.budget_iterations;
    rep.budget_evaluations += trep.budget_evaluations;
    if (!ok) {
      return false;
    }
  }
  util::Vector<double> x;
  x.resize(size_t(n) * 2);
  for (int32_t i = 0; i < n; i++) {
    x[i * 2] = tw[i][0] * up;
    x[i * 2 + 1] = tw[i][1] * up;
  }
  auto target = [&](uint32_t u) {
    const double2 &t = cs.uv_pin_target[int(u)];
    return double2(t[0] * up, t[1] * up);
  };
  util::Vector<uint32_t> counted;
  if (plan.mode == PinMode::Pinned) {
    for (const uint32_t h : plan.hard) {
      counted.append(h);
    }
    for (const uint32_t s : plan.soft) {
      counted.append(s);
    }
    /* Tutte's layout onto the pins */
    util::Vector<double2> from, to;
    for (const uint32_t u : counted) {
      from.append(double2(x[int(u - u0) * 2], x[int(u - u0) * 2 + 1]));
      to.append(target(u));
    }
    const Similarity sim = fit_keep_similarity(std::span<const double2>(from.data(), from.size()),
                                               std::span<const double2>(to.data(), to.size()));
    if (sim.ok) {
      for (int32_t i = 0; i < n; i++) {
        const double2 p = sim.apply(double2(x[i * 2], x[i * 2 + 1]));
        x[i * 2] = p[0];
        x[i * 2 + 1] = p[1];
      }
    }
  }

  UvFlipGuard guard;
  util::Vector<TriClass> gcls;
  add_guard_rows(cs, c, op_cls, judge_cls, guard, gcls);
  util::Vector<uint8_t> mask0;
  const GuardCount g0 = count_invalid(guard, std::span<const TriClass>(gcls.data(), gcls.size()), x.data(), &mask0);
  tr.start_flips = g0.invalid;
  const uint32_t nop = v.op_end - v.op_begin; /* the guard's first rows are the operator triangles */
  for (uint32_t t = 0; t < nop; t++) {
    tr.start_springs += mask0[int(t)] && op_cls[v.op_begin + t] != TriClass::NearDegenerate ? 1 : 0;
  }

  uint32_t anchor_a = NONE, anchor_b = NONE;
  if (plan.mode != PinMode::Pinned && !find_anchors(cs, c, anchor_a, anchor_b)) {
    reason = "no anchors: the chart's boundary is a single point";
    return false;
  }

  solve::Problem problem(n, 2);
  IsoKind ik(IsoEnergy::SymmetricDirichlet);
  EdgeSpringKind sk;
  NlSoftPinKind pk;
  const double wa = add_chart_terms(cs, c, op_cls, opt.policy, ik, sk,
                                    std::span<const uint8_t>(mask0.data(), size_t(nop)));
  problem.add_kind(&ik);
  if (sk.rows()) {
    problem.add_kind(&sk);
  }
  for (const uint32_t u : counted) {
    pk.add(int32_t(u - u0), target(u), opt.soft_pin_weight);
  }
  if (pk.rows()) {
    problem.add_kind(&pk);
  }
  cap_margins(guard, x.data());
  problem.add_kind(&guard);
  if (plan.mode != PinMode::Pinned) {
    add_gauge(problem, int32_t(anchor_a - u0), int32_t(anchor_b - u0), x.data());
  }
  solve::Solver solver;
  if (solver.prepare(problem) != solve::ProblemError::None) {
    reason = "Tutte+SD's problem failed to prepare";
    return false;
  }
  const solve::StrategySpec specs[3] = {
      {solve::StrategyKind::Newton, {opt.newton.iterations, opt.newton.evaluations}},
      {solve::StrategyKind::Lbfgs, {opt.lbfgs.iterations, opt.lbfgs.evaluations}},
      {solve::StrategyKind::GradientDescent, {opt.gradient_descent.iterations, opt.gradient_descent.evaluations}},
  };
  const solve::SolveOptions so = nl_solve_options(specs, opt.pivot_rel, opt.energy_floor * wa);
  const solve::SolveReport r = solver.solve(util::span<double>(x.data(), size_t(x.size())), so);
  add_solve_totals(r, so, rep);
  tr.strategy = r.strategy;
  for (const solve::StrategyReport &s : r.strategies) {
    tr.iterations += s.iterations;
  }
  tr.energy_first = r.energy_first;
  tr.energy = r.energy;

  util::Vector<double2> local;
  local.resize(n);
  for (int32_t i = 0; i < n; i++) {
    local[i] = double2(x[i * 2], x[i * 2 + 1]);
  }
  if (plan.mode != PinMode::Pinned) {
    place_unpinned(cs, c, std::span<double2>(local.data(), size_t(n)), false);
    if (plan.mode == PinMode::Translate) {
      const double2 ts = target(plan.one);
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
  rep.converged = r.converged_or_decreasing();
  const util::Vector<uint32_t> *lists[] = {&plan.hard, &plan.soft, &plan.unused};
  check_pins_unmet(cs, lists, u0, std::span<const double2>(uv.data(), size_t(n)), rep);
  return true;
}

void TutteSdMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  util::Vector<TriClass> op_cls, judge_cls;
  classify_tris(cs, cs.op, op_cls);
  classify_tris(cs, cs.judge, judge_cls);
  const std::span<const TriClass> ops(op_cls.data(), op_cls.size());
  const std::span<const TriClass> js(judge_cls.data(), judge_cls.size());
  AcceptOptions aopt;
  run_single_stage(in, out, js, aopt, [&](uint32_t c, util::Vector<double2> &uv, ChartReport &rep, const char *&reason) {
    return tutte_sd_chart(cs, c, ops, js, opt, uv, rep, reason);
  });
}

} // namespace ubertopo::uv
