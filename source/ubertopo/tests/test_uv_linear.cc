/* The UV stages' linear solver (uv/param/linear.h; W9b step 6, plan
 * 2026-12-06-uv-w9b-step6 §4):
 *  - the scalar mode on S ⊗ I₂: used, and its solution agrees with litestl's
 *    Ldlt on the whole matrix; the fallbacks (a nonzero coupling, a vv value
 *    off its uu value by one ulp, an unpaired pattern, odd n), and switching
 *    between the modes on refactorization; a factorization with another
 *    pattern than the analyzed one is refused (InvalidInput);
 *  - statuses through either mode and either factorization; several
 *    right-hand sides bit-identical to one at a time; the preconditioner; the
 *    stats;
 *  - the oracle: every stage on a few cases with Factorization::Ldlt and
 *    Supernodal, the same acceptance and UVs within a tolerance;
 *  - ARAP's local/global stage runs in the scalar mode on those cases;
 *  - LSCM's and ARAP's UVs on Z1's sphere at 10^4 triangles (where ARAP
 *    iterates) are bit-identical at max_threads 1 and the pool's default,
 *    under Ordering::Auto and with nested dissection forced.
 * Usage: test_uv_linear [-v] (-v prints the oracle's differences). */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "litestl/solve/ldlt.h"
#include "support/splitmix64.h"
#include "support/uv_expect_eval.h"
#include "ubertopo/uv/param/abf.h"
#include "ubertopo/uv/param/arap.h"
#include "ubertopo/uv/param/linear.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/tutte.h"
#include "ubertopo/uv/param/tutte_sd.h"
#include "ut_test.h"

using namespace ubertopo;
namespace util = litestl::util;
namespace solve = litestl::solve;
namespace uvcases = test::uvcases;
namespace ue = test::uvexpect;
using litestl::test::SplitMix64;
using uv::Factorization;
using uv::LinearOptions;
using uv::UvLinearSolver;

namespace {

bool g_verbose = false;

struct Csr {
  int32_t n = 0;
  util::Vector<int32_t> row_ptr, cols;
  util::Vector<double> vals;

