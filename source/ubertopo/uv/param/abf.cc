/* ABF++ (abf.h). */

#include "ubertopo/uv/param/abf.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

#include "litestl/math/detmath.h"
#include "litestl/solve/csr.h"
#include "litestl/solve/ldlt.h"
#include "litestl/solve/problem.h"
#include "litestl/solve/strategy.h"
#include "litestl/solve/terms.h"
#include "ubertopo/uv/param/accept.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace solve = litestl::solve;
namespace detmath = litestl::math::detmath;

namespace {

constexpr double kPi = 3.14159265358979311600;
/* The start keeps every angle at least this far inside (0, pi): a triangle
 * whose corners coincide or are collinear has true angles of exactly 0 or pi,
 * where log sin isn't finite. Only the start moves; the target stays. */
constexpr double kStartMargin = 0x1p-40;

/* One row per angle: r = alpha - beta, energy 1/2 w r^2 (abf.h). Its step
 * limit keeps the angle in (0, pi). */
class AbfAngleKind : public solve::ResidualKind<AbfAngleKind, 1, 1, 1> {
public:
  static constexpr bool kLinear = true;

  const char *name() const override
  {
    return "abf_angle";
  }
  void add(int32_t scalar, double beta, double w)
  {
    append_row(&scalar, w);
    beta_.append(beta);
  }
  void row_residual(int32_t row, const double *xs, double *r, double *J) const
  {
    r[0] = xs[0] - beta_[row];
    if (J) {
      J[0] = 1.0;
    }
  }
  double row_max_step(int32_t, const double *xs, const double *dxs, bool &invalid) const
  {
    const double a = xs[0], d = dxs[0];
    if (!(a > 0.0 && a < kPi)) {
      invalid = true;
      return std::numeric_limits<double>::infinity();
    }
    if (d < 0.0) {
      return a / -d;
    }
    if (d > 0.0) {
      return (kPi - a) / d;
    }
    return std::numeric_limits<double>::infinity();
  }

private:
  util::Vector<double> beta_;
};

/* The triangle, vertex-sum and wheel constraints, and ABF++'s step (abf.h).
 * Rows: one per triangle, then two per interior vertex (sum, wheel). */
class AbfConstraints final : public solve::ConstraintSet {
public:
  AbfConstraints(const ChartSet &cs, uint32_t c, const AbfOptions &opt) : opt_(opt), ldlt_(ldlt_options(opt))
  {
    const ChartView v = cs.chart(c);
    nt_ = int32_t(v.op_end - v.op_begin);
    const int32_t nv = int32_t(v.uv_count());
    tri_.resize(nt_);
    for (int32_t t = 0; t < nt_; t++) {
      const auto &tv = cs.op.verts[int(v.op_begin) + t];
      tri_[t] = {int32_t(tv[0] - v.uv_begin), int32_t(tv[1] - v.uv_begin), int32_t(tv[2] - v.uv_begin)};
    }
    find_interior(cs, c, nv);
    build_pattern();
  }

  const char *name() const override
  {
    return "abf";
  }
  int32_t count() const override
  {
    return nt_ + m2_;
  }
  int32_t interior() const
  {
    return m2_ / 2;
  }
  int32_t regularizations = 0;
  int32_t factorizations = 0;

  void violation(const double *x, double &l1, double &linf) const override
  {
    eval(x, false);
    l1 = 0.0;
    linf = 0.0;
    for (int32_t i = 0; i < nt_ + m2_; i++) {
      const double a = std::fabs(c_[i]);
      l1 += a;
      if (!(a <= linf)) {
        linf = a; /* NaN propagates */
      }
    }
  }

