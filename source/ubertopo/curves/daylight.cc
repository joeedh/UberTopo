#include "ubertopo/curves/daylight.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ubertopo::curves {

const char *daylight_fail_name(DaylightFail f)
{
  switch (f) {
    case DaylightFail::None:
      return "none";
    case DaylightFail::NoRoot:
      return "no root within d_max";
    case DaylightFail::Tangent:
      return "the slope is tangent to the terrain";
    case DaylightFail::OffGrid:
      return "the ray leaves the heightfield";
    case DaylightFail::ShortRun:
      return "a run between switches is shorter than 2 steps";
    case DaylightFail::Fit:
      return "the fit needs too many pieces";
    case DaylightFail::Domain:
      return "the hinge and the reference don't cover one domain";
  }
  return "?";
}

namespace {

constexpr int kBisect = 64;          /* bisection steps (fixed) */
constexpr double kLeafRel = 0x1p-36; /* root isolation: the smallest interval, relative to d_max */
constexpr double kNearLeaves = 1024; /* an unresolved leaf this close before a root is its neighbour */

/* the cross-section at s */
struct Frame {
  Vec<2> r, T, N;
  double kappa = 0;
  double b = 0, db = 0, z = 0, dz = 0;
};

Frame frame_at(const DaylightSide &in, double s)
{
  Frame f;
  Vec<2> R[3];
  in.reference->eval(s, 2, R, Side::Above);
  f.r = R[0];
  f.T = R[1];
  f.N = Vec<2>(-R[1][1], R[1][0]);
  f.kappa = R[1][0] * R[2][1] - R[1][1] * R[2][0];
  f.b = in.hinge_b->eval(s, 0);
  f.db = in.hinge_b->eval(s, 1);
  f.z = in.hinge_z->eval(s, 0);
  f.dz = in.hinge_z->eval(s, 1);
  return f;
}

bool on_grid(const HeightfieldView &h, double x, double y)
{
  const Interval du = h.domain_u(), dv = h.domain_v(0, Side::Above);
  return x >= du.lo && x <= du.hi && y >= dv.lo && y <= dv.hi;
}

/* f(d) at one cross-section; *err bounds the height's rounding */
double f_at(const DaylightSide &in, const Frame &fr, double g, double d, double *err, bool *grid)
{
  const double t = fr.b + in.side * d;
  const double x = fr.r[0] + t * fr.N[0], y = fr.r[1] + t * fr.N[1];
  *grid = on_grid(*in.ground, x, y);
  double e = 0;
  const double H = in.ground->height(x, y, &e);
  *err = e;
  return fr.z + g * d - H;
}

/* H's gradient at the point of the cross-section at d */
void grad_at(const DaylightSide &in, const Frame &fr, double d, double *hu, double *hv)
{
  const double t = fr.b + in.side * d;
  Vec<3> o[3];
  in.ground->eval(fr.r[0] + t * fr.N[0], fr.r[1] + t * fr.N[1], 1, o);
  *hu = o[1][2];
  *hv = o[2][2];
}

int sgn(double x)
{
  return x > 0 ? 1 : x < 0 ? -1 : 0;
}

/* a Hermite node */
struct Node {
  double s, d, m;
};

/* the run [a, b] and its cross slope */
struct Run {
  double a, b, g;
  bool pin_a, pin_b; /* d = 0 at the end (a switch) */
};

/* c0 + c1 x + c2 x^2 + c3 x^3 evaluated at x = h exactly as Fn1D::eval
 * does at the end of its piece (one piece, the same code path) */
double end_value(const Poly &p, double s0, double s1)
{
  util::Vector<double, 2> br;
  br.append(s0);
  br.append(s1);
  util::Vector<Poly, 1> ps;
  ps.append(p);
  Fn1D f;
  if (Fn1D::make(br, ps, f)) {
    return NAN;
  }
  return f.eval(s1, 0, Side::Below);
}

class Fitter {
public:
  Fitter(const DaylightSide &in, const DaylightParams &p, DaylightFit &out) : in_(in), p_(p), out_(out) {}

