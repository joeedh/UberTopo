/* LSCM (lscm.h). */

#include "ubertopo/uv/param/lscm.h"

#include <algorithm>
#include <cmath>

#include "litestl/solve/problem.h"
#include "litestl/solve/strategy.h"
#include "litestl/solve/terms.h"
#include "ubertopo/uv/param/accept.h"
#include "ubertopo/uv/param/pins.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace solve = litestl::solve;
using topo::NONE;

namespace {

/* One row per operator triangle: the conformal residual of lscm.h, with the
 * frame's coefficients premultiplied by s (a = s x1, b = s x2, c = s y2). */
class LscmKind : public solve::ResidualKind<LscmKind, 3, 2, 2> {
public:
  static constexpr bool kLinear = true;

  const char *name() const override
  {
    return "lscm";
  }
  void add(int32_t i0, int32_t i1, int32_t i2, double a, double b, double c, double w)
  {
    const int32_t blocks[3] = {i0, i1, i2};
    append_row(blocks, w);
    coef_.append({a, b, c});
  }
  void row_residual(int32_t row, const double *xs, double *r, double *J) const
  {
    const std::array<double, 3> &k = coef_[row];
    const double a = k[0], b = k[1], c = k[2];
    const double du1 = xs[2] - xs[0], dv1 = xs[3] - xs[1];
    const double du2 = xs[4] - xs[0], dv2 = xs[5] - xs[1];
    r[0] = c * du1 + b * dv1 - a * dv2;
    r[1] = a * du2 - b * du1 + c * dv1;
    if (J) {
      /* d r0 / d (u0 v0 u1 v1 u2 v2) */
      J[0] = -c;
      J[1] = a - b;
      J[2] = c;
      J[3] = b;
      J[4] = 0.0;
      J[5] = -a;
      /* d r1 */
      J[6] = b - a;
      J[7] = -c;
      J[8] = -b;
      J[9] = c;
      J[10] = a;
      J[11] = 0.0;
    }
  }

private:
  util::Vector<std::array<double, 3>> coef_;
};

/* A soft pin: r = x - target, weight w. */
class SoftPinKind : public solve::ResidualKind<SoftPinKind, 1, 2, 2> {
public:
  static constexpr bool kLinear = true;

  const char *name() const override
  {
    return "soft_pin";
  }
  void add(int32_t block, double tu, double tv, double w)
  {
    append_row(&block, w);
    target_.append(double2(tu, tv));
  }
  void row_residual(int32_t row, const double *xs, double *r, double *J) const
  {
    r[0] = xs[0] - target_[row][0];
    r[1] = xs[1] - target_[row][1];
    if (J) {
      J[0] = 1.0;
      J[1] = 0.0;
      J[2] = 0.0;
      J[3] = 1.0;
    }
  }

private:
  util::Vector<double2> target_;
};

double frame_l1(const TriFrame &f)
{
  const double e1 = f.x1;
  const double e2 = std::sqrt(f.x2 * f.x2 + f.y2 * f.y2);
  const double dx = f.x2 - f.x1;
  const double e3 = std::sqrt(dx * dx + f.y2 * f.y2);
  return std::max(e1, std::max(e2, e3));
}

/* A fixed block and its value (scaled frame). */
struct Fix {
  int32_t block;
  double2 at;
};

struct SoftTerm {
  int32_t block;
  double2 at;
};

/* One direct solve of the chart's LSCM energy with @p fixed blocks and
 * @p soft terms; x holds the result (chart-local, scaled). */
bool solve_lscm(LscmKind &kind, int32_t n, std::span<const Fix> fixed, std::span<const SoftTerm> soft,
                const LscmOptions &opt, util::Vector<double> &x, ChartReport &rep)
{
  solve::Problem problem(n, 2);
  problem.add_kind(&kind);
  SoftPinKind sk;
  for (const SoftTerm &s : soft) {
    sk.add(s.block, s.at[0], s.at[1], opt.soft_pin_weight);
  }
  if (soft.size()) {
    problem.add_kind(&sk);
  }
  x.clear();
  x.resize(size_t(n) * 2);
  for (int i = 0; i < x.size(); i++) {
    x[i] = 0.0;
  }
  for (const Fix &f : fixed) {
    problem.fix_block(f.block);
    x[int(f.block) * 2] = f.at[0];
    x[int(f.block) * 2 + 1] = f.at[1];
  }
  solve::Solver solver;
  rep.budget_iterations += opt.budget.iterations;
  rep.budget_evaluations += opt.budget.evaluations;
  if (solver.prepare(problem) != solve::ProblemError::None) {
    return false;
  }
  UvLinearSolver linear(opt.linear, opt.pivot_rel);
  solve::SolveOptions so;
  so.strategies.append({solve::StrategyKind::Direct, {opt.budget.iterations, opt.budget.evaluations}});
  so.linear_solver = &linear;
  const solve::SolveReport r = solver.solve(util::span<double>(x.data(), size_t(x.size())), so);
  for (const solve::StrategyReport &s : r.strategies) {
    rep.iterations += s.iterations;
    rep.evaluations += s.evaluations;
  }
  rep.converged = r.converged_or_decreasing() ? rep.converged : 0;
  return r.converged();
}

} // namespace