  solve::ConstraintStepResult step(const solve::ConstraintStepInput &in, util::span<double> p) override
  {
    solve::ConstraintStepResult res;
    const int32_t n = 3 * nt_;
    const solve::CsrView &h = in.hessian;
    if (h.n != n || int32_t(p.size()) != n) {
      res.status = solve::Status::InvalidInput;
      return res;
    }
    const double *g = in.gradient;
    eval(in.x, true);
    u_.resize(n);
    for (int32_t a = 0; a < n; a++) {
      const int32_t k = h.row_ptr[a];
      if (h.row_ptr[a + 1] == k || h.cols[k] != a || !(h.vals[k] > 0.0)) {
        res.status = solve::Status::InvalidInput;
        return res;
      }
      u_[a] = 1.0 / h.vals[k];
    }

    /* the reduced matrix and right-hand side, triangle by triangle */
    for (int32_t i = 0; i < int32_t(vals_.size()); i++) {
      vals_[i] = 0.0;
    }
    r2_.resize(m2_);
    for (int32_t i = 0; i < m2_; i++) {
      r2_[i] = c_[nt_ + i];
    }
    b1_.resize(nt_);
    for (int32_t t = 0; t < nt_; t++) {
      Local L;
      local(t, L);
      const double *ut = &u_[3 * t];
      const double hk[3] = {ut[0] * g[3 * t], ut[1] * g[3 * t + 1], ut[2] * g[3 * t + 2]};
      b1_[t] = c_[t] - ((hk[0] + hk[1]) + hk[2]);
      const double bs = b1_[t] / L.s;
      const std::array<int32_t, 6> &R = rows_[t];
      for (int r = 0; r < 6; r++) {
        if (R[r] < 0) {
          continue;
        }
        const double jh = (L.ck[0][r] * hk[0] + L.ck[1][r] * hk[1]) + L.ck[2][r] * hk[2];
        r2_[R[r]] -= jh + L.q[r] * bs;
      }
      if (m2_ == 0) {
        continue;
      }
      const int32_t *pos = &pos_[size_t(t) * 21];
      int e = 0;
      for (int a = 0; a < 6; a++) {
        for (int b = a; b < 6; b++, e++) {
          if (pos[e] < 0) {
            continue;
          }
          double m = 0.0;
          for (int k = 0; k < 3; k++) {
            const double cka = L.ck[k][a];
            if (cka == 0.0) {
              continue;
            }
            for (int l = 0; l < 3; l++) {
              m += cka * L.P[k][l] * L.ck[l][b];
            }
          }
          /* two local rows of one global row (a repeated vertex): (a, b) and
           * (b, a) both land on the diagonal */
          vals_[pos[e]] += (a != b && R[a] == R[b]) ? 2.0 * m : m;
        }
      }
    }

    /* lambda2: the reduced system, equilibrated, regularized if singular */
    lambda2_.resize(m2_);
    if (m2_ > 0) {
      const solve::Status s = solve_reduced(res);
      if (s != solve::Status::Ok) {
        res.status = s;
        return res;
      }
    }

    /* lambda1, the step and the stationarity */
    double lmax = 0.0, stat = 0.0;
    for (int32_t i = 0; i < m2_; i++) {
      lmax = std::fmax(lmax, std::fabs(lambda2_[i]));
    }
    for (int32_t t = 0; t < nt_; t++) {
      Local L;
      local(t, L);
      const std::array<int32_t, 6> &R = rows_[t];
      double ql = 0.0;
      double cl[3] = {0.0, 0.0, 0.0};
      for (int r = 0; r < 6; r++) {
        if (R[r] < 0) {
          continue;
        }
        const double l2 = lambda2_[R[r]];
        ql += L.q[r] * l2;
        for (int k = 0; k < 3; k++) {
          cl[k] += L.ck[k][r] * l2;
        }
      }
      const double l1 = (b1_[t] - ql) / L.s;
      lmax = std::fmax(lmax, std::fabs(l1));
      for (int k = 0; k < 3; k++) {
        const int32_t a = 3 * t + k;
        const double gl = g[a] + (l1 + cl[k]);
        p[a] = -u_[a] * gl;
        stat = std::fmax(stat, std::fabs(gl));
      }
    }
    res.multiplier_max = lmax;
    res.stationarity = stat;
    return res;
  }

private:
  /* One triangle's local quantities: its angles' columns of J2 over its six
   * local rows (2 j + 0: vertex j's sum, 2 j + 1: its wheel), u = 1 / Lambda,
   * s = sum u, P = U - u u^T / s, q = sum u_k c_k. */
  struct Local {
    double ck[3][6];
    double P[3][3];
    double q[6];
    double s;
  };