  bool solve(Node &n, const Run &r)
  {
    const bool pinned = (n.s == r.a && r.pin_a) || (n.s == r.b && r.pin_b);
    if (pinned) {
      n.d = 0;
      const Frame fr = frame_at(in_, n.s);
      n.m = slope_of(fr, r.g, 0);
      return std::isfinite(n.m) || fail(DaylightFail::Tangent, n.s);
    }
    const DaylightFail f = daylight_root(in_, p_, n.s, r.g, &n.d, &n.m, &out_.work);
    return f == DaylightFail::None || fail(f, n.s);
  }

  double slope_of(const Frame &fr, double g, double d) const
  {
    double hu, hv;
    grad_at(in_, fr, d, &hu, &hv);
    const double t = fr.b + in_.side * d;
    const double fd = g - in_.side * (hu * fr.N[0] + hv * fr.N[1]);
    const double px = fr.T[0] * (1 - t * fr.kappa) + fr.db * fr.N[0];
    const double py = fr.T[1] * (1 - t * fr.kappa) + fr.db * fr.N[1];
    const double fs = fr.dz - (hu * px + hv * py);
    return -fs / fd;
  }

  bool fail(DaylightFail f, double s)
  {
    if (out_.fail == DaylightFail::None) {
      out_.fail = f;
      out_.fail_s = s;
    }
    return false;
  }

  /* the gap of the fitted d at s */
  double gap(const Run &r, double s, double d) const
  {
    const Frame fr = frame_at(in_, s);
    double e;
    bool grid;
    return std::fabs(f_at(in_, fr, r.g, d, &e, &grid));
  }

  static Poly hermite(double a0, double d1, double m0, double m1, double h)
  {
    const double del = (d1 - a0) / h;
    const double c[4] = {a0, m0, (3 * del - 2 * m0 - m1) / h, (m0 + m1 - 2 * del) / (h * h)};
    return Poly::exact(c, 4);
  }

  /* chains the pieces of a run over its nodes; the bad pieces' indices go
   * to *bad (null: none checked) */
  bool chain(const Run &r, const std::vector<Node> &nodes, util::Vector<double, 2> &br, util::Vector<Poly, 1> &ps,
             std::vector<size_t> *bad)
  {
    double a0 = nodes[0].d;
    const size_t n = nodes.size();
    for (size_t i = 0; i + 1 < n; i++) {
      double s0 = nodes[i].s, s1 = nodes[i + 1].s;
      const bool last = i + 2 == n;
      double lam = 0;
      Poly p;
      bool exact_end = false;
      if (last && r.pin_b) {
        /* a power-of-two last piece ends at 0 exactly (zero_end); else the
         * fallback, a power-of-two end piece a few ulps long */
        exact_end = zero_end(a0, nodes[i].m, nodes[i + 1].m, s0, s1, p);
        if (!exact_end) {
          lam = micro_length(s0, s1);
          if (lam > 0) {
            s1 = s1 - lam;
            end_pieces_++;
          }
        }
      }
      const double h = s1 - s0;
      if (!exact_end) {
        p = hermite(a0, nodes[i + 1].d, nodes[i].m, nodes[i + 1].m, h);
      }
      if (bad) {
        for (int j = 1; j <= 4; j++) {
          const double x = h * j / 5;
          if (gap(r, s0 + x, p.eval(x)) > p_.fit_fraction * p_.tol) {
            bad->push_back(i);
            break;
          }
        }
      }
      br.append(s0);
      ps.append(p);
      double e = end_value(p, s0, s1);
      if (!std::isfinite(e)) {
        return false;
      }
      if (lam > 0) {
        /* the power-of-two end piece takes e to 0 exactly */
        br.append(s1);
        if (e != 0) {
          const double c[2] = {e, -e / lam};
          ps.append(Poly::exact(c, 2));
        }
        else {
          ps.append(Poly::constant(0));
        }
        e = 0;
      }
      a0 = e;
    }
    return true;
  }

