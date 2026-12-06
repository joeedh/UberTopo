/* The flip guard and the nonlinear recipes' kinds (plan 2026-12-03-uv-phase3,
 * W12):
 *  - the kinds (uv/param/nonlinear.h): the signed SVD reconstructs F; the
 *    isotropic energies' gradients and Hessians against central
 *    differences; the projected Hessian is positive semi-definite; ARAP's
 *    local/global energy at its fitted rotations equals the isotropic ARAP
 *    energy; the springs' gradients;
 *  - the guard rows (uv/param/guard.h): every operator triangle, plus the
 *    T(f) triangles the flip pass replaced, no duplicates;
 *  - max_step against the exact root: on the triangles of built charts (G1,
 *    G3, G4, F3, F5, N3, D1 at LSCM's layout, random steps), each row's
 *    max_step is checked against the smallest positive root of det J(x +
 *    t dx) - margin, evaluated exactly (BigInt on the scaled doubles): the guard
 *    never allows a root before the line search's first trial (0.8 max_step),
 *    reports no limit only when there is no positive root, and is accurate;
 *  - a guarded line search never flips a triangle: symmetric Dirichlet and
 *    ARAP pulled by soft pins toward a scrambled layout, under Newton, L-BFGS
 *    and gradient descent, with a witness kind that sees every evaluated
 *    point (iterates and line-search trials); without the guard the same
 *    solves do flip triangles (the test has teeth). The same guard with
 *    every margin 0, which lifts a row's limit once rounding puts its det
 *    at 0, is run too and its flips printed (guard.h has why).
 *
 * Usage: test_uv_flip_guard [-v] */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "litestl/solve/problem.h"
#include "litestl/solve/strategy.h"
#include "litestl/solve/terms.h"
#include "support/bigint_oracle.h"
#include "support/splitmix64.h"
#include "support/uv_expect_eval.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/param/guard.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/nonlinear.h"
#include "ubertopo/uv/param/tutte.h"
#include "ut_test.h"

using namespace ubertopo;
namespace util = litestl::util;
namespace solve = litestl::solve;
namespace uvcases = test::uvcases;
namespace ue = test::uvexpect;
using litestl::math::double2;
using litestl::math::float2;
using litestl::test::BigInt;
using litestl::test::SplitMix64;