  static solve::LdltOptions ldlt_options(const AbfOptions &opt)
  {
    solve::LdltOptions o;
    o.pivot_rel = opt.pivot_rel;
    return o;
  }

  void local(int32_t t, Local &L) const
  {
    const double *ut = &u_[3 * t];
    for (int k = 0; k < 3; k++) {
      for (int r = 0; r < 6; r++) {
        L.ck[k][r] = 0.0;
      }
      const double ct = cot_[3 * t + k];
      L.ck[k][2 * k] = 1.0;
      L.ck[k][2 * ((k + 2) % 3) + 1] += ct;
      L.ck[k][2 * ((k + 1) % 3) + 1] -= ct;
    }
    L.s = (ut[0] + ut[1]) + ut[2];
    for (int k = 0; k < 3; k++) {
      for (int l = 0; l < 3; l++) {
        if (k == l) {
          /* u_k (s - u_k) / s, without the cancellation */
          L.P[k][k] = ut[k] * (ut[(k + 1) % 3] + ut[(k + 2) % 3]) / L.s;
        }
        else {
          L.P[k][l] = -(ut[k] * ut[l]) / L.s;
        }
      }
    }
    for (int r = 0; r < 6; r++) {
      L.q[r] = (ut[0] * L.ck[0][r] + ut[1] * L.ck[1][r]) + ut[2] * L.ck[2][r];
    }
  }

  /* C at x (and, with @p cot, each angle's cotangent) into c_, cot_. */
  void eval(const double *x, bool cot) const
  {
    const int32_t n = 3 * nt_;
    ls_.resize(n);
    cot_.resize(n);
    for (int32_t a = 0; a < n; a++) {
      if (!trig_[a]) {
        ls_[a] = 0.0;
        cot_[a] = 0.0;
        continue;
      }
      double s, co;
      detmath::sincos(x[a], &s, &co);
      ls_[a] = detmath::log(s);
      if (cot) {
        cot_[a] = co / s;
      }
    }
    c_.resize(nt_ + m2_);
    for (int32_t i = 0; i < m2_; i++) {
      c_[nt_ + i] = 0.0;
    }
    for (int32_t t = 0; t < nt_; t++) {
      const double *at = x + 3 * t;
      c_[t] = ((at[0] + at[1]) + at[2]) - kPi;
      const std::array<int32_t, 6> &R = rows_[t];
      for (int k = 0; k < 3; k++) {
        if (R[2 * k] < 0) {
          continue;
        }
        c_[nt_ + R[2 * k]] += at[k];
        c_[nt_ + R[2 * k + 1]] += ls_[3 * t + (k + 1) % 3] - ls_[3 * t + (k + 2) % 3];
      }
    }
    for (int32_t i = 0; i < m2_; i += 2) {
      c_[nt_ + i] -= 2.0 * kPi;
    }
  }