  /* The Hermite piece from a0 to 0 over [s0, s1], when s1 - s0 = h is a
   * power of two, with c1 moved by a few ulps so that Fn1D::eval's Horner
   * value at the end is exactly 0: there sigma = h, so the last step is
   * fl(W h + a0) with W = fl(Y + c1), and W h = -a0 is exact. False if no
   * c1 within 16 ulps does it, or h isn't a power of two. */
  static bool zero_end(double a0, double m0, double m1, double s0, double s1, Poly &out)
  {
    const double h = s1 - s0;
    int e;
    if (!(h > 0) || std::frexp(h, &e) != 0.5) {
      return false;
    }
    const Poly base = hermite(a0, 0, m0, m1, h);
    double c[4] = {0, 0, 0, 0};
    for (int k = 0; k < base.size() && k < 4; k++) {
      c[k] = base.c[k];
    }
    const double Y = (c[3] * h + c[2]) * h, W = -a0 / h;
    double c1 = W - Y;
    for (int t = 0; t < 33; t++) {
      /* c1, then its neighbours outward: +1, -1, +2, -2, ... ulps */
      double x = c1;
      const int k = (t + 1) / 2;
      for (int q = 0; q < k; q++) {
        x = std::nextafter(x, t % 2 ? INFINITY : -INFINITY);
      }
      const double cs[4] = {a0, x, c[2], c[3]};
      const Poly cand = Poly::exact(cs, 4);
      if (end_value(cand, s0, s1) == 0) {
        out = cand;
        return true;
      }
    }
    return false;
  }

  /* a power of two lambda, a few ulps of the stations, with s1 - lambda
   * exact: the Hermite piece before it ends at 0 at s1 - lambda instead of
   * s1, an error of |d'| lambda, negligible against any tol; 0 if the piece
   * is too short for one */
  static double micro_length(double s0, double s1)
  {
    const double m = std::max({std::fabs(s0), std::fabs(s1), 1.0});
    for (double lam = std::ldexp(1.0, std::ilogb(m) - 48); lam < 0x1p-20 * m; lam *= 2) {
      const double b = s1 - lam;
      if (s1 - b == lam && b > s0 && s1 - s0 > 4 * lam) {
        return lam;
      }
    }
    return 0;
  }

  /* fits one run from its initial knots, halving bad pieces */
  bool fit_run(const Run &r, std::vector<double> ks, util::Vector<double, 2> &br, util::Vector<Poly, 1> &ps)
  {
    std::vector<Node> nodes;
    for (double s : ks) {
      Node n{s, 0, 0};
      if (!solve(n, r)) {
        return false;
      }
      nodes.push_back(n);
    }
    for (;;) {
      end_pieces_ = 0;
      util::Vector<double, 2> b2;
      util::Vector<Poly, 1> p2;
      std::vector<size_t> bad;
      if (!chain(r, nodes, b2, p2, &bad)) {
        return fail(DaylightFail::Fit, r.a);
      }
      if (bad.empty()) {
        for (int i = 0; i < b2.size(); i++) {
          br.append(b2[i]);
          ps.append(p2[i]);
        }
        for (const Node &n : nodes) {
          out_.knots.append(n.s);
        }
        out_.work.pieces += nodes.size() - 1;
        out_.work.end_pieces += end_pieces_;
        return true;
      }
      std::vector<Node> next;
      for (size_t i = 0, j = 0; i < nodes.size(); i++) {
        next.push_back(nodes[i]);
        if (j < bad.size() && bad[j] == i) {
          j++;
          const double s0 = nodes[i].s, s1 = nodes[i + 1].s, mid = s0 + 0.5 * (s1 - s0);
          if (!(mid > s0 && mid < s1) || total_ + next.size() >= p_.max_pieces) {
            return fail(DaylightFail::Fit, s0);
          }
          Node n{mid, 0, 0};
          if (!solve(n, r)) {
            return false;
          }
          next.push_back(n);
          out_.work.halvings++;
        }
      }
      nodes = std::move(next);
    }
  }

