#pragma once

/* The UV stages' linear solver (W9b step 6, plan 2026-12-06-uv-w9b-step6).
 *
 * Every UV stage factors through UvLinearSolver: litestl's supernodal LDLᵀ
 * by default (owner decision 1 on OI-UV-10: the default at every size), or
 * litestl's simplicial Ldlt, which stays as the test oracle. Both are
 * deterministic: the same bits at any thread count.
 *
 * The scalar mode (ARAP's local/global stage, owner decision 3): a reduced
 * matrix of the form S ⊗ I₂, with the scalars of each free block interleaved
 * (u, v) and every u–v coupling exactly zero, is factored as S, and each solve
 * takes u and v as two right-hand sides of S. A matrix not of that form, as
 * its values show at factorize, is factored whole, and LinearStats says so.
 * Only the values decide: the check compares them exactly. factorize must get
 * the pattern analyze saw (InvalidInput otherwise), as litestl's solvers
 * require.
 *
 * Nothing here changes litestl: UvLinearSolver is a solve::LinearSolver,
 * which a stage passes as SolveOptions::linear_solver. */

#include <cstdint>

#include "litestl/solve/gmres.h"
#include "litestl/solve/ldlt.h"
#include "litestl/solve/linear_solver.h"
#include "litestl/solve/supernodal.h"
#include "litestl/util/span.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/param/defaults.h"

namespace ubertopo::uv {

enum class Factorization : uint8_t {
  /** litestl's SupernodalLdlt: the default. */
  Supernodal,
  /** litestl's simplicial Ldlt: the test oracle. */
  Ldlt,
};

/** What a UvLinearSolver did, summed over its calls. Reported only; it never
 * changes a decision. */
struct LinearStats {
  int32_t analyses = 0, factorizations = 0, solves = 0;
  double analyze_seconds = 0.0, factorize_seconds = 0.0, solve_seconds = 0.0;
  /** The last factored system: its size, its upper triangle's entries and the
   * factor's stored entries below the diagonal. */
  int32_t n = 0;
  int64_t nnz_a = 0, nnz_l = 0;
  /** Factorizations in the scalar mode, and those that fell back to the
   * whole matrix. */
  int32_t scalar = 0, scalar_fallbacks = 0;

  void add(const LinearStats &o);
};

/** A stage's choice of linear solver (one per stage's options). */
struct LinearOptions {
  Factorization kind = Factorization::Supernodal;
  litestl::solve::Ordering ordering = litestl::solve::Ordering::Auto;
  /** Ordering::Auto's threshold on the upper triangle's entries. */
  int64_t auto_nd_min_nnz = defaults::kAutoNdMinNnz;
  /** Threads to factor and order on (0: the pool's). Changes no bit. */
  int32_t max_threads = 0;
  /** The supernodal factor's kernel. Changes no bit; for benchmarks. */
  litestl::solve::SupernodalKernel kernel = litestl::solve::SupernodalKernel::Auto;
  /** Leave the exactly zero off-diagonal entries out of the pattern
   * (SupernodalOptions::drop_zeros). Only for a stage that factors one set of
   * values (LSCM's Direct solve); ignored by Ldlt. */
  bool drop_zeros = false;
  /** If set, every UvLinearSolver built from these options adds its stats
   * to it when destroyed (under a lock: charts are solved in parallel). */
  LinearStats *stats = nullptr;
};

/** A Newton stage's options: Auto's threshold is kAutoNdMinNnzNewton. */
inline LinearOptions newton_linear_options()
{
  LinearOptions o;
  o.auto_nd_min_nnz = defaults::kAutoNdMinNnzNewton;
  return o;
}

class UvLinearSolver final : public litestl::solve::LinearSolver {
public:
  /** @p scalar_blocks enables the scalar mode (see the header comment). */
  UvLinearSolver(const LinearOptions &opt, double pivot_rel, bool scalar_blocks = false);
  ~UvLinearSolver() override;

  const char *name() const override;
  litestl::solve::Status analyze(const litestl::solve::CsrView &a) override;
  litestl::solve::Status factorize(const litestl::solve::CsrView &a, double shift_rel) override;
  litestl::solve::Status solve(litestl::util::span<const double> b, litestl::util::span<double> x) const override
  {
    return solve(b, x, 1);
  }
  /** nrhs right-hand sides, column by column, each with the bits it would
   * get alone. x may alias b. */
  litestl::solve::Status solve(litestl::util::span<const double> b, litestl::util::span<double> x,
                               int32_t nrhs) const;
  litestl::solve::Status compute(const litestl::solve::CsrView &a, double shift_rel = 0.0);

  /** The last factorization used the scalar mode. */
  bool scalar() const
  {
    return mode_ == Mode::Scalar;
  }
  const LinearStats &stats() const
  {
    return stats_;
  }

private:
  enum class Mode : uint8_t { None, Scalar, Whole };

  litestl::solve::Status inner_analyze(const litestl::solve::CsrView &a);
  litestl::solve::Status inner_factorize(const litestl::solve::CsrView &a, double shift_rel);
  litestl::solve::Status inner_solve(litestl::util::span<const double> b, litestl::util::span<double> x,
                                     int32_t nrhs) const;
  int64_t inner_nnz_l() const;
  /** The scalar pattern of a paired matrix, or false. Pattern only. */
  bool split_pattern(const litestl::solve::CsrView &a);
  /** a has the whole pattern that analyze split (a_row_ptr_, a_cols_). */
  bool same_pattern(const litestl::solve::CsrView &a) const;
  /** Fills the scalar values when a's values are S ⊗ I₂, else false. */
  bool split_values(const litestl::solve::CsrView &a);
  litestl::solve::CsrView scalar_view() const;

  LinearOptions opt_;
  bool scalar_blocks_;
  litestl::solve::Ldlt ldlt_;
  litestl::solve::SupernodalLdlt sn_;
  mutable LinearStats stats_;

  /* the scalar mode */
  Mode mode_ = Mode::None;
  bool paired_ = false;        /* split_pattern succeeded on the analyzed pattern */
  bool inner_scalar_ = false;  /* the inner factorization is analyzed for S */
  bool inner_whole_ = false;   /* ... or for the whole matrix */
  int32_t n_ = 0;              /* the whole matrix's size */
  litestl::util::Vector<int32_t> a_row_ptr_, a_cols_; /* the whole pattern split_pattern split */
  litestl::util::Vector<int32_t> s_row_ptr_, s_cols_;
  litestl::util::Vector<int32_t> s_uu_, s_vv_; /* per entry of S: its uu and vv positions in a.vals */
  litestl::util::Vector<int32_t> couplings_;   /* positions of the u–v entries */
  litestl::util::Vector<double> s_vals_;
  mutable litestl::util::Vector<double> rhs_;
};

/** GMRES's preconditioner over a factored UvLinearSolver (not owned). */
class UvPreconditioner final : public litestl::solve::Preconditioner {
public:
  explicit UvPreconditioner(const UvLinearSolver &s) : s_(s) {}
  litestl::solve::Status apply(litestl::util::span<const double> v, litestl::util::span<double> z) const override
  {
    return s_.solve(v, z, 1);
  }

private:
  const UvLinearSolver &s_;
};

} // namespace ubertopo::uv
