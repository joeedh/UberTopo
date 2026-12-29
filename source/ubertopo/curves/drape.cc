/* drape3 (drape.h). */

#include "ubertopo/curves/drape.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <span>

#include "litestl/util/memory.h"
#include "ubertopo/curves/heightfield.h"
#include "ubertopo/curves/poly.h"

namespace ubertopo::curves {

namespace {

/* A cell's polynomial evaluated a little outside its cell (local coordinates
 * within kMaxReach of [0, 1]) is bounded by the whole-cell bound times
 * kSlack: (1 + 2^-31)^3 < 1 + 2^-20. */
constexpr double kSlack = 1 + 0x1p-20;
constexpr double kMaxReach = 0x1p-31;

double canon(double x)
{
  return x == 0 ? 0.0 : x;
}

constexpr double kBinom[7][7] = {
    {1, 0, 0, 0, 0, 0, 0},   {1, 1, 0, 0, 0, 0, 0},     {1, 2, 1, 0, 0, 0, 0},     {1, 3, 3, 1, 0, 0, 0},
    {1, 4, 6, 4, 1, 0, 0},   {1, 5, 10, 10, 5, 1, 0},   {1, 6, 15, 20, 15, 6, 1},
};

/* sign(a + t (b - a) - (o + f h)), exactly: a + t b - t a - o - f h with the
 * three products split by fma */
int seg_side(double a, double b, double t, double o, double f, double h)
{
  const double p1 = t * b, e1 = std::fma(t, b, -p1);
  const double p2 = t * a, e2 = std::fma(t, a, -p2);
  const double p3 = f * h, e3 = std::fma(f, h, -p3);
  const double x[8] = {a, p1, e1, -p2, -e2, -o, -p3, -e3};
  return detail::exact_sign(x);
}

/* The largest double t in [0, 1) at or below the crossing of a + t (b - a)
 * with line f (a strictly before it, b strictly after, in the direction of
 * travel). Bisection over the doubles' bit patterns (monotone for t >= 0),
 * seeded by the rounded quotient. */
double crossing_t(double a, double b, double o, double f, double h)
{
  const int s = b > a ? 1 : -1;
  auto g = [&](uint64_t bits) { return s * seg_side(a, b, std::bit_cast<double>(bits), o, f, h); };
  uint64_t lo = std::bit_cast<uint64_t>(0.0), hi = std::bit_cast<uint64_t>(1.0); /* g(lo) < 0 < g(hi) */
  const double t0 = ((o + f * h) - a) / (b - a);
  if (t0 > 0 && t0 < 1) {
    const uint64_t m = std::bit_cast<uint64_t>(t0);
    uint64_t step = 1;
    if (g(m) <= 0) {
      lo = m;
      while (hi - lo > step) {
        const uint64_t c = lo + step;
        if (g(c) > 0) {
          hi = c;
          break;
        }
        lo = c;
        step *= 2;
      }
    }
    else {
      hi = m;
      while (hi - lo > step) {
        const uint64_t c = hi - step;
        if (g(c) <= 0) {
          lo = c;
          break;
        }
        hi = c;
        step *= 2;
      }
    }
  }
  while (hi - lo > 1) {
    const uint64_t mid = lo + (hi - lo) / 2;
    if (g(mid) <= 0) {
      lo = mid;
    }
    else {
      hi = mid;
    }
  }
  return std::bit_cast<double>(lo);
}

/* a in the closed grid range [o, o + (n - 1) h], exactly */
bool in_range(double a, double o, double h, uint32_t n)
{
  return detail::side_of_line(a, o, 0, h) >= 0 && detail::side_of_line(a, o, double(n - 1), h) <= 0;
}

const Heightfield *field_of(const attr::PoolStore &s, attr::PoolRef r)
{
  return kind_of(r) == &heightfield_kind() ? s.try_get<HeightfieldPool>(r) : nullptr;
}

bool ends_inside(const Heightfield &f, const Drape3 &d)
{
  return in_range(d.ax, f.x0, f.h, f.nx) && in_range(d.bx, f.x0, f.h, f.nx) && in_range(d.ay, f.y0, f.h, f.ny) &&
         in_range(d.by, f.y0, f.h, f.ny);
}

/* One axis of the segment: its reported crossings of the interior grid
 * lines, in order of t, and the cell index at any t. */
struct Axis {
  util::Vector<double> xs;
  int start = 0; /* the cell at t = 0, in the direction of travel */
  int step = 0;  /* +1 or -1 per crossing */