  /* fits every run, with each run's knots from @p knots (within it) */
  bool fit_all(const std::vector<Run> &runs, const std::vector<double> &knots)
  {
    util::Vector<double, 2> br;
    util::Vector<Poly, 1> ps;
    out_.knots.clear();
    out_.work.pieces = 0;
    out_.work.end_pieces = 0;
    total_ = 0;
    for (const Run &r : runs) {
      std::vector<double> ks = {r.a};
      for (double k : knots) {
        if (k > r.a && k < r.b) {
          ks.push_back(k);
        }
      }
      ks.push_back(r.b);
      std::sort(ks.begin(), ks.end());
      ks.erase(std::unique(ks.begin(), ks.end()), ks.end());
      if (r.pin_b) {
        /* the last interval a power of two long (zero_end); halving keeps it so */
        const double prev = ks[ks.size() - 2];
        double lam = std::ldexp(1.0, std::ilogb(r.b - prev));
        while (lam > 0 && !(r.b - (r.b - lam) == lam && r.b - lam >= prev)) {
          lam *= 0.5;
        }
        const double q = r.b - lam;
        if (lam > 0 && q > prev) {
          ks.insert(ks.end() - 1, q);
        }
      }
      const int before = ps.size();
      if (!fit_run(r, ks, br, ps)) {
        return false;
      }
      total_ += size_t(ps.size() - before);
    }
    br.append(runs.back().b);
    /* a knot shared by two runs appears once in the knot list */
    std::sort(out_.knots.begin(), out_.knots.end());
    {
      util::Vector<double> u;
      for (int i = 0; i < out_.knots.size(); i++) {
        if (i == 0 || out_.knots[i] != out_.knots[i - 1]) {
          u.append(out_.knots[i]);
        }
      }
      out_.knots = std::move(u);
    }
    if (const char *e = Fn1D::make(br, ps, out_.d)) {
      (void)e;
      return fail(DaylightFail::Fit, runs[0].a);
    }
    util::Vector<double, 2> gb;
    util::Vector<Poly, 1> gp;
    for (const Run &r : runs) {
      gb.append(r.a);
      gp.append(Poly::constant(r.g));
    }
    gb.append(runs.back().b);
    if (Fn1D::make(gb, gp, out_.g)) {
      return fail(DaylightFail::Fit, runs[0].a);
    }
    return true;
  }

  /* the runs between the switches of out_ */
  std::vector<Run> runs() const
  {
    const double lo = in_.hinge_b->lo(), hi = in_.hinge_b->hi();
    std::vector<double> bs = {lo};
    for (double s : out_.switches) {
      bs.push_back(s);
    }
    bs.push_back(hi);
    std::vector<Run> rs;
    for (size_t i = 0; i + 1 < bs.size(); i++) {
      Run r{bs[i], bs[i + 1], 0, i > 0, i + 2 < bs.size()};
      const double mid = r.a + 0.5 * (r.b - r.a);
      r.g = daylight_delta(in_, mid) > 0 ? -1 / p_.fill_run : 1 / p_.cut_run;
      r.pin_a = r.pin_a || daylight_delta(in_, r.a) == 0;
      r.pin_b = r.pin_b || daylight_delta(in_, r.b) == 0;
      rs.push_back(r);
    }
    return rs;
  }

private:
  const DaylightSide &in_;
  const DaylightParams &p_;
  DaylightFit &out_;
  size_t total_ = 0;
  uint64_t end_pieces_ = 0;
};

bool input_ok(const DaylightSide &in)
{
  if (!in.reference || !in.hinge_b || !in.hinge_z || !in.ground || in.hinge_b->empty() || in.hinge_z->empty()) {
    return false;
  }
  const Interval rd = in.reference->domain();
  return in.hinge_b->lo() == in.hinge_z->lo() && in.hinge_b->hi() == in.hinge_z->hi() && rd.lo <= in.hinge_b->lo() &&
         in.hinge_b->hi() <= rd.hi && (in.side == 1 || in.side == -1);
}

} // namespace

double daylight_delta(const DaylightSide &in, double s)
{
  const Frame fr = frame_at(in, s);
  double e;
  bool grid;
  return f_at(in, fr, 0, 0, &e, &grid);
}