namespace {

bool verbose = false;

/* ---- the kinds ---- */

void map_of(double ar, double ai, double br, double bi, double F[4])
{
  F[0] = ar + br;
  F[1] = bi - ai;
  F[2] = bi + ai;
  F[3] = ar - br;
}

void test_svd()
{
  SplitMix64 rng(11);
  double worst = 0.0;
  int sign_bad = 0;
  for (int i = 0; i < 2000; i++) {
    double F[4];
    for (double &f : F) {
      f = rng.unit() * 4.0 - 2.0;
    }
    if (i % 7 == 0) {
      F[2] = F[1] = 0.0; /* diagonal */
    }
    if (i % 11 == 0) {
      F[3] = F[0];
      F[2] = -F[1]; /* conformal: beta = 0 */
    }
    const uv::SignedSvd2 s = uv::signed_svd2(F[0], F[1], F[2], F[3]);
    double G[4];
    const double ha = 0.5 * (s.s1 + s.s2), hb = 0.5 * (s.s1 - s.s2);
    map_of(ha * s.ca, ha * s.sa, hb * s.cb, hb * s.sb, G);
    for (int k = 0; k < 4; k++) {
      worst = std::max(worst, std::fabs(G[k] - F[k]));
    }
    const double det = F[0] * F[3] - F[1] * F[2];
    if (std::fabs(det) > 1e-9 && (det > 0) != (s.s2 > 0)) {
      sign_bad++;
    }
    if (!(s.s1 >= std::fabs(s.s2))) {
      sign_bad++;
    }
  }
  printf("svd: max |reconstruction - F| %.2e, sign errors %d\n", worst, sign_bad);
  UT_CHECK(worst < 1e-14);
  UT_CHECK(sign_bad == 0);
}

/* a random valid triangle frame and UVs (counter-clockwise image) */
void random_tri(SplitMix64 &rng, uv::TriFrame &f, double xs[6], bool flip_ok)
{
  f.x1 = 0.5 + rng.unit();
  f.x2 = rng.unit() * 1.6 - 0.3;
  f.y2 = 0.2 + rng.unit();
  for (;;) {
    for (int k = 0; k < 6; k++) {
      xs[k] = rng.unit() * 2.0 - 1.0;
    }
    xs[2] += 1.0;
    xs[5] += 1.0;
    const double det = (xs[2] - xs[0]) * (xs[5] - xs[1]) - (xs[3] - xs[1]) * (xs[4] - xs[0]);
    if (flip_ok || det > 0.05) {
      return;
    }
  }
}

double rel(double a, double b)
{
  return std::fabs(a - b) / std::max(1.0, std::max(std::fabs(a), std::fabs(b)));
}

void test_iso_kind(uv::IsoEnergy e, double scale)
{
  SplitMix64 rng(e == uv::IsoEnergy::Arap ? 21 : 22);
  double g_err = 0.0, h_err = 0.0, psd_err = 0.0;
  for (int i = 0; i < 300; i++) {
    uv::TriFrame f;
    double xs[6];
    random_tri(rng, f, xs, e == uv::IsoEnergy::Arap);
    uv::IsoKind k(e, scale);
    UT_CHECK(k.add(0, 1, 2, f, 1.0));
    double g[6], h[36], hp[36];
    const double en = k.row_gradient(0, xs, g);
    UT_CHECK(en == k.row_energy(0, xs));
    k.row_hessian(0, xs, false, h);
    k.row_hessian(0, xs, true, hp);
    for (int a = 0; a < 6; a++) {
      const double step = 1e-6;
      double xp[6], xm[6];
      std::memcpy(xp, xs, sizeof(xp));
      std::memcpy(xm, xs, sizeof(xm));
      xp[a] += step;
      xm[a] -= step;
      const double fd = (k.row_energy(0, xp) - k.row_energy(0, xm)) / (2 * step);
      g_err = std::max(g_err, rel(fd, g[a]));
      double gp[6], gm[6];
      k.row_gradient(0, xp, gp);
      k.row_gradient(0, xm, gm);
      for (int b = 0; b < 6; b++) {
        h_err = std::max(h_err, rel((gp[b] - gm[b]) / (2 * step), h[a * 6 + b]));
      }
    }
    /* PSD: v^T Hp v >= 0 for random v, relative to |Hp| */
    double hn = 0.0;
    for (const double v : hp) {
      hn = std::max(hn, std::fabs(v));
    }
    for (int r = 0; r < 20; r++) {
      double v[6], q = 0.0;
      for (double &c : v) {
        c = rng.unit() * 2.0 - 1.0;
      }
      for (int a = 0; a < 6; a++) {
        for (int b = 0; b < 6; b++) {
          q += v[a] * hp[a * 6 + b] * v[b];
        }
      }
      psd_err = std::max(psd_err, -q / std::max(hn, 1e-300));
    }
  }
  printf("%s (scale %g): gradient vs differences %.2e, Hessian %.2e, projected PSD defect %.2e\n",
         uv::iso_energy_name(e), scale, g_err, h_err, psd_err);
  UT_CHECK(g_err < 1e-6);
  UT_CHECK(h_err < 1e-5);
  UT_CHECK(psd_err < 1e-12);
}

void test_arap_local()
{
  SplitMix64 rng(31);
  double worst = 0.0;
  for (int i = 0; i < 300; i++) {
    uv::TriFrame f;
    double xs[6];
    random_tri(rng, f, xs, true);
    const double scale = 0.25 + rng.unit();
    uv::ArapLocalKind lk(scale);
    uv::IsoKind ik(uv::IsoEnergy::Arap, scale);
    UT_CHECK(lk.add(0, 1, 2, f, 1.0) && ik.add(0, 1, 2, f, 1.0));
    lk.row_local_step(0, xs);
    double r[4];
    lk.row_residual(0, xs, r, nullptr);
    const double el = 0.5 * (r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
    worst = std::max(worst, rel(el, ik.row_energy(0, xs)));
  }
  printf("arap local/global energy at the fitted rotations vs isotropic: %.2e\n", worst);
  UT_CHECK(worst < 1e-12);
}

void test_springs()
{
  SplitMix64 rng(41);
  double g_err = 0.0, h_err = 0.0;
  for (int i = 0; i < 200; i++) {
    double xs[4];
    for (double &x : xs) {
      x = rng.unit() * 2.0 - 1.0;
    }
    uv::EdgeSpringKind k;
    k.add(0, 1, 0.1 + rng.unit(), 1.0);
    double g[4], h[16];
    k.row_gradient(0, xs, g);
    k.row_hessian(0, xs, false, h);
    for (int a = 0; a < 4; a++) {
      const double step = 1e-6;
      double xp[4], xm[4];
      std::memcpy(xp, xs, sizeof(xp));
      std::memcpy(xm, xs, sizeof(xm));
      xp[a] += step;
      xm[a] -= step;
      g_err = std::max(g_err, rel((k.row_energy(0, xp) - k.row_energy(0, xm)) / (2 * step), g[a]));
      double gp[4], gm[4];
      k.row_gradient(0, xp, gp);
      k.row_gradient(0, xm, gm);
      for (int b = 0; b < 4; b++) {
        h_err = std::max(h_err, rel((gp[b] - gm[b]) / (2 * step), h[a * 4 + b]));
      }
    }
    /* the local form at its fitted direction has the spring's energy */
    uv::EdgeSpringLocalKind lk;
    lk.add(0, 1, 0.5, 1.0);
    uv::EdgeSpringKind sk;
    sk.add(0, 1, 0.5, 1.0);
    lk.row_local_step(0, xs);
    double r[2];
    lk.row_residual(0, xs, r, nullptr);
    UT_CHECK(rel(0.5 * (r[0] * r[0] + r[1] * r[1]), sk.row_energy(0, xs)) < 1e-12);
  }
  printf("springs: gradient vs differences %.2e, Hessian %.2e\n", g_err, h_err);
  UT_CHECK(g_err < 1e-6);
  UT_CHECK(h_err < 1e-5);
}

/* ---- built charts ---- */

const uvcases::CaseRun *find_run(const util::Vector<uvcases::CaseRun> &runs, const char *id, uint32_t point)
{
  for (const uvcases::CaseRun &r : runs) {
    if (std::string_view(r.def->id) == id && r.point == point) {
      return &r;
    }
  }
  return nullptr;
}

/* One built case: its chart set and LSCM's layout (world float2). */
struct Built {
  ue::CaseKeep keep;
  util::Vector<uv::TriClass> op_cls, judge_cls;
};

bool build(const util::Vector<uvcases::CaseRun> &runs, const char *id, uint32_t point, Built &b)
{
  const uvcases::CaseRun *run = find_run(runs, id, point);
  if (!run) {
    printf("no case %s point %u\n", id, point);
    return false;
  }
  const uv::LscmMethod lscm;
  ue::EvalResult r;
  if (!ue::run_case(*run, uvcases::Coord::Double, lscm, 0, r, nullptr, &b.keep)) {
    return false;
  }
  uv::classify_tris(b.keep.cs, b.keep.cs.op, b.op_cls);
  uv::classify_tris(b.keep.cs, b.keep.cs.judge, b.judge_cls);
  return true;
}

/* chart c's layout in the scaled solve frame (v negated if mirrored) */
void chart_x(const Built &b, uint32_t c, util::Vector<double> &x)
{
  const uv::ChartSet &cs = b.keep.cs;
  const uv::ChartView v = cs.chart(c);
  const double up = std::ldexp(1.0, cs.info[int(c)].scale_log2);
  const double sv = b.keep.mo.report.size() && b.keep.mo.report[int(c)].mirrored ? -1.0 : 1.0;
  x.resize(int(v.uv_count()) * 2);
  for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
    const float2 &p = b.keep.mo.uv[int(u)];
    x[int(u - v.uv_begin) * 2] = double(p[0]) * up;
    x[int(u - v.uv_begin) * 2 + 1] = sv * double(p[1]) * up;
  }
}

bool chart_finite(const util::Vector<double> &x)
{
  for (const double v : x) {
    if (!std::isfinite(v)) {
      return false;
    }
  }
  return true;
}

void test_guard_rows(const util::Vector<uvcases::CaseRun> &runs)
{
  /* F3's sheared rhombi are cloned by the flip pass: their T(f) triangles
   * need rows of their own */
  uint32_t tf_rows = 0, charts = 0;
  for (const uint32_t p : {0u, 1u, 2u}) {
    Built b;
    if (!build(runs, "F3", p, b)) {
      UT_CHECK(false);
      continue;
    }
    const uv::ChartSet &cs = b.keep.cs;
    for (uint32_t c = 0; c < cs.chart_count(); c++) {
      uv::FlipGuard2d g;
      util::Vector<uv::TriClass> gc;
      const uint32_t added = uv::add_guard_rows(cs, c, std::span<const uv::TriClass>(b.op_cls.data(), b.op_cls.size()),
                                                std::span<const uv::TriClass>(b.judge_cls.data(), b.judge_cls.size()),
                                                g, gc);
      const uv::ChartView v = cs.chart(c);
      UT_CHECK(uint32_t(g.rows()) == (v.op_end - v.op_begin) + added);
      UT_CHECK(gc.size() == g.rows());
      /* no two rows are the same triangle */
      util::Vector<std::array<int32_t, 3>> keys;
      for (int32_t r = 0; r < g.rows(); r++) {
        std::array<int32_t, 3> k = {g.row_blocks(r)[0], g.row_blocks(r)[1], g.row_blocks(r)[2]};
        std::sort(k.begin(), k.end());
        keys.append(k);
      }
      std::sort(keys.data(), keys.data() + keys.size());
      for (int i = 1; i < keys.size(); i++) {
        UT_CHECK(keys[i] != keys[i - 1]);
      }
      /* every judge triangle has a row */
      for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
        std::array<int32_t, 3> k;
        for (int j = 0; j < 3; j++) {
          k[j] = int32_t(cs.judge.verts[int(t)][j] - v.uv_begin);
        }
        std::sort(k.begin(), k.end());
        UT_CHECK(std::binary_search(keys.data(), keys.data() + keys.size(), k));
      }
      tf_rows += added;
      charts++;
    }
    UT_CHECK(b.keep.flips.cloned > 0);
  }
  printf("guard rows: F3 points 0-2, %u charts, %u T(f) rows beside the operator's\n", charts, tf_rows);
  UT_CHECK(tf_rows > 0);
}

