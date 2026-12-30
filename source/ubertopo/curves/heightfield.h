#pragma once

/* heightfield: terrain as a C1 bicubic through a grid of height samples
 * (plan P4c §3.1, D1).
 *
 * An entry is a regular grid in the frame's xy: origin (x0, y0), spacing h,
 * nx * ny samples z[j * nx + i] at (x0 + i h, y0 + j h). The surface is
 * S(u, v) = (u, v, H(u, v)): its parameters are the frame's x and y.
 *
 * H is the Catmull-Rom (cardinal, tension 0) tensor-product bicubic. On cell
 * (i, j), with a = (u - x0)/h - i and b = (v - y0)/h - j in [0, 1],
 *   H = sum_{p,q=0..3} w_p(a) w_q(b) Z(i - 1 + p, j - 1 + q),
 *   w_0 = (-a + 2a^2 - a^3)/2,  w_1 = (2 - 5a^2 + 3a^3)/2,
 *   w_2 = (a + 4a^2 - 3a^3)/2,  w_3 = (-a^2 + a^3)/2.
 * It passes through every sample and is C1; its second derivatives are
 * bounded on every cell and jump across grid lines.
 *
 * Ghosts. Z outside the grid is extrapolated linearly, along u first, then
 * along v, each by one rounding of 2 z_0 - z_1 (ghost()). The surface is
 * defined with those rounded values, so they carry no error.
 *
 * Domain and margin. The domain is the closed grid rectangle. Beyond it the
 * boundary cells' polynomials extend for one cell (the margin), so boxes
 * padded by evaluation errors stay defined; eval clamps to the margin, and
 * only height() certifies its value there.
 *
 * Grid lines. Lines lie at x0 + i h exactly (in real arithmetic; sx(i) is
 * that value rounded). The cell holding u is decided exactly (an exact sign
 * of u - x0 - i h), so the computed local coordinate differs from the exact
 * one only by rounding, never by a cell, and the second derivatives' error
 * bounds hold next to a line too. On a line, su (sv for v) picks the cell:
 * Above the one starting there, Below the one ending there, giving one-sided
 * limits. special_u lists the interior u grid lines with continuity 1. */

#include <array>
#include <cmath>
#include <cstdint>
#include <span>

#include "ubertopo/curves/surface.h"

namespace ubertopo::curves {

class Heightfield {
public:
  static constexpr bool has_refs = false;
  static constexpr uint64_t kMaxSamples = uint64_t(1) << 26;

  double x0 = 0, y0 = 0, h = 1;
  uint32_t nx = 0, ny = 0;
  util::Vector<double> z; /* nx * ny, row by row (j * nx + i) */

  /* Derived in make() and read(), not hashed or written: the range of the
   * samples and ghosts, for the certified bounds. */
  double zlo = 0, zhi = 0;

  /** Validates and canonicalises (-0.0 -> +0.0): nx, ny >= 2, nx ny <=
   * kMaxSamples, z.size() == nx ny, finite values, finite h > 0, and finite
   * ghosts. nullptr on success, else a reason. */
  static const char *make(double x0, double y0, double h, uint32_t nx, uint32_t ny, util::Vector<double> z,
                          Heightfield &out);

  double at(uint32_t i, uint32_t j) const
  {
    return z[size_t(j) * nx + i];
  }
  /** Z(i, j) for i in [-1, nx], j in [-1, ny], with the ghosts. */
  double ghost(int i, int j) const;
  /** The xy of sample (i, j): x0 + i h, y0 + j h, as computed. */
  double sx(uint32_t i) const
  {
    return x0 + double(i) * h;
  }
  double sy(uint32_t j) const
  {
    return y0 + double(j) * h;
  }
  Interval domain_u() const
  {
    return {x0, sx(nx - 1)};
  }
  Interval domain_v() const
  {
    return {y0, sy(ny - 1)};
  }

  void hash_into(hash::Hasher128 &h) const;
  bool equal(const Heightfield &b) const;
  void write(io::ByteWriter &w) const;
  static bool read(io::ByteReader &r, Heightfield &v, const attr::PoolReadLimits &);
};

using HeightfieldPool = attr::InternPool<Heightfield>;

const KindOps &heightfield_kind();

/** The evaluator. It holds a pointer to its entry and costs nothing to make. */
class HeightfieldView final : public SurfaceEval {
public:
  explicit HeightfieldView(const Heightfield *d) : d_(*d)
  {
    bounds();
  }

  const Heightfield &entry() const
  {
    return d_;
  }

  /* SurfaceEval */
  Interval domain_u() const override
  {
    return d_.domain_u();
  }
  Interval domain_v(double, Side) const override
  {
    return d_.domain_v();
  }
  void eval(double u, double v, int n, Vec<3> *out, Side su = Side::Above, Side sv = Side::Above) const override;
  double eval_error() const override
  {
    return err_[0][0];
  }
  double deriv_eval_error(int k) const override;
  double deriv_bound(const ParamBox &box, int i, int j, Side sv = Side::Above) const override;
  void special_u(double u0, double u1, util::Vector<SpecialParam> &out) const override;
  double margin() const override
  {
    return d_.h;
  }
  /** The samples in the box (samples_in), each at (sx(i), sy(j), z). */
  double interior_samples(const ParamBox &box, util::Vector<SurfaceSample> &out) const override;

  /* Heightfield-specific */