  /* Interior vertices: not on a boundary loop, and their triangles one
   * closed fan. Fills rows_ (each triangle's six local rows, -1 where the
   * vertex has no constraints) and trig_. */
  void find_interior(const ChartSet &cs, uint32_t c, int32_t nv)
  {
    const ChartView v = cs.chart(c);
    util::Vector<uint8_t> on_loop;
    on_loop.resize(nv);
    for (int32_t i = 0; i < nv; i++) {
      on_loop[i] = 0;
    }
    for (uint32_t l = cs.loop_range_off[int(c)]; l < cs.loop_range_off[int(c) + 1]; l++) {
      for (const uint32_t u : cs.loop(l)) {
        on_loop[int(u - v.uv_begin)] = 1;
      }
    }
    /* each vertex's triangles, as (next, prev) corner pairs */
    util::Vector<int32_t> off;
    off.resize(nv + 1);
    for (int32_t i = 0; i <= nv; i++) {
      off[i] = 0;
    }
    for (int32_t t = 0; t < nt_; t++) {
      for (int k = 0; k < 3; k++) {
        off[tri_[t][k] + 1]++;
      }
    }
    for (int32_t i = 0; i < nv; i++) {
      off[i + 1] += off[i];
    }
    util::Vector<std::array<int32_t, 2>> pairs;
    pairs.resize(off[nv]);
    util::Vector<int32_t> fill;
    fill.resize(nv);
    for (int32_t i = 0; i < nv; i++) {
      fill[i] = off[i];
    }
    for (int32_t t = 0; t < nt_; t++) {
      for (int k = 0; k < 3; k++) {
        pairs[fill[tri_[t][k]]++] = {tri_[t][(k + 1) % 3], tri_[t][(k + 2) % 3]};
      }
    }
    iv_.resize(nv);
    int32_t ni = 0;
    util::Vector<std::array<int32_t, 2>> fan;
    for (int32_t i = 0; i < nv; i++) {
      iv_[i] = -1;
      const int32_t n = off[i + 1] - off[i];
      if (on_loop[i] || n < 3) {
        continue;
      }
      fan.clear();
      for (int32_t j = off[i]; j < off[i + 1]; j++) {
        fan.append(pairs[j]);
      }
      std::sort(fan.begin(), fan.end());
      bool ok = true;
      for (int32_t j = 1; j < n && ok; j++) {
        ok = fan[j][0] != fan[j - 1][0];
      }
      /* walk next -> prev from the first pair: one cycle through all */
      int32_t at = 0, steps = 0;
      while (ok) {
        const int32_t want = fan[at][1];
        const std::array<int32_t, 2> *f0 = fan.data(), *f1 = fan.data() + n;
        const std::array<int32_t, 2> *it = std::lower_bound(f0, f1, std::array<int32_t, 2>{want, INT32_MIN});
        if (it == f1 || (*it)[0] != want) {
          ok = false;
          break;
        }
        at = int32_t(it - f0);
        steps++;
        if (at == 0 || steps > n) {
          break;
        }
      }
      if (ok && at == 0 && steps == n) {
        iv_[i] = ni++;
      }
    }
    m2_ = 2 * ni;
    rows_.resize(nt_);
    trig_.resize(3 * nt_);
    for (int32_t a = 0; a < 3 * nt_; a++) {
      trig_[a] = 0;
    }
    for (int32_t t = 0; t < nt_; t++) {
      for (int k = 0; k < 3; k++) {
        const int32_t w = iv_[tri_[t][k]];
        rows_[t][2 * k] = w < 0 ? -1 : 2 * w;
        rows_[t][2 * k + 1] = w < 0 ? -1 : 2 * w + 1;
        if (w >= 0) {
          trig_[3 * t + (k + 1) % 3] = 1;
          trig_[3 * t + (k + 2) % 3] = 1;
        }
      }
    }
  }

  /* The reduced matrix's pattern (Upper: 2 x 2 blocks between interior
   * vertices that share a triangle) and each triangle's 21 local upper
   * entries' positions in it (-1: a row without constraints). */
  void build_pattern()
  {
    pos_.resize(size_t(nt_) * 21);
    if (m2_ == 0) {
      for (int32_t i = 0; i < int32_t(pos_.size()); i++) {
        pos_[i] = -1;
      }
      return;
    }
    util::Vector<uint64_t> keys;
    for (int32_t t = 0; t < nt_; t++) {
      for (int j = 0; j < 3; j++) {
        for (int k = 0; k < 3; k++) {
          const int32_t a = iv_[tri_[t][j]], b = iv_[tri_[t][k]];
          if (a >= 0 && b >= 0 && a <= b) {
            keys.append((uint64_t(uint32_t(a)) << 32) | uint32_t(b));
          }
        }
      }
    }
    std::sort(keys.begin(), keys.end());
    const int32_t nk = int32_t(std::unique(keys.begin(), keys.end()) - keys.begin());
    row_ptr_.resize(m2_ + 1);
    cols_.clear();
    int32_t kk = 0;
    for (int32_t r = 0; r < m2_; r++) {
      row_ptr_[r] = int32_t(cols_.size());
      const int32_t a = r / 2;
      while (kk < nk && int32_t(keys[kk] >> 32) < a) {
        kk++;
      }
      for (int32_t j = kk; j < nk && int32_t(keys[j] >> 32) == a; j++) {
        const int32_t b = int32_t(uint32_t(keys[j]));
        for (int e = 0; e < 2; e++) {
          if (2 * b + e >= r) {
            cols_.append(2 * b + e);
          }
        }
      }
    }
    row_ptr_[m2_] = int32_t(cols_.size());
    vals_.resize(cols_.size());
    scaled_.resize(cols_.size());
    for (int32_t t = 0; t < nt_; t++) {
      const std::array<int32_t, 6> &R = rows_[t];
      int e = 0;
      for (int a = 0; a < 6; a++) {
        for (int b = a; b < 6; b++, e++) {
          int32_t &out = pos_[size_t(t) * 21 + e];
          out = -1;
          if (R[a] < 0 || R[b] < 0) {
            continue;
          }
          const int32_t r = std::min(R[a], R[b]), col = std::max(R[a], R[b]);
          const int32_t *b0 = cols_.data() + row_ptr_[r], *b1 = cols_.data() + row_ptr_[r + 1];
          const int32_t *it = std::lower_bound(b0, b1, col);
          out = (it != b1 && *it == col) ? int32_t(it - cols_.data()) : -1;
        }
      }
    }
  }