/* ---- max_step against the exact root ---- */

struct Quad {
  BigInt a, b, c; /* det(x + t dx) = a t^2 + b t + c, times 2^(2k) */
};

int unit_exp(double v)
{
  return v == 0.0 ? 100000 : BigInt::unit_exponent(v);
}

/* p(T 2^-m) * 2^(2m) = a T^2 + b T 2^m + c 2^(2m) */
int sign_at(const Quad &q, double t)
{
  if (t == 0.0) {
    return q.c.sign();
  }
  const int m = std::max(0, -BigInt::unit_exponent(t));
  const BigInt T = BigInt::from_double_scaled(t, m);
  const BigInt v = q.a * T * T + (q.b * T).shl(m) + q.c.shl(2 * m);
  return v.sign();
}

/* a root of p in (0, t], p(0) > 0 */
bool root_in(const Quad &q, double t)
{
  if (sign_at(q, t) <= 0) {
    return true;
  }
  /* p(t) > 0: two roots (or a double one) in (0, t) need a > 0, b < 0,
   * b^2 >= 4ac and the vertex -b / 2a below t */
  if (q.a.sign() <= 0 || q.b.sign() >= 0) {
    return false;
  }
  const BigInt disc = q.b * q.b - (q.a * q.c).shl(2);
  if (disc.sign() < 0) {
    return false;
  }
  const int m = std::max(0, -BigInt::unit_exponent(t));
  const BigInt T = BigInt::from_double_scaled(t, m);
  return ((-q.b).shl(m) - (q.a * T).shl(1)).sign() < 0;
}