  solve::CsrView view() const
  {
    solve::CsrView v;
    v.n = n;
    v.row_ptr = row_ptr.data();
    v.cols = cols.data();
    v.vals = vals.data();
    v.storage = solve::Storage::Upper;
    return v;
  }
  /* the position of (i, j), j >= i, or -1 */
  int32_t at(int32_t i, int32_t j) const
  {
    for (int32_t p = row_ptr[i]; p < row_ptr[i + 1]; p++) {
      if (cols[p] == j) {
        return p;
      }
    }
    return -1;
  }
};

/* S: a g x g grid's Laplacian with random positive weights, plus a random
 * positive diagonal (upper triangle) */
Csr grid_spd(int32_t g, uint64_t seed)
{
  SplitMix64 rng(seed);
  const int32_t m = g * g;
  util::Vector<double> diag;
  diag.resize(m);
  for (int32_t i = 0; i < m; i++) {
    diag[i] = 0.1 + rng.unit();
  }
  Csr s;
  s.n = m;
  s.row_ptr.append(0);
  util::Vector<std::pair<int32_t, double>> right, down;
  right.resize(m);
  down.resize(m);
  for (int32_t i = 0; i < m; i++) {
    const int32_t x = i % g, y = i / g;
    right[i] = {-1, 0.0};
    down[i] = {-1, 0.0};
    if (x + 1 < g) {
      const double w = 0.5 + rng.unit();
      right[i] = {i + 1, -w};
      diag[i] += w;
      diag[i + 1] += w;
    }
    if (y + 1 < g) {
      const double w = 0.5 + rng.unit();
      down[i] = {i + g, -w};
      diag[i] += w;
      diag[i + g] += w;
    }
  }
  for (int32_t i = 0; i < m; i++) {
    s.cols.append(i);
    s.vals.append(diag[i]);
    if (right[i].first >= 0) {
      s.cols.append(right[i].first);
      s.vals.append(right[i].second);
    }
    if (down[i].first >= 0) {
      s.cols.append(down[i].first);
      s.vals.append(down[i].second);
    }
    s.row_ptr.append(s.cols.size());
  }
  return s;
}

/* A = S ⊗ I₂ with full 2 x 2 blocks, u and v interleaved, the couplings
 * stored as zeros (the solver core's pattern) */
Csr kron2(const Csr &s)
{
  Csr a;
  a.n = 2 * s.n;
  a.row_ptr.append(0);
  for (int32_t i = 0; i < s.n; i++) {
    for (int c = 0; c < 2; c++) {
      for (int32_t p = s.row_ptr[i]; p < s.row_ptr[i + 1]; p++) {
        const int32_t j = s.cols[p];
        for (int d = 0; d < 2; d++) {
          const int32_t col = 2 * j + d;
          if (col < 2 * i + c) {
            continue;
          }
          a.cols.append(col);
          a.vals.append(c == d ? s.vals[p] : 0.0);
        }
      }
      a.row_ptr.append(a.cols.size());
    }
  }
  return a;
}

util::Vector<double> random_vector(int32_t n, uint64_t seed)
{
  SplitMix64 rng(seed);
  util::Vector<double> b;
  b.resize(n);
  for (int32_t i = 0; i < n; i++) {
    b[i] = rng.unit() * 2.0 - 1.0;
  }
  return b;
}

/* x from litestl's Ldlt on the whole matrix */
util::Vector<double> reference(const Csr &a, const util::Vector<double> &b)
{
  solve::Ldlt l;
  util::Vector<double> x;
  x.resize(a.n);
  UT_CHECK(l.compute(a.view()) == solve::Status::Ok);
  UT_CHECK(l.solve({b.data(), size_t(b.size())}, {x.data(), size_t(x.size())}) == solve::Status::Ok);
  return x;
}

double rel_diff(const util::Vector<double> &x, const util::Vector<double> &r)
{
  double d = 0.0, m = 0.0;
  for (int i = 0; i < x.size(); i++) {
    d = std::max(d, std::fabs(x[i] - r[i]));
    m = std::max(m, std::fabs(r[i]));
  }
  return m > 0.0 ? d / m : d;
}

util::Vector<double> solve_with(UvLinearSolver &s, const util::Vector<double> &b)
{
  util::Vector<double> x;
  x.resize(b.size());
  UT_CHECK(s.solve({b.data(), size_t(b.size())}, {x.data(), size_t(x.size())}) == solve::Status::Ok);
  return x;
}

LinearOptions options(Factorization k)
{
  LinearOptions o;
  o.kind = k;
  return o;
}

void test_scalar_mode(Factorization k)
{
  const Csr s = grid_spd(12, 7);
  const Csr a = kron2(s);
  const util::Vector<double> b = random_vector(a.n, 11);
  const util::Vector<double> r = reference(a, b);

  /* used, and right */
  {
    UvLinearSolver lin(options(k), 0x1p-40, true);
    UT_CHECK(lin.compute(a.view()) == solve::Status::Ok);
    UT_CHECK(lin.scalar());
    UT_CHECK(lin.stats().scalar == 1 && lin.stats().scalar_fallbacks == 0);
    UT_CHECK(lin.stats().n == s.n);
    UT_CHECK(rel_diff(solve_with(lin, b), r) < 0x1p-40);
  }
  /* off: the whole matrix, the same answer */
  {
    UvLinearSolver lin(options(k), 0x1p-40, false);
    UT_CHECK(lin.compute(a.view()) == solve::Status::Ok);
    UT_CHECK(!lin.scalar() && lin.stats().n == a.n);
    UT_CHECK(rel_diff(solve_with(lin, b), r) < 0x1p-40);
  }
  /* a nonzero coupling, and a vv value one ulp off: the whole matrix */
  for (int variant = 0; variant < 2; variant++) {
    Csr c = a;
    if (variant == 0) {
      c.vals[c.at(10, 13)] = 1e-3;
    }
    else {
      const int32_t p = c.at(21, 21);
      c.vals[p] = std::nextafter(c.vals[p], 1e300);
    }
    const util::Vector<double> rc = reference(c, b);
    UvLinearSolver lin(options(k), 0x1p-40, true);
    UT_CHECK(lin.compute(c.view()) == solve::Status::Ok);
    UT_CHECK(!lin.scalar());
    UT_CHECK(lin.stats().scalar == 0 && lin.stats().scalar_fallbacks == 1);
    UT_CHECK(rel_diff(solve_with(lin, b), rc) < 0x1p-40);
  }
  /* switching on refactorization: scalar, whole, scalar again */
  {
    Csr c = a;
    c.vals[c.at(4, 7)] = 1e-3;
    const util::Vector<double> rc = reference(c, b);
    UvLinearSolver lin(options(k), 0x1p-40, true);
    UT_CHECK(lin.analyze(a.view()) == solve::Status::Ok);
    UT_CHECK(lin.factorize(a.view(), 0.0) == solve::Status::Ok && lin.scalar());
    UT_CHECK(rel_diff(solve_with(lin, b), r) < 0x1p-40);
    UT_CHECK(lin.factorize(c.view(), 0.0) == solve::Status::Ok && !lin.scalar());
    UT_CHECK(rel_diff(solve_with(lin, b), rc) < 0x1p-40);
    UT_CHECK(lin.factorize(a.view(), 0.0) == solve::Status::Ok && lin.scalar());
    UT_CHECK(rel_diff(solve_with(lin, b), r) < 0x1p-40);
    UT_CHECK(lin.stats().analyses == 3 && lin.stats().scalar == 2 && lin.stats().scalar_fallbacks == 1);
  }
  /* an unpaired pattern (a uu entry missing where its vv is stored): the
   * whole matrix, not counted as a fallback */
  {
    Csr c;
    c.n = a.n;
    c.row_ptr.append(0);
    const int32_t drop = a.at(0, 2);
    for (int32_t i = 0; i < a.n; i++) {
      for (int32_t p = a.row_ptr[i]; p < a.row_ptr[i + 1]; p++) {
        if (p != drop) {
          c.cols.append(a.cols[p]);
          c.vals.append(a.vals[p]);
        }
      }
      c.row_ptr.append(c.cols.size());
    }
    UvLinearSolver lin(options(k), 0x1p-40, true);
    UT_CHECK(lin.compute(c.view()) == solve::Status::Ok);
    UT_CHECK(!lin.scalar() && lin.stats().scalar_fallbacks == 0);
    UT_CHECK(rel_diff(solve_with(lin, b), reference(c, b)) < 0x1p-40);
  }
  /* factorize with the same n and another pattern than analyze saw: refused
   * (the scalar mode reads the values at the analyzed positions), not
   * counted as a fallback; the analyzed pattern still factors afterwards */
  for (int variant = 0; variant < 2; variant++) {
    Csr c;
    c.n = a.n;
    c.row_ptr.append(0);
    const int32_t drop = a.at(0, 2), moved = a.at(0, 3);
    for (int32_t i = 0; i < a.n; i++) {
      for (int32_t p = a.row_ptr[i]; p < a.row_ptr[i + 1]; p++) {
        if (variant == 0 && p == drop) {
          continue; /* one entry fewer */
        }
        /* or as many entries, one in another column (row 0 stays sorted) */
        c.cols.append(variant == 1 && p == moved ? 4 : a.cols[p]);
        c.vals.append(a.vals[p]);
      }
      c.row_ptr.append(c.cols.size());
    }
    UvLinearSolver lin(options(k), 0x1p-40, true);
    UT_CHECK(lin.analyze(a.view()) == solve::Status::Ok);
    UT_CHECK(lin.factorize(c.view(), 0.0) == solve::Status::InvalidInput);
    UT_CHECK(!lin.scalar() && lin.stats().factorizations == 0 && lin.stats().scalar_fallbacks == 0);
    UT_CHECK(lin.factorize(a.view(), 0.0) == solve::Status::Ok && lin.scalar());
    UT_CHECK(rel_diff(solve_with(lin, b), r) < 0x1p-40);
  }
  /* odd n */
  {
    const Csr o = grid_spd(5, 3);
    const util::Vector<double> bo = random_vector(o.n, 5);
    UvLinearSolver lin(options(k), 0x1p-40, true);
    UT_CHECK(lin.compute(o.view()) == solve::Status::Ok);
    UT_CHECK(!lin.scalar());
    UT_CHECK(rel_diff(solve_with(lin, bo), reference(o, bo)) < 0x1p-40);
  }
  /* several right-hand sides: the same bits as one at a time */
  {
    UvLinearSolver lin(options(k), 0x1p-40, true);
    UT_CHECK(lin.compute(a.view()) == solve::Status::Ok);
    const util::Vector<double> b2 = random_vector(a.n, 12);
    util::Vector<double> both;
    for (const double v : b) {
      both.append(v);
    }
    for (const double v : b2) {
      both.append(v);
    }
    util::Vector<double> x;
    x.resize(both.size());
    UT_CHECK(lin.solve({both.data(), size_t(both.size())}, {x.data(), size_t(x.size())}, 2) == solve::Status::Ok);
    const util::Vector<double> x1 = solve_with(lin, b), x2 = solve_with(lin, b2);
    UT_CHECK(memcmp(x.data(), x1.data(), sizeof(double) * size_t(a.n)) == 0);
    UT_CHECK(memcmp(x.data() + a.n, x2.data(), sizeof(double) * size_t(a.n)) == 0);
    /* the preconditioner applies the same solve */
    const uv::UvPreconditioner pre(lin);
    util::Vector<double> z;
    z.resize(a.n);
    UT_CHECK(pre.apply({b.data(), size_t(b.size())}, {z.data(), size_t(z.size())}) == solve::Status::Ok);
    UT_CHECK(memcmp(z.data(), x1.data(), sizeof(double) * size_t(a.n)) == 0);
  }
  /* statuses through either mode: a zero row, and a negative definite S */
  for (int scalar = 0; scalar < 2; scalar++) {
    Csr z = a;
    for (int c = 0; c < 2; c++) {
      for (int32_t p = z.row_ptr[c]; p < z.row_ptr[c + 1]; p++) {
        z.vals[p] = 0.0;
      }
    }
    for (int32_t i = 0; i < z.n; i++) {
      for (int32_t p = z.row_ptr[i]; p < z.row_ptr[i + 1]; p++) {
        if (z.cols[p] < 2) {
          z.vals[p] = 0.0;
        }
      }
    }
    UvLinearSolver lz(options(k), 0x1p-40, scalar != 0);
    UT_CHECK(lz.compute(z.view()) == solve::Status::Singular);
    UT_CHECK(lz.scalar() == false); /* no factorization to solve with */
    Csr neg = a;
    for (double &v : neg.vals) {
      v = -v;
    }
    UvLinearSolver ln(options(k), 0x1p-40, scalar != 0);
    UT_CHECK(ln.compute(neg.view()) == solve::Status::Indefinite);
    util::Vector<double> x;
    x.resize(a.n);
    x[0] = 1.0;
    UT_CHECK(ln.solve({b.data(), size_t(b.size())}, {x.data(), size_t(x.size())}) != solve::Status::Ok);
  }
  /* the stats reach LinearOptions::stats when the solver goes */
  {
    uv::LinearStats st;
    LinearOptions o = options(k);
    o.stats = &st;
    {
      UvLinearSolver lin(o, 0x1p-40, true);
      UT_CHECK(lin.compute(a.view()) == solve::Status::Ok);
      solve_with(lin, b);
    }
    UT_CHECK(st.analyses == 1 && st.factorizations == 1 && st.solves == 1 && st.scalar == 1);
    UT_CHECK(st.n == s.n && st.nnz_a == s.row_ptr[s.n] && st.nnz_l > 0);
  }
}

/* ---- the stages ---- */

void set_linear(LinearOptions &o, Factorization k, int32_t threads, solve::Ordering ord, uv::LinearStats *st)
{
  o.kind = k;
  o.max_threads = threads;
  o.ordering = ord;
  o.stats = st;
}

/* every stage's options, nested ones included */
struct Stages {
  uv::LscmMethod lscm;
  uv::TutteMethod tutte;
  uv::AbfMethod abf;
  uv::ArapMethod arap;
  uv::TutteSdMethod sd;
  uv::LinearStats arap_stats;