  solve::CsrView view(const util::Vector<double> &vals) const
  {
    solve::CsrView v;
    v.n = m2_;
    v.row_ptr = row_ptr_.data();
    v.cols = cols_.data();
    v.vals = vals.data();
    v.storage = solve::Storage::Upper;
    return v;
  }

  /* Solves the reduced system for lambda2_ (abf.h): equilibrated to a unit
   * diagonal, regularized on a singular or indefinite factorization, and
   * refined against the unregularized matrix after a regularized solve. */
  solve::Status solve_reduced(solve::ConstraintStepResult &res)
  {
    scale_.resize(m2_);
    for (int32_t r = 0; r < m2_; r++) {
      const double d = vals_[row_ptr_[r]];
      scale_[r] = (d > 0.0 && std::isfinite(d)) ? 1.0 / std::sqrt(d) : 1.0;
    }
    for (int32_t r = 0; r < m2_; r++) {
      for (int32_t k = row_ptr_[r]; k < row_ptr_[r + 1]; k++) {
        scaled_[k] = scale_[r] * vals_[k] * scale_[cols_[k]];
      }
    }
    const solve::CsrView sv = view(scaled_);
    if (!analyzed_) {
      const solve::Status s = ldlt_.analyze(sv);
      if (s != solve::Status::Ok) {
        return s;
      }
      analyzed_ = true;
    }
    double shift = 0.0;
    solve::Status s = ldlt_.factorize(sv, 0.0);
    res.factorizations++;
    factorizations++;
    for (int32_t retry = 0;
         (s == solve::Status::Singular || s == solve::Status::Indefinite) && retry < opt_.regularize_retries; retry++)
    {
      shift = retry == 0 ? opt_.regularize : shift * 0x1p10;
      s = ldlt_.factorize(sv, shift);
      res.factorizations++;
      res.regularizations++;
      factorizations++;
      regularizations++;
    }
    if (s != solve::Status::Ok) {
      return s;
    }
    rhs_.resize(m2_);
    for (int32_t r = 0; r < m2_; r++) {
      rhs_[r] = scale_[r] * r2_[r];
    }
    y_.resize(m2_);
    s = ldlt_.solve({rhs_.data(), size_t(m2_)}, {y_.data(), size_t(m2_)});
    if (s != solve::Status::Ok) {
      return s;
    }
    for (int step = 0; shift > 0.0 && step < 2; step++) {
      res_.resize(m2_);
      d_.resize(m2_);
      solve::multiply(sv, y_.data(), res_.data());
      for (int32_t r = 0; r < m2_; r++) {
        res_[r] = rhs_[r] - res_[r];
      }
      s = ldlt_.solve({res_.data(), size_t(m2_)}, {d_.data(), size_t(m2_)});
      if (s != solve::Status::Ok) {
        return s;
      }
      for (int32_t r = 0; r < m2_; r++) {
        y_[r] += d_[r];
      }
    }
    for (int32_t r = 0; r < m2_; r++) {
      lambda2_[r] = scale_[r] * y_[r];
    }
    return solve::Status::Ok;
  }