bool any_positive_root(const Quad &q)
{
  const int sa = q.a.sign(), sb = q.b.sign();
  if (sa < 0) {
    return true;
  }
  if (sa == 0) {
    return sb < 0;
  }
  if (sb >= 0) {
    return false;
  }
  return (q.b * q.b - (q.a * q.c).shl(2)).sign() >= 0;
}

void test_max_step_exact(const util::Vector<uvcases::CaseRun> &runs)
{
  const struct {
    const char *id;
    uint32_t point;
  } cases[] = {{"G1", 3}, {"G3", 2}, {"G4", 2}, {"F3", 2}, {"F5", 3}, {"N3", 0}, {"D1", 0}};
  SplitMix64 rng(51);
  uint64_t rows = 0, limited = 0, unlimited = 0, unsafe = 0, inf_wrong = 0, by_class[uv::kTriClassCount] = {};
  double worst[uv::kTriClassCount] = {};
  for (const auto &k : cases) {
    Built b;
    if (!build(runs, k.id, k.point, b)) {
      UT_CHECK(false);
      continue;
    }
    const uv::ChartSet &cs = b.keep.cs;
    for (uint32_t c = 0; c < cs.chart_count(); c++) {
      util::Vector<double> x, dx;
      chart_x(b, c, x);
      if (!chart_finite(x)) {
        continue;
      }
      uv::FlipGuard2d g;
      util::Vector<uv::TriClass> gc;
      uv::add_guard_rows(cs, c, std::span<const uv::TriClass>(b.op_cls.data(), b.op_cls.size()),
                         std::span<const uv::TriClass>(b.judge_cls.data(), b.judge_cls.size()), g, gc);
      dx.resize(x.size());
      for (int trial = 0; trial < 4; trial++) {
        const double mag = std::ldexp(1.0, int(rng.below(9)) - 4);
        for (double &d : dx) {
          d = (rng.unit() * 2.0 - 1.0) * mag;
        }
        for (int32_t r = 0; r < g.rows(); r++) {
          if (!(g.det(r, x.data()) > g.margin(r))) {
            continue;
          }
          const solve::StepLimit lim = g.max_step(util::IndexRange(r, 1), x.data(), dx.data());
          UT_CHECK(lim.invalid == 0);
          rows++;
          /* the exact quadratic, at a common power-of-two scale */
          const int32_t *bl = g.row_blocks(r);
          double xs[6], ds[6];
          for (int j = 0; j < 3; j++) {
            xs[j * 2] = x[bl[j] * 2];
            xs[j * 2 + 1] = x[bl[j] * 2 + 1];
            ds[j * 2] = dx[bl[j] * 2];
            ds[j * 2 + 1] = dx[bl[j] * 2 + 1];
          }
          const double margin = g.margin(r);
          int ks = (-std::min(unit_exp(margin), 0) + 1) / 2;
          for (int j = 0; j < 6; j++) {
            ks = std::max(ks, -std::min(unit_exp(xs[j]), 0));
            ks = std::max(ks, -std::min(unit_exp(ds[j]), 0));
          }
          BigInt X[6], D[6];
          for (int j = 0; j < 6; j++) {
            X[j] = BigInt::from_double_scaled(xs[j], ks);
            D[j] = BigInt::from_double_scaled(ds[j], ks);
          }
          const BigInt e1x = X[2] - X[0], e1y = X[3] - X[1], e2x = X[4] - X[0], e2y = X[5] - X[1];
          const BigInt f1x = D[2] - D[0], f1y = D[3] - D[1], f2x = D[4] - D[0], f2y = D[5] - D[1];
          Quad q;
          q.c = (e1x * e2y - e1y * e2x) - BigInt::from_double_scaled(margin, 2 * ks);
          q.b = (e1x * f2y - e1y * f2x) + (f1x * e2y - f1y * e2x);
          q.a = f1x * f2y - f1y * f2x;
          if (q.c.sign() <= 0) {
            continue; /* valid in double, not exactly */
          }
          const double t = lim.t;
          if (!std::isfinite(t)) {
            unlimited++;
            if (any_positive_root(q)) {
              inf_wrong++;
            }
            continue;
          }
          limited++;
          /* safety: no root before the line search's first trial */
          if (root_in(q, 0.8 * t)) {
            unsafe++;
            continue;
          }
          /* accuracy: bisect the exact smallest root */
          double lo = 0.8 * t, hi = t;
          while (!root_in(q, hi) && std::isfinite(hi)) {
            hi *= 2.0;
          }
          for (int it = 0; it < 80 && hi > lo; it++) {
            const double mid = 0.5 * (lo + hi);
            if (mid <= lo || mid >= hi) {
              break;
            }
            (root_in(q, mid) ? hi : lo) = mid;
          }
          const double e = std::fabs(t - hi) / hi;
          const int cl = int(gc[r]);
          worst[cl] = std::max(worst[cl], e);
          by_class[cl]++;
        }
      }
    }
  }
  printf("max_step vs the exact root: %llu rows, %llu limited, %llu unlimited; unsafe %llu, wrong infinity %llu\n",
         (unsigned long long)rows, (unsigned long long)limited, (unsigned long long)unlimited,
         (unsigned long long)unsafe, (unsigned long long)inf_wrong);
  for (int cl = 0; cl < uv::kTriClassCount; cl++) {
    printf("  %-15s %8llu rows, worst relative error %.2e\n", uv::tri_class_name(uv::TriClass(cl)),
           (unsigned long long)by_class[cl], worst[cl]);
  }
  UT_CHECK(limited > 1000);
  UT_CHECK(unsafe == 0);
  UT_CHECK(inf_wrong == 0);
  UT_CHECK(worst[int(uv::TriClass::Good)] <= 0x1p-30);
}

