/* The UV stages' linear solver (linear.h). */

#include "ubertopo/uv/param/linear.h"

#include <chrono>
#include <mutex>

namespace ubertopo::uv {

namespace util = litestl::util;
namespace solve = litestl::solve;

namespace {

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point t0)
{
  return std::chrono::duration<double>(Clock::now() - t0).count();
}

solve::LdltOptions ldlt_options(const LinearOptions &o, double pivot_rel)
{
  solve::LdltOptions l;
  l.pivot_rel = pivot_rel;
  l.ordering = o.ordering;
  l.auto_nd_min_nnz = o.auto_nd_min_nnz;
  return l;
}

solve::SupernodalOptions supernodal_options(const LinearOptions &o, double pivot_rel, bool scalar_blocks)
{
  solve::SupernodalOptions s;
  s.pivot_rel = pivot_rel;
  s.ordering = o.ordering;
  s.auto_nd_min_nnz = o.auto_nd_min_nnz;
  s.max_threads = o.max_threads;
  s.kernel = o.kernel;
  /* the scalar mode analyses S before it has values */
  s.drop_zeros = o.drop_zeros && !scalar_blocks;
  return s;
}

int64_t upper_entries(const solve::CsrView &a)
{
  if (a.storage == solve::Storage::Upper) {
    return a.nnz();
  }
  int64_t k = 0;
  for (int32_t i = 0; i < a.n; i++) {
    for (int32_t p = a.row_ptr[i]; p < a.row_ptr[i + 1]; p++) {
      k += a.cols[p] >= i;
    }
  }
  return k;
}

} // namespace

void LinearStats::add(const LinearStats &o)
{
  analyses += o.analyses;
  factorizations += o.factorizations;
  solves += o.solves;
  analyze_seconds += o.analyze_seconds;
  factorize_seconds += o.factorize_seconds;
  solve_seconds += o.solve_seconds;
  if (o.factorizations) {
    n = o.n;
    nnz_a = o.nnz_a;
    nnz_l = o.nnz_l;
  }
  scalar += o.scalar;
  scalar_fallbacks += o.scalar_fallbacks;
}

UvLinearSolver::UvLinearSolver(const LinearOptions &opt, double pivot_rel, bool scalar_blocks)
    : opt_(opt), scalar_blocks_(scalar_blocks), ldlt_(ldlt_options(opt, pivot_rel)),
      sn_(supernodal_options(opt, pivot_rel, scalar_blocks))
{
}

UvLinearSolver::~UvLinearSolver()
{
  if (opt_.stats) {
    /* charts are solved in parallel, each with its own solver */
    static std::mutex m;
    const std::lock_guard<std::mutex> lock(m);
    opt_.stats->add(stats_);
  }
}

const char *UvLinearSolver::name() const
{
  return opt_.kind == Factorization::Ldlt ? "uv-ldlt" : "uv-supernodal";
}

solve::Status UvLinearSolver::inner_analyze(const solve::CsrView &a)
{
  const Clock::time_point t0 = Clock::now();
  const solve::Status s = opt_.kind == Factorization::Ldlt ? ldlt_.analyze(a) : sn_.analyze(a);
  stats_.analyses++;
  stats_.analyze_seconds += seconds_since(t0);
  return s;
}

solve::Status UvLinearSolver::inner_factorize(const solve::CsrView &a, double shift_rel)
{
  const Clock::time_point t0 = Clock::now();
  const solve::Status s = opt_.kind == Factorization::Ldlt ? ldlt_.factorize(a, shift_rel) : sn_.factorize(a, shift_rel);
  stats_.factorizations++;
  stats_.factorize_seconds += seconds_since(t0);
  stats_.n = a.n;
  stats_.nnz_a = upper_entries(a);
  stats_.nnz_l = inner_nnz_l();
  return s;
}

solve::Status UvLinearSolver::inner_solve(util::span<const double> b, util::span<double> x, int32_t nrhs) const
{
  const Clock::time_point t0 = Clock::now();
  const solve::Status s = opt_.kind == Factorization::Ldlt ? ldlt_.solve(b, x, nrhs) : sn_.solve(b, x, nrhs);
  stats_.solves++;
  stats_.solve_seconds += seconds_since(t0);
  return s;
}