  const AbfOptions &opt_;
  int32_t nt_ = 0, m2_ = 0;
  util::Vector<std::array<int32_t, 3>> tri_; /* chart-local UV vertices */
  util::Vector<int32_t> iv_;                 /* per vertex: interior index, or -1 */
  util::Vector<std::array<int32_t, 6>> rows_;
  util::Vector<uint8_t> trig_; /* per angle: in some wheel row */
  util::Vector<int32_t> row_ptr_, cols_, pos_;
  util::Vector<double> vals_, scaled_, scale_, r2_, b1_, lambda2_, rhs_, y_, res_, d_, u_;
  mutable util::Vector<double> c_, ls_, cot_;
  solve::Ldlt ldlt_;
  bool analyzed_ = false;
};

} // namespace

void abf_true_angles(const ChartSet &cs, uint32_t c, util::Vector<double> &beta)
{
  const ChartView v = cs.chart(c);
  const int32_t nt = int32_t(v.op_end - v.op_begin);
  beta.resize(3 * nt);
  for (int32_t t = 0; t < nt; t++) {
    const auto &tv = cs.op.verts[int(v.op_begin) + t];
    const double3 p[3] = {cs.uv_pos[int(tv[0])], cs.uv_pos[int(tv[1])], cs.uv_pos[int(tv[2])]};
    for (int k = 0; k < 3; k++) {
      const double3 &o = p[k], &a = p[(k + 1) % 3], &b = p[(k + 2) % 3];
      const double e1[3] = {a[0] - o[0], a[1] - o[1], a[2] - o[2]};
      const double e2[3] = {b[0] - o[0], b[1] - o[1], b[2] - o[2]};
      const double cx = e1[1] * e2[2] - e1[2] * e2[1];
      const double cy = e1[2] * e2[0] - e1[0] * e2[2];
      const double cz = e1[0] * e2[1] - e1[1] * e2[0];
      const double cr = std::sqrt((cx * cx + cy * cy) + cz * cz);
      const double dt = (e1[0] * e2[0] + e1[1] * e2[1]) + e1[2] * e2[2];
      beta[3 * t + k] = detmath::atan2(cr, dt);
    }
  }
}

bool abf_frame(double a0, double a1, double a2, double twice_area, TriFrame &f)
{
  if (!(a0 > 0.0 && a0 < kPi && a1 > 0.0 && a1 < kPi && a2 > 0.0 && a2 < kPi)) {
    return false;
  }
  double s0, c0, s1, c1, s2, c2;
  detmath::sincos(a0, &s0, &c0);
  detmath::sincos(a1, &s1, &c1);
  detmath::sincos(a2, &s2, &c2);
  (void)c1;
  (void)c2;
  const double area = s2 * (s1 * s0); /* twice the area of the frame with 2R = 1 */
  const double l1 = std::max(s0, std::max(s1, s2));
  if (!(area > defaults::kNearDegenerate * (l1 * l1)) || !(twice_area > 0.0)) {
    return false;
  }
  const double k = std::sqrt(twice_area / area);
  TriFrame out;
  out.x1 = k * s2;
  out.x2 = k * (s1 * c0);
  out.y2 = k * (s1 * s0);
  if (!(std::isfinite(out.x1) && std::isfinite(out.x2) && std::isfinite(out.y2) && out.x1 > 0.0 && out.y2 > 0.0)) {
    return false;
  }
  f = out;
  return true;
}