/* ---- a guarded line search never flips a triangle ---- */

/* No energy; records every evaluated point that makes one of its rows
 * (valid at the start) invalid. */
class WitnessKind final : public solve::HessianKind<WitnessKind, 3, 2> {
public:
  static constexpr bool kConstantHessian = true;
  const char *name() const override
  {
    return "witness";
  }
  void add(const int32_t *blocks)
  {
    append_row(blocks, 1.0);
    hit_.append(0);
  }
  double row_energy(int32_t row, const double *xs) const
  {
    const double det = (xs[2] - xs[0]) * (xs[5] - xs[1]) - (xs[3] - xs[1]) * (xs[4] - xs[0]);
    if (!(det > 0.0)) {
      hit_[row] = 1;
    }
    return 0.0;
  }
  double row_gradient(int32_t row, const double *xs, double *g) const
  {
    for (int i = 0; i < 6; i++) {
      g[i] = 0.0;
    }
    return row_energy(row, xs);
  }
  void row_hessian(int32_t, const double *, bool, double *h) const
  {
    for (int i = 0; i < 36; i++) {
      h[i] = 0.0;
    }
  }
  bool hit(int i) const
  {
    return hit_[i] != 0;
  }
  uint32_t hits() const
  {
    uint32_t n = 0;
    for (const uint8_t h : hit_) {
      n += h;
    }
    return n;
  }

private:
  mutable util::Vector<uint8_t> hit_;
};