int64_t UvLinearSolver::inner_nnz_l() const
{
  return opt_.kind == Factorization::Ldlt ? ldlt_.nnz_l() : sn_.nnz_l();
}

bool UvLinearSolver::split_pattern(const solve::CsrView &a)
{
  s_row_ptr_.clear();
  s_cols_.clear();
  s_uu_.clear();
  s_vv_.clear();
  couplings_.clear();
  a_row_ptr_.clear();
  a_cols_.clear();
  if (a.n <= 0 || (a.n & 1) || a.storage != solve::Storage::Upper || !a.row_ptr || !a.cols) {
    return false;
  }
  const int32_t m = a.n / 2;
  s_row_ptr_.resize(m + 1);
  s_row_ptr_[0] = 0;
  for (int32_t k = 0; k < m; k++) {
    const int32_t ru = 2 * k, rv = 2 * k + 1;
    /* row u: even columns are S's row k (uu), odd ones couplings */
    for (int32_t p = a.row_ptr[ru]; p < a.row_ptr[ru + 1]; p++) {
      if (a.cols[p] & 1) {
        couplings_.append(p);
      }
      else {
        s_cols_.append(a.cols[p] / 2);
        s_uu_.append(p);
      }
    }
    /* row v: odd columns must name the same blocks in the same order (vv);
     * even ones are couplings */
    int32_t q = s_row_ptr_[k];
    for (int32_t p = a.row_ptr[rv]; p < a.row_ptr[rv + 1]; p++) {
      if (a.cols[p] & 1) {
        if (q >= int32_t(s_cols_.size()) || s_cols_[q] != a.cols[p] / 2) {
          return false;
        }
        s_vv_.append(p);
        q++;
      }
      else {
        couplings_.append(p);
      }
    }
    if (q != int32_t(s_cols_.size())) {
      return false;
    }
    s_row_ptr_[k + 1] = int32_t(s_cols_.size());
  }
  s_vals_.resize(s_cols_.size());
  /* kept so factorize can check that its matrix has this pattern: the
   * positions above index into its values */
  a_row_ptr_.resize(a.n + 1);
  for (int32_t i = 0; i <= a.n; i++) {
    a_row_ptr_[i] = a.row_ptr[i];
  }
  const int32_t nnz = a.row_ptr[a.n];
  a_cols_.resize(nnz);
  for (int32_t p = 0; p < nnz; p++) {
    a_cols_[p] = a.cols[p];
  }
  return true;
}

bool UvLinearSolver::same_pattern(const solve::CsrView &a) const
{
  if (a.n != n_ || a.storage != solve::Storage::Upper || !a.row_ptr || !a.cols ||
      int32_t(a_row_ptr_.size()) != a.n + 1)
  {
    return false;
  }
  for (int32_t i = 0; i <= a.n; i++) {
    if (a.row_ptr[i] != a_row_ptr_[i]) {
      return false;
    }
  }
  for (int32_t p = 0; p < int32_t(a_cols_.size()); p++) {
    if (a.cols[p] != a_cols_[p]) {
      return false;
    }
  }
  return true;
}

bool UvLinearSolver::split_values(const solve::CsrView &a)
{
  if (!a.vals) {
    return false;
  }
  for (const int32_t p : couplings_) {
    if (a.vals[p] != 0.0) {
      return false;
    }
  }
  for (int i = 0; i < s_uu_.size(); i++) {
    const double u = a.vals[s_uu_[i]], v = a.vals[s_vv_[i]];
    if (!(u == v)) {
      return false;
    }
    s_vals_[i] = u;
  }
  return true;
}

solve::CsrView UvLinearSolver::scalar_view() const
{
  solve::CsrView s;
  s.n = n_ / 2;
  s.row_ptr = s_row_ptr_.data();
  s.cols = s_cols_.data();
  s.vals = s_vals_.data();
  s.storage = solve::Storage::Upper;
  return s;
}

