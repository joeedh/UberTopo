#include "ubertopo/curves/heightfield.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "litestl/util/memory.h"
#include "ubertopo/curves/drape.h"

namespace ubertopo::curves {

namespace {

/* M[k][p]: the coefficient of a^k in the Catmull-Rom weight w_p. Every entry
 * is a small dyadic, so products of two are exact. */
constexpr double M[4][4] = {
    {0, 1, 0, 0},
    {-0.5, 0, 0.5, 0},
    {1, -2.5, 2, -0.5},
    {-0.5, 1.5, -1.5, 0.5},
};

/* k! / (k - m)!, 0 for m > k */
constexpr double ff(int k, int m)
{
  double r = 1;
  if (m > k) {
    return 0;
  }
  for (int i = 0; i < m; i++) {
    r *= double(k - i);
  }
  return r;
}

/* v[k][m] = ff(k, m) */
struct FactorialTable {
  double v[4][4] = {};
  constexpr FactorialTable()
  {
    for (int k = 0; k <= 3; k++) {
      for (int m = 0; m <= 3; m++) {
        v[k][m] = ff(k, m);
      }
    }
  }
};

double canon(double x)
{
  return x == 0 ? 0.0 : x;
}

/* W6[i][r][p]: 6 x the weight of sample p in the r-th Bernstein coefficient
 * (degree 3 - i, on [0, 1]) of the i-th derivative in a of the Catmull-Rom
 * cubic. Power to Bernstein: b_r = sum_{m <= r} C(r, m) / C(n, m) d_m, and
 * 6 C(r, m) / C(n, m) is an integer for n <= 3, so every entry is a small
 * dyadic, computed exactly. */
struct BernsteinWeights {
  double w[4][4][4] = {};
  BernsteinWeights()
  {
    auto binom = [](int n, int k) {
      double r = 1;
      for (int i = 0; i < k; i++) {
        r = r * double(n - i) / double(i + 1);
      }
      return r;
    };
    for (int i = 0; i <= 3; i++) {
      const int n = 3 - i;
      for (int r = 0; r <= n; r++) {
        for (int p = 0; p < 4; p++) {
          double s = 0;
          for (int m = 0; m <= r; m++) {
            s += (6 * binom(r, m) / binom(n, m)) * ff(m + i, i) * M[m + i][p];
          }
          w[i][r][p] = s;
        }
      }
    }
  }
};

/* The products of two of the weights, for every (i, r) and (j, t), by sample:
 * at[i][j] is where the (4 - i) (4 - j) products of a partial start. */
struct WeightProducts {
  static constexpr int kCount = 100;
  double w[4][4][kCount];
  int at[4][4];
  WeightProducts()
  {
    const BernsteinWeights W;
    int n = 0;
    for (int i = 0; i <= 3; i++) {
      for (int j = 0; j <= 3; j++) {
        at[i][j] = n;
        for (int r = 0; r <= 3 - i; r++) {
          for (int t = 0; t <= 3 - j; t++, n++) {
            for (int p = 0; p < 4; p++) {
              for (int q = 0; q < 4; q++) {
                w[p][q][n] = W.w[i][r][p] * W.w[j][t][q]; /* exact */
              }
            }
          }
        }
      }
    }
  }
};

const WeightProducts &weight_products()
{
  static const WeightProducts b;
  return b;
}

/* Rounding steps in partials(): weights by Horner (3 multiply-adds, then the
 * factorial factor), two products per term, a 16-term sum, and up to six
 * multiplications by 1/h, with slack. */
constexpr int kEvalSteps = 40;

} // namespace

void detail::catmull_rom_weights(double a, int n, double out[4][4])
{
  for (int k = 0; k <= 3; k++) {
    for (int p = 0; p < 4; p++) {
      if (k > n) {
        out[k][p] = 0;
        continue;
      }
      /* sum_{m >= k} M[m][p] ff(m, k) a^(m - k), by Horner from m = 3 */
      double acc = 0;
      for (int m = 3; m >= k; m--) {
        acc = acc * a + M[m][p] * ff(m, k);
      }
      out[k][p] = acc;
    }
  }
}

double detail::weight_abs_bound(int m, double A)
{
  double s = 0;
  for (int p = 0; p < 4; p++) {
    double pw = 1;
    for (int k = m; k <= 3; k++) {
      s += std::fabs(M[k][p]) * ff(k, m) * pw;
      pw *= A;
    }
  }
  return up(s);
}

/* ---- the entry ---- */

const char *Heightfield::make(double x0, double y0, double h, uint32_t nx, uint32_t ny, util::Vector<double> z,
                              Heightfield &out)
{
  if (!std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(h) || !(h > 0)) {
    return "heightfield: origin and spacing must be finite, spacing > 0";
  }
  if (nx < 2 || ny < 2 || uint64_t(nx) * ny > kMaxSamples) {
    return "heightfield: needs 2 <= nx, ny and nx ny <= 2^26";
  }
  if (uint64_t(z.size()) != uint64_t(nx) * ny) {
    return "heightfield: sample count is not nx ny";
  }
  if (!std::isfinite(x0 + double(nx - 1) * h) || !std::isfinite(y0 + double(ny - 1) * h)) {
    return "heightfield: the grid's extent is not finite";
  }
  Heightfield d;
  d.x0 = canon(x0);
  d.y0 = canon(y0);
  d.h = h;
  d.nx = nx;
  d.ny = ny;
  d.z = std::move(z);
  for (double &v : d.z) {
    if (!std::isfinite(v)) {
      return "heightfield: non-finite sample";
    }
    v = canon(v);
  }
  double lo = INFINITY, hi = -INFINITY;
  for (int j = -1; j <= int(ny); j++) {
    for (int i = -1; i <= int(nx); i++) {
      const double g = d.ghost(i, j);
      if (!std::isfinite(g)) {
        return "heightfield: a ghost sample overflows";
      }
      lo = std::min(lo, g);
      hi = std::max(hi, g);
    }
  }
  d.zlo = lo;
  d.zhi = hi;
  out = std::move(d);
  return nullptr;
}

double Heightfield::ghost(int i, int j) const
{
  auto gu = [&](int ii, uint32_t jj) {
    if (ii < 0) {
      return 2 * at(0, jj) - at(1, jj);
    }
    if (ii >= int(nx)) {
      return 2 * at(nx - 1, jj) - at(nx - 2, jj);
    }
    return at(uint32_t(ii), jj);
  };
  if (j < 0) {
    return 2 * gu(i, 0) - gu(i, 1);
  }
  if (j >= int(ny)) {
    return 2 * gu(i, ny - 1) - gu(i, ny - 2);
  }
  return gu(i, uint32_t(j));
}

void Heightfield::hash_into(hash::Hasher128 &hs) const
{
  hs.f64_bits(x0).f64_bits(y0).f64_bits(h).u32(nx).u32(ny);
  for (double v : z) {
    hs.f64_bits(v);
  }
}

bool Heightfield::equal(const Heightfield &b) const
{
  auto same = [](double x, double y) { return std::bit_cast<uint64_t>(x) == std::bit_cast<uint64_t>(y); };
  if (!same(x0, b.x0) || !same(y0, b.y0) || !same(h, b.h) || nx != b.nx || ny != b.ny || z.size() != b.z.size()) {
    return false;
  }
  for (int i = 0; i < z.size(); i++) {
    if (!same(z[i], b.z[i])) {
      return false;
    }
  }
  return true;
}

void Heightfield::write(io::ByteWriter &w) const
{
  w.u64(std::bit_cast<uint64_t>(x0));
  w.u64(std::bit_cast<uint64_t>(y0));
  w.u64(std::bit_cast<uint64_t>(h));
  w.u32(nx);
  w.u32(ny);
  for (double v : z) {
    w.u64(std::bit_cast<uint64_t>(v));
  }
}

bool Heightfield::read(io::ByteReader &r, Heightfield &v, const attr::PoolReadLimits &)
{
  const double x0 = std::bit_cast<double>(r.u64());
  const double y0 = std::bit_cast<double>(r.u64());
  const double h = std::bit_cast<double>(r.u64());
  const uint32_t nx = r.u32(), ny = r.u32();
  const uint64_t n = uint64_t(nx) * ny;
  if (r.failed() || nx < 2 || ny < 2 || n > kMaxSamples || n * 8 > r.remaining()) {
    return false;
  }
  util::Vector<double> z;
  for (uint64_t i = 0; i < n; i++) {
    z.append(std::bit_cast<double>(r.u64()));
  }
  if (r.failed()) {
    return false;
  }
  Heightfield d;
  if (make(x0, y0, h, nx, ny, z, d)) {
    return false;
  }
  /* canonical bytes only: what make() would not change */
  Heightfield raw;
  raw.x0 = x0;
  raw.y0 = y0;
  raw.h = h;
  raw.nx = nx;
  raw.ny = ny;
  raw.z = std::move(z);
  if (!raw.equal(d)) {
    return false;
  }
  v = std::move(d);
  return true;
}

/* ---- the evaluator ---- */

void HeightfieldView::bounds()
{
  zabs_ = std::max(std::fabs(d_.zlo), std::fabs(d_.zhi));
  zhalf_ = up(0.5 * (d_.zhi - d_.zlo));
  const double hinv = 1 / d_.h;
  /* the location error of a and b: fl(fl(u - x0) / h) is within 2 u
   * (relative) of (u - x0) / h, at most max(nx, ny) in the domain */
  const double da = up(2.01 * kUnit * double(std::max(d_.nx, d_.ny)));
  const double g = gamma_n(kEvalSteps);
  double B[5];
  for (int m = 0; m <= 3; m++) {
    /* a computed local coordinate may leave [0, 1] by the location error */
    B[m] = detail::weight_abs_bound(m, 1 + 0x1p-30);
  }
  B[4] = 0; /* the weights are cubic */
  for (int i = 0; i <= 3; i++) {
    for (int j = 0; j <= 3; j++) {
      double scale = 1;
      for (int k = 0; k < i + j; k++) {
        scale = up(scale * hinv);
      }
      const double round = g * B[i] * B[j] * zabs_;
      const double loc = da * (B[i + 1] * B[j] + B[i] * B[j + 1]) * zhalf_;
      err_[i][j] = up(up(round + loc) * scale);
    }
  }
}

namespace {

using detail::exact_sign;
using detail::side_of_line;

/* The cell of u on a grid of n samples from o with spacing h: the exact cell
 * [o + f h, o + (f + 1) h) holding u (side picks at a line), clamped to
 * [0, n - 2], and the local coordinate as computed, q - f. */
int exact_cell(double u, double o, double h, uint32_t n, Side side, double *a)
{
  const double q = (u - o) / h;
  double f = std::floor(q);
  for (int guard = 0; guard < 4; guard++) {
    const int lo = side_of_line(u, o, f, h); /* u against line f */
    if (lo < 0 || (lo == 0 && side == Side::Below)) {
      f -= 1;
      continue;
    }
    const int hi = side_of_line(u, o, f + 1, h); /* against line f + 1 */
    if (hi > 0 || (hi == 0 && side == Side::Above)) {
      f += 1;
      continue;
    }
    break;
  }
  f = std::clamp(f, 0.0, double(n - 2));
  *a = q - f;
  return int(f);
}

} // namespace

int HeightfieldView::cell_u(double u, Side su, double *a) const
{
  return exact_cell(u, d_.x0, d_.h, d_.nx, su, a);
}

int HeightfieldView::cell_v(double v, Side sv, double *b) const
{
  return exact_cell(v, d_.y0, d_.h, d_.ny, sv, b);
}

void HeightfieldView::partials(double u, double v, int n, std::array<std::array<double, 4>, 4> &out, Side su,
                               Side sv) const
{
  const Interval du = d_.domain_u(), dv = d_.domain_v();
  u = std::clamp(u, du.lo - d_.h, du.hi + d_.h);
  v = std::clamp(v, dv.lo - d_.h, dv.hi + d_.h);
  double a, b;
  const int ci = cell_u(u, su, &a), cj = cell_v(v, sv, &b);
  cell_partials(ci, cj, u, v, n, out);
}

void HeightfieldView::cell_partials(int ci, int cj, double u, double v, int n,
                                    std::array<std::array<double, 4>, 4> &out) const
{
  n = std::clamp(n, 0, 3);
  ci = std::clamp(ci, 0, int(d_.nx) - 2);
  cj = std::clamp(cj, 0, int(d_.ny) - 2);
  /* the local coordinates as exact_cell computes them */
  const double a = (u - d_.x0) / d_.h - double(ci), b = (v - d_.y0) / d_.h - double(cj);
  double wa[4][4], wb[4][4];
  detail::catmull_rom_weights(a, n, wa);
  detail::catmull_rom_weights(b, n, wb);
  double Z[4][4];
  for (int p = 0; p < 4; p++) {
    for (int q = 0; q < 4; q++) {
      Z[p][q] = d_.ghost(ci - 1 + p, cj - 1 + q);
    }
  }
  const double hinv = 1 / d_.h;
  for (int i = 0; i <= 3; i++) {
    for (int j = 0; j <= 3; j++) {
      if (i > n || j > n) {
        out[i][j] = 0;
        continue;
      }
      double s = 0;
      for (int q = 0; q < 4; q++) {
        for (int p = 0; p < 4; p++) {
          s += wa[i][p] * wb[j][q] * Z[p][q];
        }
      }
      for (int k = 0; k < i + j; k++) {
        s *= hinv;
      }
      out[i][j] = s;
    }
  }
}

double HeightfieldView::height(double u, double v, double *err, Side su, Side sv) const
{
  std::array<std::array<double, 4>, 4> P;
  partials(u, v, 0, P, su, sv);
  if (err) {
    const Interval du = d_.domain_u(), dv = d_.domain_v();
    const bool inside = u >= du.lo && u <= du.hi && v >= dv.lo && v <= dv.hi;
    if (inside) {
      *err = err_[0][0];
    }
    else {
      double a, b;
      const double uc = std::clamp(u, du.lo - d_.h, du.hi + d_.h), vc = std::clamp(v, dv.lo - d_.h, dv.hi + d_.h);
      cell_u(uc, su, &a);
      cell_v(vc, sv, &b);
      const double A = std::max(1.0, std::fabs(a)), Bb = std::max(1.0, std::fabs(b));
      const double da = up(2.01 * kUnit * double(std::max(d_.nx, d_.ny) + 2));
      const double round = gamma_n(kEvalSteps) * detail::weight_abs_bound(0, A) * detail::weight_abs_bound(0, Bb) * zabs_;
      const double loc = da * (detail::weight_abs_bound(1, A) * detail::weight_abs_bound(0, Bb) +
                               detail::weight_abs_bound(0, A) * detail::weight_abs_bound(1, Bb)) *
                         zhalf_;
      *err = up(round + loc);
    }
  }
  return P[0][0];
}

void HeightfieldView::eval(double u, double v, int n, Vec<3> *out, Side su, Side sv) const
{
  n = std::clamp(n, 0, 2);
  std::array<std::array<double, 4>, 4> P;
  partials(u, v, n, P, su, sv);
  out[0] = Vec<3>(u, v, P[0][0]);
  if (n < 1) {
    return;
  }
  out[1] = Vec<3>(1.0, 0.0, P[1][0]);
  out[2] = Vec<3>(0.0, 1.0, P[0][1]);
  if (n < 2) {
    return;
  }
  out[3] = Vec<3>(0.0, 0.0, P[2][0]);
  out[4] = Vec<3>(0.0, 0.0, P[1][1]);
  out[5] = Vec<3>(0.0, 0.0, P[0][2]);
}

double HeightfieldView::deriv_eval_error(int k) const
{
  switch (k) {
    case 0:
      return err_[0][0];
    case 1:
      return std::max(err_[1][0], err_[0][1]);
    case 2:
      return std::max({err_[2][0], err_[1][1], err_[0][2]});
    default:
      return INFINITY;
  }
}

void HeightfieldView::cell_coeffs(int ci, int cj, double C[4][4], double E[4][4]) const
{
  double Z[4][4];
  for (int p = 0; p < 4; p++) {
    for (int q = 0; q < 4; q++) {
      Z[p][q] = d_.ghost(ci - 1 + p, cj - 1 + q);
    }
  }
  const double g = gamma_n(18);
  for (int k = 0; k < 4; k++) {
    for (int l = 0; l < 4; l++) {
      double s = 0, sa = 0;
      for (int p = 0; p < 4; p++) {
        for (int q = 0; q < 4; q++) {
          const double t = (M[k][p] * M[l][q]) * Z[p][q]; /* the first product is exact */
          s += t;
          sa += std::fabs(t);
        }
      }
      C[k][l] = s;
      E[k][l] = up(g * sa);
    }
  }
}

double HeightfieldView::partial_bound(const ParamBox &box, int i, int j) const
{
  if (i < 0 || j < 0 || i > 3 || j > 3) {
    return INFINITY;
  }
  double out[4][4];
  bounds_of(box, 1u << (4 * i + j), out, {});
  return out[i][j];
}

/* The largest Bernstein coefficient of each partial over the whole cell, with
 * each one's rounding (the weight products are exact): the derivative is a
 * convex combination of them on [0, 1]^2. */
void HeightfieldView::cell_whole(int ci, int cj, double whole[4][4], int first, int last) const
{
  const WeightProducts &W = weight_products();
  const int n0 = W.at[first / 4][first % 4];
  const int n1 = W.at[last / 4][last % 4] + (4 - last / 4) * (4 - last % 4);
  double b[WeightProducts::kCount] = {}, ba[WeightProducts::kCount] = {};
  for (int p = 0; p < 4; p++) {
    for (int q = 0; q < 4; q++) {
      const double z = d_.ghost(ci - 1 + p, cj - 1 + q), *w = W.w[p][q];
      for (int n = n0; n < n1; n++) {
        const double x = w[n] * z;
        b[n] += x;
        ba[n] += std::fabs(x);
      }
    }
  }
  const double g = gamma_n(18);
  for (int m = first; m <= last; m++) {
    const int i = m / 4, j = m % 4;
    double bmax = 0;
    for (int n = W.at[i][j], end = n + (4 - i) * (4 - j); n < end; n++) {
      bmax = std::max(bmax, up(std::fabs(b[n]) + up(g * ba[n])));
    }
    whole[i][j] = up(bmax / 36);
  }
}

bool HeightfieldView::cells_met(const ParamBox &box, CellRange &r) const
{
  const Interval du = d_.domain_u(), dv = d_.domain_v();
  double u0 = std::min(box.u.lo, box.u.hi), u1 = std::max(box.u.lo, box.u.hi);
  double v0 = std::min(box.v.lo, box.v.hi), v1 = std::max(box.v.lo, box.v.hi);
  u0 = std::max(u0, du.lo - d_.h);
  u1 = std::min(u1, du.hi + d_.h);
  v0 = std::max(v0, dv.lo - d_.h);
  v1 = std::min(v1, dv.hi + d_.h);
  if (!(u0 <= u1) || !(v0 <= v1)) {
    return false; /* the box lies wholly outside the margin: nothing to bound */
  }
  /* the cells the box meets, both neighbours of a grid line it touches
   * (padded by a relative 2^-40 for the rounding of q); *in_lo / *in_hi:
   * the box's end stays within its boundary cell's lines, exactly */
  auto cells = [&](double lo, double hi, double o, int n, int *c0, int *c1, double *Alo, double *Ahi, bool *in_lo,
                   bool *in_hi) {
    const double ql = (lo - o) / d_.h, qh = (hi - o) / d_.h;
    const double pad = 0x1p-40 * std::max({1.0, std::fabs(ql), std::fabs(qh)});
    *c0 = int(std::clamp(std::floor(ql - pad), 0.0, double(n - 2)));
    *c1 = int(std::clamp(std::floor(qh + pad), 0.0, double(n - 2)));
    /* |a| in the boundary cells may exceed 1 in the margin */
    *Alo = std::max(1.0, std::fabs(ql - pad - double(*c0)));
    *Ahi = std::max(1.0, std::fabs(qh + pad - double(*c1)));
    *in_lo = detail::side_of_line(lo, o, double(*c0), d_.h) >= 0; /* exact */
    *in_hi = detail::side_of_line(hi, o, double(*c1 + 1), d_.h) <= 0;
  };
  cells(u0, u1, d_.x0, int(d_.nx), &r.ci0, &r.ci1, &r.Al, &r.Ah, &r.ail, &r.aih);
  cells(v0, v1, d_.y0, int(d_.ny), &r.cj0, &r.cj1, &r.Bl, &r.Bh, &r.bil, &r.bih);
  return true;
}

void HeightfieldView::known_cells(std::span<const ParamBox> boxes, util::Vector<CellBounds> &out) const
{
  util::Vector<std::pair<int, int>, 32> at; /* cj, ci */
  for (const ParamBox &box : boxes) {
    CellRange r;
    if (!cells_met(box, r)) {
      continue;
    }
    for (int cj = r.cj0; cj <= r.cj1; cj++) {
      for (int ci = r.ci0; ci <= r.ci1; ci++) {
        at.append({cj, ci});
      }
    }
  }
  std::sort(at.begin(), at.end());
  at.resize(int(std::unique(at.begin(), at.end()) - at.begin()));
  out.resize(at.size());
  for (int i = 0; i < int(at.size()); i++) {
    CellBounds &cell = out[i];
    cell.cj = at[i].first;
    cell.ci = at[i].second;
    cell_coeffs(cell.ci, cell.cj, cell.C, cell.E);
    cell_whole(cell.ci, cell.cj, cell.whole);
  }
}

void HeightfieldView::partial_bounds(const ParamBox &box, double out[4][4], std::span<const CellBounds> known) const
{
  bounds_of(box, 0xffff, out, known);
}

void HeightfieldView::order_bounds(const ParamBox &box, int order, double out[4][4],
                                   std::span<const CellBounds> known) const
{
  uint32_t which = 0;
  for (int i = std::max(0, order - 3); i <= std::min(order, 3); i++) {
    which |= 1u << (4 * i + order - i);
  }
  bounds_of(box, which, out, known);
}

void HeightfieldView::bounds_of(const ParamBox &box, uint32_t which, double out[4][4],
                                std::span<const CellBounds> known) const
{
  static constexpr FactorialTable FF;
  const bool bad = !(std::min(box.u.lo, box.u.hi) <= std::max(box.u.lo, box.u.hi)) ||
                   !(std::min(box.v.lo, box.v.hi) <= std::max(box.v.lo, box.v.hi));
  for (int i = 0; i <= 3; i++) {
    for (int j = 0; j <= 3; j++) {
      out[i][j] = bad ? INFINITY : 0;
    }
  }
  CellRange r;
  if (bad || which == 0 || !cells_met(box, r)) {
    return;
  }
  const double grown = 1 + gamma_n(40);
  CellBounds made;
  for (int cj = r.cj0; cj <= r.cj1; cj++) {
    const double Bm = std::max(cj == r.cj0 ? r.Bl : 1.0, cj == r.cj1 ? r.Bh : 1.0);
    const bool b_in = (cj != r.cj0 || r.bil) && (cj != r.cj1 || r.bih);
    for (int ci = r.ci0; ci <= r.ci1; ci++) {
      const double Am = std::max(ci == r.ci0 ? r.Al : 1.0, ci == r.ci1 ? r.Ah : 1.0);
      const bool a_in = (ci != r.ci0 || r.ail) && (ci != r.ci1 || r.aih);
      const CellBounds *had = std::lower_bound(known.data(), known.data() + known.size(), std::pair(cj, ci),
                                               [](const CellBounds &c, const std::pair<int, int> &at) {
                                                 return std::pair(c.cj, c.ci) < at;
                                               });
      if (had == known.data() + known.size() || had->cj != cj || had->ci != ci) {
        cell_coeffs(ci, cj, made.C, made.E);
        if (a_in && b_in) {
          cell_whole(ci, cj, made.whole, std::countr_zero(which), std::bit_width(which) - 1);
        }
        had = &made;
      }
      for (uint32_t left = which; left != 0; left &= left - 1) {
        const int m = std::countr_zero(left), i = m / 4, j = m % 4;
        double s = 0;
        double pa = 1;
        for (int k = i; k <= 3; k++) {
          double pb = 1;
          for (int l = j; l <= 3; l++) {
            s += (std::fabs(had->C[k][l]) + had->E[k][l]) * FF.v[k][i] * FF.v[l][j] * pa * pb;
            pb *= Bm;
          }
          pa *= Am;
        }
        double cell = up(up(s) * grown);
        if (a_in && b_in) {
          cell = std::min(cell, had->whole[i][j]); /* the box's part of the cell lies in [0, 1]^2 */
        }
        out[i][j] = std::max(out[i][j], cell);
      }
    }
  }
  const double hinv = 1 / d_.h;
  for (int i = 0; i <= 3; i++) {
    for (int j = 0; j <= 3; j++) {
      for (int k = 0; k < i + j; k++) {
        out[i][j] = up(out[i][j] * hinv);
      }
    }
  }
}

double HeightfieldView::second_bound(const ParamBox &box) const
{
  return up(partial_bound(box, 2, 0) + 2 * partial_bound(box, 1, 1) + partial_bound(box, 0, 2));
}

double HeightfieldView::deriv_bound(const ParamBox &box, int i, int j, Side) const
{
  const int ord = i + j;
  if (i < 0 || j < 0 || ord > 2) {
    return INFINITY;
  }
  if (ord == 0) {
    const double mu = std::max(std::fabs(box.u.lo), std::fabs(box.u.hi));
    const double mv = std::max(std::fabs(box.v.lo), std::fabs(box.v.hi));
    return up(mu + mv + partial_bound(box, 0, 0));
  }
  if (ord == 1) {
    return up(1 + partial_bound(box, i, j));
  }
  return partial_bound(box, i, j);
}

void HeightfieldView::special_u(double u0, double u1, util::Vector<SpecialParam> &out) const
{
  for (uint32_t i = 1; i + 1 < d_.nx; i++) {
    const double x = d_.sx(i);
    if (x >= u0 && x <= u1) {
      out.append({x, 1});
    }
  }
}

void HeightfieldView::samples_in(const ParamBox &box, util::Vector<std::array<uint32_t, 2>> &out) const
{
  const double u0 = std::min(box.u.lo, box.u.hi), u1 = std::max(box.u.lo, box.u.hi);
  const double v0 = std::min(box.v.lo, box.v.hi), v1 = std::max(box.v.lo, box.v.hi);
  if (!(u0 <= u1) || !(v0 <= v1)) {
    return;
  }
  auto range = [&](double lo, double hi, double o, uint32_t n, auto pos, int64_t *a, int64_t *b) {
    const double ql = std::ceil((lo - o) / d_.h), qh = std::floor((hi - o) / d_.h);
    *a = int64_t(std::clamp(ql - 1, 0.0, double(n - 1)));
    *b = int64_t(std::clamp(qh + 1, 0.0, double(n - 1)));
    /* exact on the computed sample positions */
    while (*a <= *b && pos(uint32_t(*a)) < lo) {
      (*a)++;
    }
    while (*b >= *a && pos(uint32_t(*b)) > hi) {
      (*b)--;
    }
  };
  int64_t i0, i1, j0, j1;
  range(u0, u1, d_.x0, d_.nx, [&](uint32_t i) { return d_.sx(i); }, &i0, &i1);
  range(v0, v1, d_.y0, d_.ny, [&](uint32_t j) { return d_.sy(j); }, &j0, &j1);
  for (int64_t j = j0; j <= j1; j++) {
    for (int64_t i = i0; i <= i1; i++) {
      out.append({uint32_t(i), uint32_t(j)});
    }
  }
}

double HeightfieldView::interior_samples(const ParamBox &box, util::Vector<SurfaceSample> &out) const
{
  util::Vector<std::array<uint32_t, 2>> ij;
  samples_in(box, ij);
  for (const auto &q : ij) {
    out.append({q[0], q[1], Vec<3>(d_.sx(q[0]), d_.sy(q[1]), d_.at(q[0], q[1]))});
  }
  return d_.h;
}

/* ---- the kind ---- */

namespace {

class HeightfieldKind final : public SurfaceKindOps {
public:
  /* pool_entry_bytes's bound without serializing the grid (up to 1.3 MB
   * for a 401 x 401 tile on every call): the node, the header allowance,
   * and the samples twice over for a vector that grew past its size */
  uint64_t entry_bytes(const attr::PoolStore &s, attr::PoolRef r) const override
  {
    const Heightfield *h = s.try_get<HeightfieldPool>(r);
    return h ? sizeof(Heightfield) + 64 + 2 * sizeof(double) * uint64_t(h->z.size()) : 0;
  }
  const char *key() const override
  {
    return "curves.heightfield";
  }
  void add_pool(attr::PoolStore &s) const override
  {
    s.add_pool<HeightfieldPool>(key());
  }
  bool valid(const attr::PoolStore &s, attr::PoolRef r) const override
  {
    return s.try_get<HeightfieldPool>(r) != nullptr;
  }
  util::UniquePtr<SurfaceEval> make_surface(const attr::PoolStore &s, attr::PoolRef r) const override
  {
    const Heightfield *d = s.try_get<HeightfieldPool>(r);
    if (!d) {
      return {};
    }
    return util::UniquePtr<SurfaceEval>(litestl::alloc::New<HeightfieldView>("curves::HeightfieldView", d));
  }
  /* (u, v) is the frame's xy (plan P4c D4) */
  bool implicit_pcurves() const override
  {
    return true;
  }
  /* the grid points join T(f) (plan P4c §5.4) */
  bool samples_interior() const override
  {
    return true;
  }
  /* a drape3 on this very entry lies on it by construction */
  bool structural_edge(const attr::PoolStore &s, attr::PoolRef surface, attr::PoolRef carrier, const Fn1D *,
                       int) const override
  {
    const Drape3 *d = kind_of(carrier) == &drape3_kind() ? s.try_get<Drape3Pool>(carrier) : nullptr;
    return d && d->field == surface;
  }
};

} // namespace

const KindOps &heightfield_kind()
{
  static const HeightfieldKind k;
  return k;
}

} // namespace ubertopo::curves