  Stages(Factorization k, int32_t threads, solve::Ordering ord = solve::Ordering::Auto)
  {
    set_linear(lscm.opt.linear, k, threads, ord, nullptr);
    set_linear(tutte.opt.linear, k, threads, ord, nullptr);
    set_linear(abf.opt.linear, k, threads, ord, nullptr);
    set_linear(abf.opt.recon.linear, k, threads, ord, nullptr);
    set_linear(arap.opt.linear, k, threads, ord, &arap_stats);
    set_linear(arap.opt.newton_linear, k, threads, ord, nullptr);
    set_linear(arap.opt.lscm.linear, k, threads, ord, nullptr);
    set_linear(arap.opt.tutte.linear, k, threads, ord, nullptr);
    set_linear(sd.opt.linear, k, threads, ord, nullptr);
    set_linear(sd.opt.lscm.linear, k, threads, ord, nullptr);
    set_linear(sd.opt.tutte.linear, k, threads, ord, nullptr);
  }
  const uv::Method *method(int i) const
  {
    const uv::Method *m[] = {&lscm, &tutte, &abf, &arap, &sd};
    return m[i];
  }
};
constexpr int kStages = 5;

struct Pick {
  const char *id;
  int32_t point; /* -1: every point of the default sweep */
};
/* planar, pinned, curved, a spike, near-degenerate triangles, a grid and a
 * sphere at 10^4 triangles */
const Pick kPicks[] = {{"S5", -1}, {"P3", -1}, {"D1", -1}, {"D4", -1}, {"G6", -1}, {"Z1", 1}, {"Z1", 5}};

bool picked(const uvcases::CaseRun &run)
{
  for (const Pick &p : kPicks) {
    if (std::string_view(p.id) == run.def->id && (p.point < 0 || uint32_t(p.point) == run.point)) {
      return true;
    }
  }
  return false;
}

/* The worst UV difference between two runs over the chart set's UV box
 * diagonal, and whether every chart has the same status and acceptance. */
struct Compare {
  double rel = 0.0;
  bool same_outcome = true;
};
Compare compare(const ue::CaseKeep &a, const ue::CaseKeep &b)
{
  Compare c;
  if (a.mo.uv.size() != b.mo.uv.size() || a.mo.chart.size() != b.mo.chart.size()) {
    c.same_outcome = false;
    return c;
  }
  double lo[2] = {1e300, 1e300}, hi[2] = {-1e300, -1e300}, d = 0.0;
  for (int i = 0; i < a.mo.uv.size(); i++) {
    for (int q = 0; q < 2; q++) {
      const double x = a.mo.uv[i][q], y = b.mo.uv[i][q];
      if (std::isfinite(x)) {
        lo[q] = std::min(lo[q], x);
        hi[q] = std::max(hi[q], x);
      }
      if (std::isfinite(x) != std::isfinite(y)) {
        c.same_outcome = false;
      }
      else if (std::isfinite(x)) {
        d = std::max(d, std::fabs(x - y));
      }
    }
  }
  const double diag = std::hypot(hi[0] - lo[0], hi[1] - lo[1]);
  c.rel = diag > 0.0 ? d / diag : d;
  for (int i = 0; i < a.mo.chart.size(); i++) {
    c.same_outcome = c.same_outcome && a.mo.chart[i].status == b.mo.chart[i].status;
  }
  for (int i = 0; i < a.mo.report.size() && i < b.mo.report.size(); i++) {
    c.same_outcome = c.same_outcome && a.mo.report[i].accept == b.mo.report[i].accept;
  }
  return c;
}

/* The oracle: Ldlt against the supernodal factor, every stage; and ARAP's
 * local/global stage in the scalar mode. The tolerances are relative to the
 * layout's size (plan §4):
 *  - LSCM: rounding in another elimination order, c κ ε with κ up to about
 *    10^7 on Z1 at 10^4 (measured 2.6e-9);
 *  - Tutte: GMRES stops at a residual of 2^-32, elsewhere under another
 *    preconditioner (measured 1.9e-8);
 *  - ABF++, ARAP and Tutte+SD stop at their convergence tests, and branch on
 *    rounding, so they are compared loosely; the same acceptance is what
 *    counts. Charts on an acceptance boundary (T4's pinch) aren't picked. */
void test_oracle()
{
  const double tol[kStages] = {0x1p-22, 0x1p-20, 0x1p-16, 0x1p-12, 0x1p-8};
  Stages sn(Factorization::Supernodal, 0), ld(Factorization::Ldlt, 0);
  double worst[kStages] = {};
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    if (!picked(run)) {
      continue;
    }
    for (int i = 0; i < kStages; i++) {
      ue::EvalResult ra, rb;
      ue::CaseKeep ka, kb;
      if (!ue::run_case(run, uvcases::Coord::Double, *sn.method(i), 0, ra, nullptr, &ka) ||
          !ue::run_case(run, uvcases::Coord::Double, *ld.method(i), 0, rb, nullptr, &kb))
      {
        continue;
      }
      const Compare c = compare(kb, ka);
      worst[i] = std::max(worst[i], c.rel);
      if (g_verbose || c.rel > tol[i] || !c.same_outcome) {
        printf("%s %s: worst UV difference %.3g of the layout, %s outcome\n", uvcases::label(run).c_str(),
               sn.method(i)->name(), c.rel, c.same_outcome ? "same" : "DIFFERENT");
      }
      UT_CHECK(c.same_outcome);
      UT_CHECK(c.rel <= tol[i]);
    }
  }
  for (int i = 0; i < kStages; i++) {
    printf("oracle %s: worst UV difference %.3g of the layout (tolerance %.3g)\n", sn.method(i)->name(), worst[i],
           tol[i]);
  }
  printf("ARAP local/global: %d scalar factorizations, %d fell back\n", sn.arap_stats.scalar,
         sn.arap_stats.scalar_fallbacks);
  UT_CHECK(sn.arap_stats.scalar > 0 && sn.arap_stats.scalar_fallbacks == 0);
  UT_CHECK(ld.arap_stats.scalar > 0 && ld.arap_stats.scalar_fallbacks == 0);
}