DaylightFail daylight_root(
    const DaylightSide &in, const DaylightParams &p, double s, double g, double *d, double *dd, DaylightWork *work)
{
  const Frame fr = frame_at(in, s);
  const double chunk = 0.5 * in.ground->entry().h;
  const double leaf = p.d_max * kLeafRel;
  auto f = [&](double x, double *e, bool *grid) { return f_at(in, fr, g, x, e, grid); };
  auto point = [&](double x) {
    const double t = fr.b + in.side * x;
    return Vec<2>(fr.r[0] + t * fr.N[0], fr.r[1] + t * fr.N[1]);
  };
  struct Item {
    double a, b, fa, fb, ea, eb;
  };
  double lo = -1, hi = -1; /* the bracket */
  /* the first leaf that could be neither excluded nor bracketed: next to a
   * simple root (whose neighbours a Lipschitz test can't exclude) or at a
   * grazing contact (no sign change) */
  double unresolved = -1;
  util::Vector<HeightfieldView::CellBounds> cells; /* those of the chunk, once it has been halved twice */
  for (double a = 0; a < p.d_max && lo < 0;) {
    const double b = std::min(p.d_max, a + chunk);
    double ea, eb;
    bool ga, gb;
    const double fa = f(a, &ea, &ga), fb = f(b, &eb, &gb);
    if (!ga || !gb) {
      return DaylightFail::OffGrid;
    }
    const Vec<2> from = point(a), to = point(b);
    const ParamBox whole{{std::min(from[0], to[0]), std::max(from[0], to[0])},
                         {std::min(from[1], to[1]), std::max(from[1], to[1])}};
    cells.clear();
    std::vector<Item> stack = {{a, b, fa, fb, ea, eb}};
    while (!stack.empty() && lo < 0) {
      const Item it = stack.back();
      stack.pop_back();
      if (work) {
        work->intervals++;
      }
      const Vec<2> pa = point(it.a), pb = point(it.b);
      const ParamBox box{{std::min(pa[0], pb[0]), std::max(pa[0], pb[0])},
                         {std::min(pa[1], pb[1]), std::max(pa[1], pb[1])}};
      const double w = it.b - it.a;
      if (cells.size() == 0 && w < 0.3 * (b - a)) {
        in.ground->known_cells(std::span<const ParamBox>(&whole, 1), cells);
      }
      double most[4][4];
      in.ground->order_bounds(box, 1, most, {cells.data(), size_t(cells.size())});
      const double L = up(std::fabs(g) + up(most[1][0] + most[0][1]));
      /* |f| >= |f(a)| - L (x - a) and >= |f(b)| - L (b - x): no root if
       * their sum, less the evaluation errors, beats L w */
      if (std::fabs(it.fa) + std::fabs(it.fb) - up(2 * (it.ea + it.eb)) > up(L * w * (1 + 0x1p-40))) {
        continue;
      }
      const bool change = sgn(it.fa) != sgn(it.fb) && !(it.a == 0 && it.fa == 0);
      if (w <= leaf) {
        if (change || it.fb == 0) {
          lo = it.a;
          hi = it.b;
        }
        else if (unresolved < 0) {
          unresolved = it.a;
        }
        continue;
      }
      const double m = it.a + 0.5 * w;
      double em;
      bool gm;
      const double fm = f(m, &em, &gm);
      stack.push_back({m, it.b, fm, it.fb, em, it.eb});
      stack.push_back({it.a, m, it.fa, fm, it.ea, em}); /* the left half first */
    }
    a = b;
  }
  /* an unresolved leaf far from the root found after it is a grazing
   * contact: leaves next to a simple root lie within a few leaf widths */
  if (unresolved >= 0 && (lo < 0 || lo - unresolved > kNearLeaves * leaf)) {
    return DaylightFail::Tangent;
  }
  if (lo < 0) {
    return DaylightFail::NoRoot;
  }
  if (work) {
    work->roots++;
  }
  /* bisection on the sign, a fixed number of steps */
  double e;
  bool grid;
  int slo = sgn(f(lo, &e, &grid));
  for (int i = 0; i < kBisect; i++) {
    const double m = lo + 0.5 * (hi - lo);
    if (!(m > lo && m < hi)) {
      break;
    }
    const int sm = sgn(f(m, &e, &grid));
    if (sm == 0) {
      lo = hi = m;
      break;
    }
    if (sm == slo) {
      lo = m;
    }
    else {
      hi = m;
    }
  }
  const double root = lo + 0.5 * (hi - lo);
  double hu, hv;
  grad_at(in, fr, root, &hu, &hv);
  const double fd = g - in.side * (hu * fr.N[0] + hv * fr.N[1]);
  if (!(std::fabs(fd) >= p.min_slope_gap)) {
    return DaylightFail::Tangent;
  }
  const double t = fr.b + in.side * root;
  const double px = fr.T[0] * (1 - t * fr.kappa) + fr.db * fr.N[0];
  const double py = fr.T[1] * (1 - t * fr.kappa) + fr.db * fr.N[1];
  const double fs = fr.dz - (hu * px + hv * py);
  *d = root;
  *dd = -fs / fd;
  return DaylightFail::None;
}