  void build(double a, double b, double o, double h, uint32_t n, const HeightfieldView &hv, bool is_u)
  {
    const Side dir = b < a ? Side::Below : Side::Above;
    double loc;
    start = is_u ? hv.cell_u(a, dir, &loc) : hv.cell_v(a, dir, &loc);
    step = b > a ? 1 : -1;
    if (a == b) {
      return;
    }
    const double lo = std::min(a, b), hi = std::max(a, b);
    const double f0 = std::max(1.0, std::floor((lo - o) / h) - 2);
    const double f1 = std::min(double(n) - 2, std::floor((hi - o) / h) + 2);
    for (double f = f0; f <= f1; f++) {
      if (detail::side_of_line(a, o, f, h) * detail::side_of_line(b, o, f, h) < 0) {
        xs.append(crossing_t(a, b, o, f, h));
      }
    }
    if (step < 0) {
      std::reverse(xs.begin(), xs.end()); /* lines met in order of t */
    }
  }

  /* the cell holding p(t); at a reported crossing, side picks (drape.h) */
  int cell(double t, Side side) const
  {
    int k = int(std::lower_bound(xs.begin(), xs.end(), t) - xs.begin());
    if (k < xs.size() && xs[k] == t && side == Side::Above) {
      k++;
    }
    return start + step * k;
  }
};

class Drape3View final : public Curve3 {
public:
  Drape3View(const Heightfield *f, const Drape3 *d) : hf_(f), d_(*d)
  {
    const Heightfield &F = *f;
    dx_ = d_.bx - d_.ax;
    dy_ = d_.by - d_.ay;
    u_.build(d_.ax, d_.bx, F.x0, F.h, F.nx, hf_, true);
    v_.build(d_.ay, d_.by, F.y0, F.h, F.ny, hf_, false);
    for (double x : u_.xs) {
      specials_.append(x);
    }
    for (double x : v_.xs) {
      specials_.append(x);
    }
    std::sort(specials_.begin(), specials_.end());
    specials_.resize(int(std::unique(specials_.begin(), specials_.end()) - specials_.begin()));
    bounds();
  }

  Interval domain() const override
  {
    return {0, 1};
  }
  ParamKind param_kind() const override
  {
    return ParamKind::General;
  }
  void eval(double t, int n, Vec<3> *out, Side side) const override
  {
    n = std::clamp(n, 0, kMaxEvalDeriv);
    t = std::clamp(t, 0.0, 1.0);
    const double x = d_.ax + t * dx_, y = d_.ay + t * dy_;
    std::array<std::array<double, 4>, 4> P;
    hf_.cell_partials(u_.cell(t, side), v_.cell(t, side), x, y, std::min(n, 3), P);
    out[0] = Vec<3>(x, y, P[0][0]);
    if (n >= 1) {
      out[1] = Vec<3>(dx_, dy_, dx_ * P[1][0] + dy_ * P[0][1]);
    }
    for (int k = 2; k <= n; k++) {
      double z = 0;
      for (int i = std::max(0, k - 3); i <= std::min(k, 3); i++) {
        double term = kBinom[k][i] * P[i][k - i];
        for (int m = 0; m < i; m++) {
          term *= dx_;
        }
        for (int m = 0; m < k - i; m++) {
          term *= dy_;
        }
        z += term;
      }
      out[k] = Vec<3>(0.0, 0.0, z);
    }
  }
  double eval_error() const override
  {
    return e_[0];
  }
  double deriv_eval_error(int k) const override
  {
    return k >= 0 && k <= 2 ? e_[k] : INFINITY;
  }
  double deriv_bound(double t0, double t1, int k) const override
  {
    if (k < 0) {
      return INFINITY;
    }
    if (t1 < t0) {
      std::swap(t0, t1);
    }
    if (k >= 2) {
      for (double c : specials_) {
        if (c > t0 && c < t1) {
          return INFINITY; /* C1 at a crossing */
        }
      }
    }
    if (k > 6) {
      return 0; /* degree 6 on each cell */
    }
    double B[4][4];
    bounds_over(t0, t1, B, k);
    if (k == 0) {
      const ParamBox b = box(t0, t1);
      const double mx = std::max(std::fabs(b.u.lo), std::fabs(b.u.hi)),
                   my = std::max(std::fabs(b.v.lo), std::fabs(b.v.hi));
      return up(mx + my + B[0][0]);
    }
    if (k == 1) {
      return up(ax_ + ay_ + up(ax_ * B[1][0]) + up(ay_ * B[0][1]));
    }
    double s = 0;
    for (int i = std::max(0, k - 3); i <= std::min(k, 3); i++) {
      s += kBinom[k][i] * powu(ax_, i) * powu(ay_, k - i) * B[i][k - i];
    }
    return up(s * (1 + gamma_n(2 * k + 4)));
  }
  void special_params(double t0, double t1, util::Vector<SpecialParam> &out) const override
  {
    for (double c : specials_) {
      if (c >= t0 && c <= t1) {
        out.append({c, 1});
      }
    }
  }

private:
  /* x^k rounded up, for x >= 0 */
  static double powu(double x, int k)
  {
    double r = 1;
    for (int m = 0; m < k; m++) {
      r = up(r * x);
    }
    return r;
  }