/* the same bits at one thread and at the pool's default, on Z1's sphere at
 * 10^4 triangles (on the grid ARAP converges at its exact start) */
void test_threads()
{
  for (const solve::Ordering ord : {solve::Ordering::Auto, solve::Ordering::NestedDissection}) {
    Stages one(Factorization::Supernodal, 1, ord), all(Factorization::Supernodal, 0, ord);
    for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
      if (std::string_view(run.def->id) != "Z1" || run.point != 5) {
        continue;
      }
      for (const int i : {0, 3}) {
        ue::EvalResult ra, rb;
        ue::CaseKeep ka, kb;
        UT_CHECK(ue::run_case(run, uvcases::Coord::Double, *one.method(i), 0, ra, nullptr, &ka));
        UT_CHECK(ue::run_case(run, uvcases::Coord::Double, *all.method(i), 0, rb, nullptr, &kb));
        UT_CHECK(ka.mo.uv.size() == kb.mo.uv.size() &&
                 memcmp(ka.mo.uv.data(), kb.mo.uv.data(), sizeof(ka.mo.uv[0]) * size_t(ka.mo.uv.size())) == 0);
      }
    }
    UT_CHECK(all.arap_stats.scalar > 0);
  }
}

} // namespace

/* the Newton stages take Auto's lower threshold; the single-factorization
 * stages keep litestl's */