const char *fit_daylight(const DaylightSide &in, const DaylightParams &p, DaylightFit &out)
{
  out = DaylightFit();
  if (!input_ok(in)) {
    out.fail = DaylightFail::Domain;
    return daylight_fail_name(out.fail);
  }
  const double lo = in.hinge_b->lo(), hi = in.hinge_b->hi();
  /* switches: delta sampled every step, sign changes bisected */
  std::vector<double> ss;
  for (double s = lo;; s += p.step) {
    if (!(s < hi)) {
      ss.push_back(hi);
      break;
    }
    ss.push_back(s);
  }
  std::vector<int> sg;
  for (double s : ss) {
    sg.push_back(sgn(daylight_delta(in, s)));
  }
  for (size_t i = 0; i + 1 < ss.size(); i++) {
    if (sg[i] == 0 && i > 0) {
      out.switches.append(ss[i]);
      continue;
    }
    if (sg[i] * sg[i + 1] < 0) {
      double a = ss[i], b = ss[i + 1];
      const int sa = sg[i];
      for (int k = 0; k < kBisect; k++) {
        const double m = a + 0.5 * (b - a);
        if (!(m > a && m < b)) {
          break;
        }
        const int sm = sgn(daylight_delta(in, m));
        if (sm == 0) {
          a = b = m;
          break;
        }
        (sm == sa ? a : b) = m;
      }
      out.switches.append(a + 0.5 * (b - a));
    }
  }
  Fitter ft(in, p, out);
  const std::vector<Run> rs = ft.runs();
  for (const Run &r : rs) {
    if (!(r.b - r.a >= 2 * p.step)) {
      out.fail = DaylightFail::ShortRun;
      out.fail_s = r.a;
      return daylight_fail_name(out.fail);
    }
  }
  /* the first knots: every 4 steps of each run, evenly */
  std::vector<double> knots;
  for (const Run &r : rs) {
    const int n = std::max(1, int(std::ceil((r.b - r.a) / (4 * p.step))));
    for (int i = 1; i < n; i++) {
      knots.push_back(r.a + (r.b - r.a) * i / n);
    }
  }
  if (!ft.fit_all(rs, knots)) {
    return daylight_fail_name(out.fail);
  }
  return nullptr;
}

const char *refit_daylight(const DaylightSide &in, const DaylightParams &p, const util::Vector<double> &knots,
                           DaylightFit &fit)
{
  if (!input_ok(in)) {
    fit.fail = DaylightFail::Domain;
    return daylight_fail_name(fit.fail);
  }
  fit.fail = DaylightFail::None;
  Fitter ft(in, p, fit);
  const std::vector<Run> rs = ft.runs();
  std::vector<double> ks;
  for (double k : knots) {
    ks.push_back(k);
  }
  if (!ft.fit_all(rs, ks)) {
    return daylight_fail_name(fit.fail);
  }
  return nullptr;
}

} // namespace ubertopo::curves