struct LsTally {
  uint32_t solves = 0, witness_hits = 0, final_flips = 0, iterations = 0, capped = 0;
};

enum class GuardMode { Margin, NoMargin, None };

void guarded_solve(const Built &b, uint32_t c, const util::Vector<double> &x0, uv::IsoEnergy energy,
                   solve::StrategyKind strategy, GuardMode mode, uint64_t seed, LsTally &t)
{
  const uv::ChartSet &cs = b.keep.cs;
  const uv::ChartView v = cs.chart(c);
  const int32_t n = int32_t(v.uv_count());
  const std::span<const uv::TriClass> ops(b.op_cls.data(), b.op_cls.size());
  uv::FlipGuard2d g;
  util::Vector<uv::TriClass> gc;
  uv::add_guard_rows(cs, c, ops, std::span<const uv::TriClass>(b.judge_cls.data(), b.judge_cls.size()), g, gc);
  util::Vector<uint8_t> mask;
  uv::count_invalid(g, std::span<const uv::TriClass>(gc.data(), gc.size()), x0.data(), &mask);
  g.cap_margins(x0.data());
  uv::IsoKind ik(energy);
  uv::EdgeSpringKind sk;
  util::Vector<uint8_t> skip;
  for (uint32_t i = 0; i < v.op_end - v.op_begin; i++) {
    skip.append(mask[int(i)]);
  }
  uv::add_chart_terms(cs, c, ops, uv::default_policy(uv::RecipeKind::Nonlinear), ik, sk,
                      std::span<const uint8_t>(skip.data(), skip.size()));
  /* soft pins pulling every vertex toward a scrambled copy of the layout:
   * the energy wants triangles reversed */
  SplitMix64 rng(seed);
  uv::NlSoftPinKind pk;
  for (int32_t i = 0; i < n; i++) {
    const int32_t j = int32_t(rng.below(uint64_t(n)));
    pk.add(i, double2(x0[j * 2] * 1.5, -x0[j * 2 + 1]), 4.0);
  }
  WitnessKind wk;
  for (int32_t r = 0; r < g.rows(); r++) {
    if (!mask[r]) {
      wk.add(g.row_blocks(r));
    }
  }
  solve::Problem problem(n, 2);
  problem.add_kind(&ik);
  if (sk.rows()) {
    problem.add_kind(&sk);
  }
  problem.add_kind(&pk);
  problem.add_kind(&wk);
  solve::FlipGuard2d lg;
  for (int32_t r = 0; r < g.rows(); r++) {
    lg.add(g.row_blocks(r)[0], g.row_blocks(r)[1], g.row_blocks(r)[2]);
  }
  if (mode == GuardMode::Margin) {
    problem.add_kind(&g);
  }
  else if (mode == GuardMode::NoMargin) {
    problem.add_kind(&lg);
  }
  solve::Solver solver;
  UT_CHECK(solver.prepare(problem) == solve::ProblemError::None);
  const solve::StrategySpec spec{strategy, {strategy == solve::StrategyKind::Newton ? 30 : 200, 800}};
  uv::UvLinearSolver linear(uv::LinearOptions(), 0x1p-40);
  const solve::SolveOptions so = uv::nl_solve_options(std::span<const solve::StrategySpec>(&spec, 1), linear, 0.0);
  util::Vector<double> x = x0;
  const solve::SolveReport r = solver.solve(util::span<double>(x.data(), size_t(x.size())), so);
  t.solves++;
  t.witness_hits += wk.hits();
  t.final_flips += uv::count_new_flips(g, std::span<const uv::TriClass>(gc.data(), gc.size()),
                                       std::span<const uint8_t>(mask.data(), mask.size()), x.data());
  t.iterations += uint32_t(r.iterations);
  for (const solve::StrategyReport &s : r.strategies) {
    t.capped += uint32_t(s.steps_capped);
  }
}