bool abf_angles(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const AbfOptions &opt,
                AbfAngles &out)
{
  const ChartView v = cs.chart(c);
  const int32_t nt = int32_t(v.op_end - v.op_begin);
  out = AbfAngles();
  if (nt == 0) {
    return false;
  }
  abf_true_angles(cs, c, out.beta);

  /* the energy: one row per angle */
  AbfAngleKind kind;
  const double mean_w = mean_term_weight(cs, c, op_cls, opt.policy);
  const double eps = opt.policy.abf_min_angle;
  for (int32_t t = 0; t < nt; t++) {
    const ClassPolicy &p = opt.policy.of(op_cls[v.op_begin + t]);
    double cw = p.weight;
    if (!(cw > 0.0)) {
      cw = (p.stand_in_weight > 0.0 ? p.stand_in_weight : defaults::kSpringWeight) * mean_w;
    }
    for (int k = 0; k < 3; k++) {
      const double b = out.beta[3 * t + k];
      const double m = std::max(b, eps);
      kind.add(3 * t + k, b, cw / (m * m));
    }
  }
  AbfConstraints cons(cs, c, opt);
  out.interior = cons.interior();

  solve::Problem problem(3 * nt, 1);
  problem.add_kind(&kind);
  problem.set_constraints(&cons);
  solve::Solver solver;
  if (solver.prepare(problem) != solve::ProblemError::None) {
    return false;
  }
  util::Vector<double> x;
  x.resize(3 * nt);
  for (int32_t a = 0; a < 3 * nt; a++) {
    x[a] = std::min(std::max(out.beta[a], kStartMargin), kPi - kStartMargin);
  }
  /* An exact start (every angle its own target, and the constraints met to
   * the floor: a planar or developable chart) has converged: the SQP would
   * only factor the reduced matrix to confirm it, which on a chart of 10^6
   * triangles costs as much as the reconstruction. */
  bool exact = true;
  for (int32_t a = 0; a < 3 * nt && exact; a++) {
    exact = x[a] == out.beta[a];
  }
  if (exact) {
    double l1, linf;
    cons.violation(x.data(), l1, linf);
    if (linf <= opt.residual_abs) {
      out.converged = true;
      out.violation = linf;
      out.alpha = std::move(x);
      return true;
    }
  }
  solve::SolveOptions so;
  so.strategies.append({solve::StrategyKind::Newton, {opt.budget.iterations, opt.budget.evaluations}});
  so.convergence.grad_floor_abs = opt.residual_abs;
  const solve::SolveReport r = solver.solve(util::span<double>(x.data(), size_t(x.size())), so);
  for (const solve::StrategyReport &s : r.strategies) {
    out.iterations += s.iterations;
    out.evaluations += s.evaluations;
  }
  out.factorizations = cons.factorizations;
  out.regularizations = cons.regularizations;
  out.converged = r.converged_or_decreasing();
  out.violation = r.violation;
  out.alpha = std::move(x);
  return true;
}

bool abf_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const AbfOptions &opt,
               util::Vector<double2> &uv, ChartReport &rep, const char *&reason)
{
  const ChartView v = cs.chart(c);
  AbfAngles ang;
  if (!abf_angles(cs, c, op_cls, opt, ang)) {
    reason = "the ABF++ angle stage couldn't be set up";
    return false;
  }
  rep.iterations += ang.iterations;
  rep.evaluations += ang.evaluations;
  rep.budget_iterations += opt.budget.iterations;
  rep.budget_evaluations += opt.budget.evaluations;
  rep.regularizations += ang.regularizations;

  /* the reconstruction's frames */
  const int32_t nt = int32_t(v.op_end - v.op_begin);
  util::Vector<TriFrame> frames;
  frames.resize(nt);
  for (int32_t t = 0; t < nt; t++) {
    const TriFrame &f3 = cs.op.frame[int(v.op_begin) + t];
    frames[t] = f3;
    if (op_cls[v.op_begin + t] == TriClass::NearDegenerate) {
      continue;
    }
    const double *a = &ang.alpha[3 * t];
    abf_frame(a[0], a[1], a[2], f3.x1 * f3.y2, frames[t]);
  }
  if (!lscm_chart(cs, c, op_cls, opt.recon, uv, rep, reason,
                  std::span<const TriFrame>(frames.data(), size_t(frames.size()))))
  {
    return false;
  }
  rep.converged = (rep.converged && ang.converged) ? 1 : 0;
  return true;
}

void AbfMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  util::Vector<TriClass> op_cls, judge_cls;
  classify_tris(cs, cs.op, op_cls);
  classify_tris(cs, cs.judge, judge_cls);
  const std::span<const TriClass> ops(op_cls.data(), op_cls.size());
  AcceptOptions aopt;
  run_single_stage(in, out, std::span<const TriClass>(judge_cls.data(), judge_cls.size()), aopt,
                   [&](uint32_t c, util::Vector<double2> &uv, ChartReport &rep, const char *&reason) {
                     return abf_chart(cs, c, ops, opt, uv, rep, reason);
                   });
}

} // namespace ubertopo::uv