void chart_areas(const ChartSet &cs, uint32_t c, std::span<const double2> uv, double &twice_a3d, double &twice_auv)
{
  const ChartView v = cs.chart(c);
  twice_a3d = 0.0;
  twice_auv = 0.0;
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    const TriFrame &f = cs.judge.frame[int(t)];
    twice_a3d += f.x1 * f.y2;
    const auto &tv = cs.judge.verts[int(t)];
    const double2 &a = uv[tv[0] - v.uv_begin], &b = uv[tv[1] - v.uv_begin], &d = uv[tv[2] - v.uv_begin];
    const double cross = (b[0] - a[0]) * (d[1] - a[1]) - (b[1] - a[1]) * (d[0] - a[0]);
    twice_auv += std::fabs(cross);
  }
}

void place_unpinned(const ChartSet &cs, uint32_t c, std::span<double2> uv, bool principal_axes)
{
  if (uv.empty()) {
    return;
  }
  double a3, auv;
  chart_areas(cs, c, uv, a3, auv);
  if (a3 > 0.0 && auv > 0.0 && std::isfinite(a3) && std::isfinite(auv)) {
    const double k = std::sqrt(a3 / auv);
    for (double2 &p : uv) {
      p = double2(p[0] * k, p[1] * k);
    }
  }
  if (principal_axes) {
    double mx = 0.0, my = 0.0;
    for (const double2 &p : uv) {
      mx += p[0];
      my += p[1];
    }
    mx /= double(uv.size());
    my /= double(uv.size());
    double sxx = 0.0, sxy = 0.0, syy = 0.0;
    for (const double2 &p : uv) {
      const double x = p[0] - mx, y = p[1] - my;
      sxx += x * x;
      sxy += x * y;
      syy += y * y;
    }
    double l0, l1, cth, sth;
    solve::eigen_sym2(sxx, sxy, syy, l0, l1, cth, sth);
    if (cth < 0.0 || (cth == 0.0 && sth < 0.0)) {
      cth = -cth;
      sth = -sth;
    }
    if (l0 > l1 && std::isfinite(cth) && std::isfinite(sth)) {
      /* rotate by -theta: the major axis (cth, sth) goes to +u */
      for (double2 &p : uv) {
        p = double2(cth * p[0] + sth * p[1], -sth * p[0] + cth * p[1]);
      }
    }
  }
  double2 lo = uv[0], hi = uv[0];
  for (const double2 &p : uv) {
    lo = double2(std::min(lo[0], p[0]), std::min(lo[1], p[1]));
    hi = double2(std::max(hi[0], p[0]), std::max(hi[1], p[1]));
  }
  const double2 mid((lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5);
  for (double2 &p : uv) {
    p = double2(p[0] - mid[0], p[1] - mid[1]);
  }
}

double mean_term_weight(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const Policy &policy)
{
  const ChartView v = cs.chart(c);
  double sum = 0.0;
  uint32_t n = 0;
  for (uint32_t t = v.op_begin; t < v.op_end; t++) {
    const ClassPolicy &p = policy.of(op_cls[t]);
    if (p.weight > 0.0) {
      sum += p.weight;
      n++;
    }
  }
  return n ? sum / double(n) : 1.0;
}

bool lscm_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const LscmOptions &opt,
                util::Vector<double2> &uv, ChartReport &rep, const char *&reason, std::span<const TriFrame> frames)
{
  const ChartView v = cs.chart(c);
  const int32_t n = int32_t(v.uv_count());
  const uint32_t u0 = v.uv_begin;
  const int32_t sl = cs.info[int(c)].scale_log2;
  rep.converged = 1;

  /* the energy */
  LscmKind kind;
  const double mean_w = mean_term_weight(cs, c, op_cls, opt.policy);
  for (uint32_t t = v.op_begin; t < v.op_end; t++) {
    const TriFrame &f = frames.empty() ? cs.op.frame[int(t)] : frames[t - v.op_begin];
    const ClassPolicy &p = opt.policy.of(op_cls[t]);
    const auto &tv = cs.op.verts[int(t)];
    const double twice_a = f.x1 * f.y2;
    double s = 0.0, w = 0.0;
    if (p.weight > 0.0 && twice_a > 0.0) {
      s = 1.0 / std::sqrt(twice_a);
      w = p.weight;
    }
    else if (p.stand_in == StandIn::OwnTerm || p.weight > 0.0) {
      const double l1 = frame_l1(f);
      s = l1 > 0.0 ? 1.0 / l1 : 0.0;
      w = (p.stand_in == StandIn::OwnTerm ? p.stand_in_weight : p.weight) * mean_w;
    }
    kind.add(int32_t(tv[0] - u0), int32_t(tv[1] - u0), int32_t(tv[2] - u0), s * f.x1, s * f.x2, s * f.y2, w);
  }

  PinPlan plan;
  if (!opt.ignore_pins) {
    plan_pins(cs, c, plan);
  }
  if (plan.dropped.size()) {
    rep.codes |= param_code_bit(ParamCode::PinsCoincide);
    rep.unmet_pin = plan.dropped[0];
  }

  util::Vector<double> x;
  util::Vector<double2> local;
  local.resize(n);

  /* the unpinned layout: two anchors at their 3-D distance */
  auto solve_anchored = [&]() -> bool {
    uint32_t a, b;
    if (!find_anchors(cs, c, a, b)) {
      reason = "no anchors: the chart's boundary is a single point";
      return false;
    }
    const double3 &pa = cs.uv_pos[int(a)], &pb = cs.uv_pos[int(b)];
    const double dx = pb[0] - pa[0], dy = pb[1] - pa[1], dz = pb[2] - pa[2];
    const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
    const Fix fixed[2] = {{int32_t(a - u0), double2(0.0, 0.0)}, {int32_t(b - u0), double2(d, 0.0)}};
    if (!solve_lscm(kind, n, fixed, {}, opt, x, rep)) {
      reason = "the LSCM solve failed (the factorization)";
      return false;
    }
    for (int32_t i = 0; i < n; i++) {
      local[i] = double2(x[i * 2], x[i * 2 + 1]);
    }
    return true;
  };

  const double up = std::ldexp(1.0, sl), down = std::ldexp(1.0, -sl);
  bool mirrored = false;
  switch (plan.mode) {
    case PinMode::Anchors:
      if (!solve_anchored()) {
        return false;
      }
      place_unpinned(cs, c, std::span<double2>(local.data(), size_t(n)), opt.principal_axes);
      break;
    case PinMode::Translate: {
      if (!solve_anchored()) {
        return false;
      }
      place_unpinned(cs, c, std::span<double2>(local.data(), size_t(n)), opt.principal_axes);
      const double2 &t = cs.uv_pin_target[int(plan.one)];
      const double2 ts(t[0] * up, t[1] * up);
      const double2 at = local[int(plan.one - u0)];
      for (int32_t i = 0; i < n; i++) {
        local[i] = double2(ts[0] + (local[i][0] - at[0]), ts[1] + (local[i][1] - at[1]));
      }
      break;
    }
    case PinMode::Pinned: {
      if (plan.reflect_test) {
        if (!solve_anchored()) {
          return false;
        }
        util::Vector<double2> from, to;
        for (const uint32_t h : plan.hard) {
          from.append(local[int(h - u0)]);
          to.append(cs.uv_pin_target[int(h)]);
        }
        mirrored = fit_similarity(std::span<const double2>(from.data(), from.size()),
                                  std::span<const double2>(to.data(), to.size()))
                       .reflect_better;
      }
      const double sv = mirrored ? -1.0 : 1.0;
      util::Vector<Fix> fixed;
      util::Vector<SoftTerm> soft;
      for (const uint32_t h : plan.hard) {
        const double2 &t = cs.uv_pin_target[int(h)];
        fixed.append({int32_t(h - u0), double2(t[0] * up, sv * t[1] * up)});
      }
      for (const uint32_t s : plan.soft) {
        const double2 &t = cs.uv_pin_target[int(s)];
        soft.append({int32_t(s - u0), double2(t[0] * up, sv * t[1] * up)});
      }
      if (!solve_lscm(kind, n, std::span<const Fix>(fixed.data(), fixed.size()),
                      std::span<const SoftTerm>(soft.data(), soft.size()), opt, x, rep))
      {
        reason = "the LSCM solve failed (the factorization)";
        return false;
      }
      for (int32_t i = 0; i < n; i++) {
        local[i] = double2(x[i * 2], sv * x[i * 2 + 1]);
      }
      break;
    }
  }

  uv.resize(n);
  for (int32_t i = 0; i < n; i++) {
    uv[i] = double2(local[i][0] * down, local[i][1] * down);
  }
  rep.mirrored = mirrored;
  rep.solved = 1;

  /* soft pins left farther than kPinUnmetRel of the chart's UV diameter */
  if (plan.soft.size() || plan.unused.size()) {
    double2 lo = uv[0], hi = uv[0];
    for (const double2 &p : uv) {
      lo = double2(std::min(lo[0], p[0]), std::min(lo[1], p[1]));
      hi = double2(std::max(hi[0], p[0]), std::max(hi[1], p[1]));
    }
    const double dx = hi[0] - lo[0], dy = hi[1] - lo[1];
    const double tol = defaults::kPinUnmetRel * std::sqrt(dx * dx + dy * dy);
    for (const util::Vector<uint32_t> *list : {&plan.soft, &plan.unused}) {
      for (const uint32_t s : *list) {
        const double2 &t = cs.uv_pin_target[int(s)], &p = uv[int(s - u0)];
        const double ex = p[0] - t[0], ey = p[1] - t[1];
        if (!(std::sqrt(ex * ex + ey * ey) <= tol)) {
          if (!(rep.codes & param_code_bit(ParamCode::PinsUnmet)) && rep.unmet_pin == NONE) {
            rep.unmet_pin = s;
          }
          rep.codes |= param_code_bit(ParamCode::PinsUnmet);
        }
      }
    }
  }
  return true;
}

void LscmMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  util::Vector<TriClass> op_cls, judge_cls;
  classify_tris(cs, cs.op, op_cls);
  classify_tris(cs, cs.judge, judge_cls);
  const std::span<const TriClass> ops(op_cls.data(), op_cls.size());
  AcceptOptions aopt;
  run_single_stage(in, out, std::span<const TriClass>(judge_cls.data(), judge_cls.size()), aopt,
                   [&](uint32_t c, util::Vector<double2> &uv, ChartReport &rep, const char *&reason) {
                     return lscm_chart(cs, c, ops, opt, uv, rep, reason);
                   });
}

} // namespace ubertopo::uv