  /* the xy box of p([t0, t1]), padded by the point's error and the crossing
   * gap */
  ParamBox box(double t0, double t1) const
  {
    const double x0 = d_.ax + t0 * dx_, x1 = d_.ax + t1 * dx_;
    const double y0 = d_.ay + t0 * dy_, y1 = d_.ay + t1 * dy_;
    const double px = up(ex_ + gap_), py = up(ey_ + gap_);
    return {{std::min(x0, x1) - px, std::max(x0, x1) + px}, {std::min(y0, y1) - py, std::max(y0, y1) + py}};
  }

  /* the partials with i + j = order, or every one if it is -1 */
  void bounds_over(double t0, double t1, double B[4][4], int order = -1) const
  {
    const std::span<const HeightfieldView::CellBounds> known(cells_.data(), cells_.size());
    if (order >= 0) {
      hf_.order_bounds(box(t0, t1), order, B, known);
    }
    else {
      hf_.partial_bounds(box(t0, t1), B, known);
    }
    for (int i = 0; i <= 3; i++) {
      for (int j = 0; j <= 3; j++) {
        B[i][j] = up(B[i][j] * kSlack);
      }
    }
  }

  void bounds()
  {
    const double u = kUnit;
    ax_ = up(std::fabs(dx_) * (1 + 2 * u)); /* bounds |b - a| and its rounding */
    ay_ = up(std::fabs(dy_) * (1 + 2 * u));
    /* |p~(t) - p(t)| per coordinate: d~ = (b - a)(1 + e1), t d~ (1 + e2), and
     * the sum's (1 + e3) */
    ex_ = up(gamma_n(3) * (ax_ + std::fabs(d_.ax)));
    ey_ = up(gamma_n(3) * (ay_ + std::fabs(d_.ay)));
    /* |p(t~) - crossing point| <= |t~ - t_c| |b - a| with |t~ - t_c| < 2^-53 */
    gap_ = up(0x1p-52 * (ax_ + ay_));
    const double h = hf_.entry().h;
    if (!(up(std::max(ex_, ey_) + gap_) <= kMaxReach * h)) {
      e_[0] = e_[1] = e_[2] = INFINITY; /* too far outside a cell to certify */
      return;
    }
    /* the partial bounds over every piece between crossings (each box meets
     * a few cells) */
    double prev = 0;
    util::Vector<ParamBox, 32> boxes;
    for (double c : specials_) {
      boxes.append(box(prev, c));
      prev = c;
    }
    boxes.append(box(prev, 1.0));
    hf_.known_cells(std::span<const ParamBox>(boxes.data(), boxes.size()), cells_);
    double B[4][4] = {};
    prev = 0;
    auto piece = [&](double t1) {
      double b[4][4];
      bounds_over(prev, t1, b);
      for (int i = 0; i <= 3; i++) {
        for (int j = 0; j <= 3; j++) {
          B[i][j] = std::max(B[i][j], b[i][j]);
        }
      }
      prev = t1;
    };
    for (double c : specials_) {
      piece(c);
    }
    piece(1.0);
    const double S2 = up(B[2][0] + 2 * B[1][1] + B[0][2]);
    auto pe = [&](int i, int j) { return hf_.partial_error(i, j); };

    /* k = 0: the point's error, H's, H's change over the point's error, and
     * the next cell's polynomial continued past a crossing by gap */
    e_[0] = up(ex_ + ey_ + pe(0, 0) + up(B[1][0] * ex_) + up(B[0][1] * ey_) + up(S2 * gap_ * gap_));

    /* k = 1, 2: z^(k) = sum C(k,i) dx^i dy^j H_ij. Per term: the powers of d~
     * (gamma_k) and the rounding of the product and sum (gamma_{2k+1}), on
     * |P~| <= B + pe; and |d^i d^j| times |P~_ij(p~) - H_ij(p)| <= pe_ij +
     * B_(i+1)j ex + B_i(j+1) ey */
    for (int k = 1; k <= 2; k++) {
      double z = 0;
      for (int i = 0; i <= k; i++) {
        const int j = k - i;
        const double w = up(kBinom[k][i] * powu(ax_, i) * powu(ay_, j));
        const double mag = up(B[i][j] + pe(i, j));
        const double move = up(pe(i, j) + up(B[i + 1][j] * ex_) + up(B[i][j + 1] * ey_));
        z += up(w * up(gamma_n(3 * k + 2) * mag + move));
      }
      e_[k] = up(z);
    }
    /* k = 1: d~'s own rounding in xy, and the gradient's change over the
     * crossing gap */
    e_[1] = up(e_[1] + u * (ax_ + ay_) + up(2 * S2 * gap_ * (ax_ + ay_)));
  }