void test_line_search(const util::Vector<uvcases::CaseRun> &runs)
{
  const struct {
    const char *id;
    uint32_t point;
  } cases[] = {{"S1", 0}, {"D1", 0}, {"D4", 1}, {"G6", 0}, {"F5", 2}};
  LsTally on[2], off[2], zero[2]; /* by energy: ARAP, SD */
  uint64_t seed = 61;
  for (const auto &k : cases) {
    Built b;
    if (!build(runs, k.id, k.point, b)) {
      UT_CHECK(false);
      continue;
    }
    const uv::ChartSet &cs = b.keep.cs;
    for (uint32_t c = 0; c < cs.chart_count() && c < 4; c++) {
      /* Tutte's layout: a valid start */
      util::Vector<double2> tw;
      uv::ChartReport rep;
      const char *reason = nullptr;
      if (!uv::tutte_chart(cs, c, std::span<const uv::TriClass>(b.op_cls.data(), b.op_cls.size()), {}, tw, rep,
                           reason))
      {
        continue;
      }
      const double up = std::ldexp(1.0, cs.info[int(c)].scale_log2);
      util::Vector<double> x0;
      x0.resize(tw.size() * 2);
      for (int i = 0; i < tw.size(); i++) {
        x0[i * 2] = tw[i][0] * up;
        x0[i * 2 + 1] = tw[i][1] * up;
      }
      for (const uv::IsoEnergy e : {uv::IsoEnergy::Arap, uv::IsoEnergy::SymmetricDirichlet}) {
        for (const solve::StrategyKind s :
             {solve::StrategyKind::Newton, solve::StrategyKind::Lbfgs, solve::StrategyKind::GradientDescent})
        {
          seed++;
          guarded_solve(b, c, x0, e, s, GuardMode::Margin, seed, on[int(e)]);
          guarded_solve(b, c, x0, e, s, GuardMode::None, seed, off[int(e)]);
          guarded_solve(b, c, x0, e, s, GuardMode::NoMargin, seed, zero[int(e)]);
        }
      }
    }
  }
  for (int e = 0; e < 2; e++) {
    printf("line search, %s: guarded %u solves, %u iterations, %u first steps capped, %u witness hits, %u flips; "
           "unguarded %u witness hits, %u flips; margin 0 %u witness hits, %u flips\n",
           uv::iso_energy_name(uv::IsoEnergy(e)), on[e].solves, on[e].iterations, on[e].capped, on[e].witness_hits,
           on[e].final_flips, off[e].witness_hits, off[e].final_flips, zero[e].witness_hits, zero[e].final_flips);
    UT_CHECK(on[e].solves > 0);
    UT_CHECK(on[e].witness_hits == 0);
    UT_CHECK(on[e].final_flips == 0);
    UT_CHECK(on[e].capped > 0);
  }
  /* the test has teeth: without the guard, ARAP's energy (no barrier) flips */
  UT_CHECK(off[int(uv::IsoEnergy::Arap)].witness_hits > 0);
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  for (int i = 1; i < argc; i++) {
    verbose |= std::string_view(argv[i]) == "-v";
  }
  test_svd();
  test_iso_kind(uv::IsoEnergy::SymmetricDirichlet, 1.0);
  test_iso_kind(uv::IsoEnergy::Arap, 1.0);
  test_iso_kind(uv::IsoEnergy::Arap, 0.125);
  test_arap_local();
  test_springs();
  const util::Vector<uvcases::CaseRun> runs = uvcases::enumerate(uvcases::Sweep::Default);
  test_guard_rows(runs);
  test_max_step_exact(runs);
  test_line_search(runs);
  return ut_test_end();
}