void test_thresholds()
{
  namespace d = uv::defaults;
  UT_CHECK(uv::LscmOptions().linear.auto_nd_min_nnz == d::kAutoNdMinNnz);
  UT_CHECK(uv::TutteOptions().linear.auto_nd_min_nnz == d::kAutoNdMinNnz);
  UT_CHECK(uv::ArapOptions().linear.auto_nd_min_nnz == d::kAutoNdMinNnz);
  UT_CHECK(uv::ArapOptions().newton_linear.auto_nd_min_nnz == d::kAutoNdMinNnzNewton);
  UT_CHECK(uv::AbfOptions().linear.auto_nd_min_nnz == d::kAutoNdMinNnzNewton);
  UT_CHECK(uv::AbfOptions().recon.linear.auto_nd_min_nnz == d::kAutoNdMinNnz);
  UT_CHECK(uv::TutteSdOptions().linear.auto_nd_min_nnz == d::kAutoNdMinNnzNewton);
}

int main(int argc, char **argv)
{
  for (int i = 1; i < argc; i++) {
    g_verbose |= std::string_view(argv[i]) == "-v";
  }
  test_scalar_mode(Factorization::Supernodal);
  test_scalar_mode(Factorization::Ldlt);
  test_oracle();
  test_threads();
  test_thresholds();
  return ut_test_end();
}