  HeightfieldView hf_;
  const Drape3 &d_;
  double dx_ = 0, dy_ = 0;
  Axis u_, v_;
  util::Vector<double> specials_;
  /* The cells between the crossings: a flattening asks for the bounds of each
   * many times. Not changed after the constructor, as threads share a curve. */
  util::Vector<HeightfieldView::CellBounds> cells_;
  double ax_ = 0, ay_ = 0, ex_ = 0, ey_ = 0, gap_ = 0;
  double e_[3] = {0, 0, 0};
};

class Drape3Kind final : public KindOps {
public:
  uint64_t entry_bytes(const attr::PoolStore &s, attr::PoolRef r) const override
  {
    return pool_entry_bytes<Drape3Pool>(s, r);
  }
  const char *key() const override
  {
    return "curves.drape3";
  }
  void add_pool(attr::PoolStore &s) const override
  {
    s.add_pool<Drape3Pool>(key());
  }
  int dim(const attr::PoolStore &s, attr::PoolRef r) const override
  {
    const Drape3 *d = s.try_get<Drape3Pool>(r);
    const Heightfield *f = d ? field_of(s, d->field) : nullptr;
    return f && ends_inside(*f, *d) ? 3 : 0;
  }
  util::UniquePtr<Curve3> make3(const attr::PoolStore &s, attr::PoolRef r) const override
  {
    const Drape3 *d = s.try_get<Drape3Pool>(r);
    const Heightfield *f = d ? field_of(s, d->field) : nullptr;
    if (!f || !ends_inside(*f, *d)) {
      return {};
    }
    return util::UniquePtr<Curve3>(litestl::alloc::New<Drape3View>("curves::Drape3View", f, d));
  }
};

} // namespace

const char *Drape3::make(const attr::PoolStore &s, attr::PoolRef field, double ax, double ay, double bx, double by,
                         Drape3 &out)
{
  const Heightfield *f = field_of(s, field);
  if (!f) {
    return "drape3: the field must be a live heightfield";
  }
  if (!std::isfinite(ax) || !std::isfinite(ay) || !std::isfinite(bx) || !std::isfinite(by)) {
    return "drape3: the ends must be finite";
  }
  if (ax == bx && ay == by) {
    return "drape3: the ends must differ";
  }
  Drape3 d;
  d.field = field;
  d.ax = canon(ax);
  d.ay = canon(ay);
  d.bx = canon(bx);
  d.by = canon(by);
  if (!ends_inside(*f, d)) {
    return "drape3: the ends must lie in the heightfield's domain";
  }
  out = d;
  return nullptr;
}

void Drape3::hash_into(hash::Hasher128 &h) const
{
  h.u32(field.pool).u32(field.slot).f64_bits(ax).f64_bits(ay).f64_bits(bx).f64_bits(by);
}

bool Drape3::equal(const Drape3 &b) const
{
  auto same = [](double x, double y) { return std::bit_cast<uint64_t>(x) == std::bit_cast<uint64_t>(y); };
  return field == b.field && same(ax, b.ax) && same(ay, b.ay) && same(bx, b.bx) && same(by, b.by);
}

void Drape3::write(io::ByteWriter &w) const
{
  w.u32(field.pool);
  w.u32(field.slot);
  for (double x : {ax, ay, bx, by}) {
    w.u64(std::bit_cast<uint64_t>(x));
  }
}

bool Drape3::read(io::ByteReader &r, Drape3 &v, const attr::PoolReadLimits &)
{
  Drape3 d;
  d.field.pool = r.u32();
  d.field.slot = r.u32();
  d.ax = std::bit_cast<double>(r.u64());
  d.ay = std::bit_cast<double>(r.u64());
  d.bx = std::bit_cast<double>(r.u64());
  d.by = std::bit_cast<double>(r.u64());
  if (r.failed() || !attr::well_formed(d.field) || d.field.none()) {
    return false;
  }
  /* what make() checks without the store, canonical bytes only */
  for (double x : {d.ax, d.ay, d.bx, d.by}) {
    if (!std::isfinite(x) || std::bit_cast<uint64_t>(x) == std::bit_cast<uint64_t>(-0.0)) {
      return false;
    }
  }
  if (d.ax == d.bx && d.ay == d.by) {
    return false;
  }
  v = d;
  return true;
}

const KindOps &drape3_kind()
{
  static const Drape3Kind k;
  return k;
}

} // namespace ubertopo::curves