solve::Status UvLinearSolver::analyze(const solve::CsrView &a)
{
  mode_ = Mode::None;
  inner_scalar_ = inner_whole_ = false;
  n_ = a.n;
  paired_ = scalar_blocks_ && split_pattern(a);
  if (paired_) {
    /* the scalar analysis needs only S's pattern; the values decide at
     * factorize, which analyses the whole matrix if they aren't S ⊗ I₂ */
    solve::CsrView s = scalar_view();
    s.vals = nullptr;
    const solve::Status st = inner_analyze(s);
    inner_scalar_ = st == solve::Status::Ok;
    return st;
  }
  const solve::Status st = inner_analyze(a);
  inner_whole_ = st == solve::Status::Ok;
  return st;
}

solve::Status UvLinearSolver::factorize(const solve::CsrView &a, double shift_rel)
{
  if (!inner_scalar_ && !inner_whole_) {
    mode_ = Mode::None;
    return solve::Status::InvalidInput;
  }
  /* the scalar mode reads a's values at the positions analyze recorded, so a
   * must have the pattern analyze saw (the inner solvers check their own) */
  if (paired_ && !same_pattern(a)) {
    mode_ = Mode::None;
    return solve::Status::InvalidInput;
  }
  if (paired_ && split_values(a)) {
    if (!inner_scalar_) {
      solve::CsrView s = scalar_view();
      s.vals = nullptr;
      inner_whole_ = false;
      const solve::Status st = inner_analyze(s);
      if (st != solve::Status::Ok) {
        mode_ = Mode::None;
        return st;
      }
      inner_scalar_ = true;
    }
    mode_ = Mode::Scalar;
    stats_.scalar++;
    /* max |a_ii| over S is the whole matrix's, so the shift is the same */
    const solve::Status st = inner_factorize(scalar_view(), shift_rel);
    if (st != solve::Status::Ok) {
      mode_ = Mode::None;
    }
    return st;
  }
  if (paired_) {
    stats_.scalar_fallbacks++;
  }
  if (!inner_whole_) {
    inner_scalar_ = false;
    const solve::Status st = inner_analyze(a);
    if (st != solve::Status::Ok) {
      mode_ = Mode::None;
      return st;
    }
    inner_whole_ = true;
  }
  mode_ = Mode::Whole;
  const solve::Status st = inner_factorize(a, shift_rel);
  if (st != solve::Status::Ok) {
    mode_ = Mode::None;
  }
  return st;
}

solve::Status UvLinearSolver::compute(const solve::CsrView &a, double shift_rel)
{
  const solve::Status s = analyze(a);
  return s == solve::Status::Ok ? factorize(a, shift_rel) : s;
}

solve::Status UvLinearSolver::solve(util::span<const double> b, util::span<double> x, int32_t nrhs) const
{
  if (mode_ == Mode::Whole) {
    return inner_solve(b, x, nrhs);
  }
  if (mode_ != Mode::Scalar || nrhs < 1 || int64_t(b.size()) != int64_t(n_) * nrhs ||
      int64_t(x.size()) != int64_t(n_) * nrhs)
  {
    for (double &v : x) {
      v = 0.0;
    }
    return solve::Status::InvalidInput;
  }
  /* each right-hand side of the whole matrix is two of S: u, then v */
  const int32_t m = n_ / 2;
  rhs_.resize(size_t(n_) * nrhs);
  for (int32_t r = 0; r < nrhs; r++) {
    const double *br = b.data() + size_t(r) * n_;
    double *u = rhs_.data() + size_t(r) * n_, *v = u + m;
    for (int32_t k = 0; k < m; k++) {
      u[k] = br[2 * k];
      v[k] = br[2 * k + 1];
    }
  }
  const solve::Status s = inner_solve({rhs_.data(), rhs_.size()}, {rhs_.data(), rhs_.size()}, 2 * nrhs);
  if (s != solve::Status::Ok) {
    for (double &v : x) {
      v = 0.0;
    }
    return s;
  }
  for (int32_t r = 0; r < nrhs; r++) {
    double *xr = x.data() + size_t(r) * n_;
    const double *u = rhs_.data() + size_t(r) * n_, *v = u + m;
    for (int32_t k = 0; k < m; k++) {
      xr[2 * k] = u[k];
      xr[2 * k + 1] = v[k];
    }
  }
  return solve::Status::Ok;
}

} // namespace ubertopo::uv