  /** H at (u, v). *err, if given, bounds |H - exact H| at this point, also
   * in the margin. */
  double height(double u, double v, double *err = nullptr, Side su = Side::Above, Side sv = Side::Above) const;
  /** All partials d^(i+j) H / du^i dv^j with i, j <= n (n <= 3) at (u, v):
   * out[i][j]. */
  void partials(double u, double v, int n, std::array<std::array<double, 4>, 4> &out, Side su = Side::Above,
                Side sv = Side::Above) const;
  /** |computed - exact| for partials(...)[i][j], i, j <= 3, in the domain. */
  double partial_error(int i, int j) const
  {
    return err_[i][j];
  }
  /** max |d^(i+j) H / du^i dv^j| over the box (clamped to the margin),
   * i, j <= 3; one-sided values at grid lines are both covered. Each cell's
   * polynomial is bounded over the whole cell: by the largest Bernstein
   * coefficient where the box stays within the grid's cells, else (in the
   * margin, |local coordinate| up to the margin's reach) by its power-basis
   * coefficients. */
  double partial_bound(const ParamBox &box, int i, int j) const;
  /** What partial_bounds works out about one cell, whatever the box: that is
   * nearly all of its time. */
  struct CellBounds {
    int ci = 0, cj = 0;
    double C[4][4], E[4][4]; /* cell_coeffs */
    double whole[4][4];      /* bounds on the partials over the whole cell */
  };
  /** partial_bound for every i, j <= 3 at once (one pass over the cells).
   * @p known, sorted as known_cells makes it, saves the time for the cells in
   * it; the result is the same with and without it. */
  void partial_bounds(const ParamBox &box, double out[4][4], std::span<const CellBounds> known = {}) const;
  /** partial_bounds of the partials with i + j = @p order alone, which takes a
   * quarter of the time; the other elements mean nothing. */
  void order_bounds(const ParamBox &box, int order, double out[4][4], std::span<const CellBounds> known = {}) const;
  /** The cells that the boxes meet, each once, sorted by cj and then ci. */
  void known_cells(std::span<const ParamBox> boxes, util::Vector<CellBounds> &out) const;
  /** partials() on a given cell (clamped to the grid): its polynomial at
   * (u, v), wherever they are. partial_error holds while the local
   * coordinates stay within 2^-30 of [0, 1]. */
  void cell_partials(int ci, int cj, double u, double v, int n, std::array<std::array<double, 4>, 4> &out) const;
  /** max over the box of |H_uu| + 2 |H_uv| + |H_vv|: a bound on the second
   * derivative along any unit direction. */
  double second_bound(const ParamBox &box) const;
  /** Sample indices (i, j) whose points lie in the closed box, row by row. */
  void samples_in(const ParamBox &box, util::Vector<std::array<uint32_t, 2>> &out) const;

  /** The cell holding u (clamped to [0, nx - 2]) and the local coordinate,
   * as eval computes them. */
  int cell_u(double u, Side su, double *a) const;
  int cell_v(double v, Side sv, double *b) const;

private:
  void bounds();
  /* the cell's power-basis coefficients C[k][l] (of a^k b^l) and bounds on
   * their errors */
  void cell_coeffs(int ci, int cj, double C[4][4], double E[4][4]) const;
  /* bounds of the partials first..last (4 i + j) over the whole cell */
  void cell_whole(int ci, int cj, double whole[4][4], int first = 0, int last = 15) const;
  /* partial_bounds for the partials whose bit 4 i + j is set in which */
  void bounds_of(const ParamBox &box, uint32_t which, double out[4][4], std::span<const CellBounds> known) const;
  /* The cells that a box meets, and how it lies in the outermost ones. */
  struct CellRange {
    int ci0 = 0, ci1 = -1, cj0 = 0, cj1 = -1;
    double Al = 1, Ah = 1, Bl = 1, Bh = 1;
    bool ail = false, aih = false, bil = false, bih = false;
  };
  /* False if there are none. */
  bool cells_met(const ParamBox &box, CellRange &r) const;

  const Heightfield &d_;
  double err_[4][4] = {}; /* partial_error(i, j) */
  double zabs_ = 0, zhalf_ = 0;
};

namespace detail {

/** The Catmull-Rom weights at a (out[p], p = 0..3) and their derivatives to
 * order n: out[k][p] = w_p^(k)(a), k <= 3. */
void catmull_rom_weights(double a, int n, double out[4][4]);
/** sum_p sum_k |M[k][p]| |a|^(k - m) k!/(k-m)! for |a| <= A: bounds
 * sum_p |w_p^(m)(a)| as Horner computes it. */
double weight_abs_bound(int m, double A);

/** The sign of x[0] + ... + x[N-1], exactly: the values are summed into a
 * non-overlapping expansion by two-sums (Shewchuk's grow-expansion), whose
 * largest non-zero component has the sum's sign. */
template <int N> int exact_sign(const double (&x)[N])
{
  double e[N];
  int m = 0;
  for (int i = 0; i < N; i++) {
    double q = x[i];
    for (int k = 0; k < m; k++) {
      const double s = q + e[k];
      const double bv = s - q;
      const double err = (q - (s - bv)) + (e[k] - bv);
      e[k] = err;
      q = s;
    }
    e[m++] = q;
  }
  for (int k = m - 1; k >= 0; k--) {
    if (e[k] != 0) {
      return e[k] > 0 ? 1 : -1;
    }
  }
  return 0;
}

/** sign(u - o - f h), exactly (f h by an exact product): u against grid
 * line f of a grid from o with spacing h. */
inline int side_of_line(double u, double o, double f, double h)
{
  const double p = f * h;
  const double pe = std::fma(f, h, -p);
  const double x[4] = {u, -o, -p, -pe};
  return exact_sign(x);
}

} // namespace detail

} // namespace ubertopo::curves
