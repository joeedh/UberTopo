// 2D material point method for a viscous, nearly incompressible Newtonian fluid, tested on
// flows with known answers. No dependencies.
// The report on it is ../mpm-experiment.md.
//   g++ -O3 -march=native -fopenmp -std=c++20 mpm2d.cc -o mpm2d
//   ./mpm2d wave|poiseuille|locking|couette|mixing key=value ...     (keys: struct Opt)
// Units: domain side 1, density 1, velocity scale 1, viscosity mu = 1/Re.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <omp.h>
#include <random>
#include <string>
#include <vector>
using std::vector;
constexpr double PI = 3.14159265358979323846;

struct V2 {
  double x = 0, y = 0;
  V2 operator+(V2 b) const { return {x + b.x, y + b.y}; }
  V2 operator-(V2 b) const { return {x - b.x, y - b.y}; }
  V2 operator*(double s) const { return {x * s, y * s}; }
  V2 &operator+=(V2 b) { x += b.x, y += b.y; return *this; }
};
double dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }
double cross(V2 a, V2 b) { return a.x * b.y - a.y * b.x; }
struct M2 {
  double a = 0, b = 0, c = 0, d = 0;
  V2 operator*(V2 v) const { return {a * v.x + b * v.y, c * v.x + d * v.y}; }
  M2 operator*(M2 o) const { return {a * o.a + b * o.c, a * o.b + b * o.d, c * o.a + d * o.c, c * o.b + d * o.d}; }
  double tr() const { return a + d; }
};

struct Opt {
  int n = 32;          // cells per side
  int ppd = 2;         // particles per cell and direction
  double tol = 1e-7;   // relative residual of the conjugate-gradient solve
  double re = 0.01;    // Reynolds number, sets mu = 1/re
  double k = 1e3;      // bulk modulus in units of mu * (velocity/length)
  double jitter = 0;   // random displacement of particles, fraction of their spacing
  double cfl = 0.2;    // implicit: dt = cfl*h. Explicit: dt = cfl*h^2/(4 nu)
  int impl = 1;        // 1 backward Euler for viscosity and pressure, 0 explicit
  int bbar = 1;        // 1 dilatation averaged over each cell, 0 taken at each particle
  int apic = 0;        // 1 APIC, 0 PIC/FLIP blend
  double flip = 0;     // FLIP fraction (1 = pure FLIP, 0 = pure PIC)
  int rk2 = 1;         // 1 midpoint rule for particle positions, 0 Euler
  int wall = 1;        // couette: 1 penalty on points of the true wall, 0 velocity set at solid nodes
  double r1 = 0.2, r2 = 0.4, turns = 0.1, gamma = 1000, shift = 0;
  int periods = 8;
  int fixed = 0;       // mixing: 1 keeps the quadrature points still and moves separate tracers
  double half = 0.8;   // mixing: displacement amplitude per half period
} o;

struct Weights { int ix, iy; double wx[3], wy[3], gx[3], gy[3]; }; // quadratic B-spline

struct WallPoint { V2 x, v; double beta; }; // beta: penalty coefficient times length
struct Sim {
  int n, m;            // cells, grid nodes per side
  bool periodic, balance = false;
  double h, mu, K, dt, vol;
  vector<V2> x, v, x0;
  vector<M2> C, F;
  vector<double> J, mass, diag;
  vector<Weights> W, WW;
  vector<int> cell;
  vector<V2> vs, vg, fext, wallForce; // velocity after transfer, after solve, loads, reactions
  vector<char> fixed;                 // solid nodes and the velocity set there
  vector<V2> vfix;
  vector<WallPoint> walls;
  vector<vector<V2>> tb;              // per-thread grids
  int cgIters = 0;

  Sim(bool per) : n(o.n), periodic(per) {
    h = 1.0 / n, m = per ? n : n + 3, mu = 1 / o.re, K = o.k * mu;
    dt = o.impl ? o.cfl * h : o.cfl * h * h / (4 * mu);
    vol = h * h / (o.ppd * o.ppd);
    fixed.assign(m * m, 0), vfix.resize(m * m);
    tb.assign(omp_get_max_threads(), {});
  }
  V2 node(int i) const { double s = periodic ? 0 : 1; return {(i % m - s) * h, (i / m - s) * h}; }
  int id(int i, int j) const {
    if (periodic) i = (i % n + n) % n, j = (j % n + n) % n;
    else i = std::clamp(i + 1, 0, m - 1), j = std::clamp(j + 1, 0, m - 1);
    return j * m + i;
  }
  void seed(const std::function<bool(V2)> &inside) {
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> u(-0.5, 0.5);
    double s = h / o.ppd;
    for (int j = 0; j < n * o.ppd; j++)
      for (int i = 0; i < n * o.ppd; i++) {
        V2 p{(i + 0.5 + o.jitter * u(rng)) * s, (j + 0.5 + o.jitter * u(rng)) * s};
        if (inside(p)) x.push_back(p);
      }
    x0 = x, v.resize(x.size()), C.resize(x.size()), J.assign(x.size(), 1);
    F.assign(x.size(), {1, 0, 0, 1}), W.resize(x.size()), cell.resize(x.size());
  }
  Weights weights(V2 p) const {
    Weights w;
    double gx = p.x / h, gy = p.y / h;
    w.ix = (int)std::floor(gx - 0.5), w.iy = (int)std::floor(gy - 0.5);
    auto f = [&](double d, double *q, double *g) {
      q[0] = 0.5 * (1.5 - d) * (1.5 - d), q[1] = 0.75 - (d - 1) * (d - 1), q[2] = 0.5 * (d - 0.5) * (d - 0.5);
      g[0] = (d - 1.5) / h, g[1] = -2 * (d - 1) / h, g[2] = (d - 0.5) / h;
    };
    f(gx - w.ix, w.wx, w.gx), f(gy - w.iy, w.wy, w.gy);
    return w;
  }
  template <class Fn> void each(const Weights &w, Fn fn) const { // fn(node, weight, gradient)
    for (int b = 0; b < 3; b++)
      for (int a = 0; a < 3; a++)
        fn(id(w.ix + a, w.iy + b), w.wx[a] * w.wy[b], V2{w.gx[a] * w.wy[b], w.wx[a] * w.gy[b]});
  }
  template <class Fn> void scatter(vector<V2> &out, size_t count, Fn fn) { // parallel sum onto the grid
#pragma omp parallel
    {
      auto &t = tb[omp_get_thread_num()];
      t.assign(m * m, {});
#pragma omp for
      for (long p = 0; p < (long)count; p++) fn(p, t);
    }
    for (auto &t : tb)
      if (!t.empty())
        for (int i = 0; i < m * m; i++) out[i] += t[i];
  }
  V2 at(const Weights &w, const vector<V2> &g) const {
    V2 r;
    each(w, [&](int i, double q, V2) { r += g[i] * q; });
    return r;
  }
  M2 grad(const Weights &w, const vector<V2> &g) const {
    M2 L;
    each(w, [&](int i, double, V2 d) { L.a += g[i].x * d.x, L.b += g[i].x * d.y, L.c += g[i].y * d.x, L.d += g[i].y * d.y; });
    return L;
  }
  vector<double> dilatation(vector<double> d) const { // cell averages if o.bbar
    if (!o.bbar) return d;
    vector<double> s(n * n), c(n * n);
    for (size_t p = 0; p < d.size(); p++) s[cell[p]] += d[p], c[cell[p]] += 1;
    for (size_t p = 0; p < d.size(); p++) d[p] = s[cell[p]] / c[cell[p]];
    return d;
  }
  // out = internal force of velocity field g; `state` adds the pressure stored in J
  void internal(const vector<V2> &g, vector<V2> &out, bool viscous, bool state) {
    vector<M2> L(x.size());
    vector<double> d(x.size());
#pragma omp parallel for
    for (long p = 0; p < (long)x.size(); p++) {
      if (viscous) L[p] = grad(W[p], g);
      d[p] = K * dt * L[p].tr() + (state ? K * (J[p] - 1) : 0);
    }
    d = dilatation(d);
    out.assign(m * m, {});
    scatter(out, x.size(), [&](long p, vector<V2> &t) {
      double e = 0.5 * L[p].tr(), s = mu * (L[p].b + L[p].c);
      double sx = 2 * mu * (L[p].a - e) + d[p], sy = 2 * mu * (L[p].d - e) + d[p];
      each(W[p], [&](int i, double, V2 q) { t[i] += V2{sx * q.x + s * q.y, s * q.x + sy * q.y} * vol; });
    });
    if (viscous && !walls.empty())
      scatter(out, walls.size(), [&](long q, vector<V2> &t) {
        V2 u = at(WW[q], g) * walls[q].beta;
        each(WW[q], [&](int i, double w, V2) { t[i] += u * w; });
      });
  }
  void step(const std::function<V2(V2)> &force) {
    const long np = x.size();
#pragma omp parallel for
    for (long p = 0; p < np; p++) {
      W[p] = weights(x[p]);
      cell[p] = std::clamp((int)(x[p].y / h), 0, n - 1) * n + std::clamp((int)(x[p].x / h), 0, n - 1);
    }
    vector<V2> md(m * m);
    vs.assign(m * m, {}), fext.assign(m * m, {}), mass.assign(m * m, 0), diag.assign(m * m, 0);
    scatter(vs, np, [&](long p, vector<V2> &t) {
      each(W[p], [&](int i, double w, V2) {
        V2 a = v[p];
        if (o.apic) { // offset to the node before periodic wrapping
          V2 r = node(i) - x[p];
          if (periodic) r.x -= std::round(r.x), r.y -= std::round(r.y);
          a += C[p] * r;
        }
        t[i] += a * (w * vol);
      });
    });
    scatter(md, np, [&](long p, vector<V2> &t) {
      each(W[p], [&](int i, double w, V2 g) { t[i] += V2{w * vol, vol * dot(g, g) * (1.5 * mu + (o.bbar ? 0.3 : 1) * K * dt)}; });
    });
    scatter(fext, np, [&](long p, vector<V2> &t) { V2 f = force(x[p]) * vol; each(W[p], [&](int i, double w, V2) { t[i] += f * w; }); });
    WW.resize(walls.size());
    for (size_t q = 0; q < walls.size(); q++) {
      WW[q] = weights(walls[q].x);
      each(WW[q], [&](int i, double w, V2) { fext[i] += walls[q].v * (w * walls[q].beta), md[i].y += w * walls[q].beta; });
    }
    if (balance) { // nothing holds a periodic box, so remove the net load that uneven particles leave
      V2 f, q;
      for (int i = 0; i < m * m; i++) f += fext[i], q += md[i];
      for (int i = 0; i < m * m; i++) fext[i] += f * (-md[i].x / q.x);
    }
    for (int i = 0; i < m * m; i++) {
      mass[i] = md[i].x, diag[i] = md[i].x + dt * md[i].y;
      vs[i] = mass[i] > 1e-14 ? vs[i] * (1 / mass[i]) : V2{};
    }
    vector<V2> Av, p0;
    internal(vs, p0, false, true);
    vg = vs;
    for (int i = 0; i < m * m; i++) if (fixed[i]) vg[i] = vfix[i];
    if (o.impl) solve(p0);
    else {
      internal(vs, Av, true, true);
      for (int i = 0; i < m * m; i++)
        if (!fixed[i] && mass[i] > 1e-14) vg[i] = vs[i] + (fext[i] - Av[i]) * (dt / mass[i]);
    }
    if (std::any_of(fixed.begin(), fixed.end(), [](char c) { return c; })) { // reactions at solid nodes
      internal(vg, Av, true, true);
      wallForce.assign(m * m, {});
      for (int i = 0; i < m * m; i++)
        if (fixed[i]) wallForce[i] = (vg[i] - vs[i]) * (mass[i] / dt) + Av[i] - fext[i];
    }
    vector<double> d(np);
    for (long p = 0; p < np; p++) d[p] = grad(W[p], vg).tr();
    d = dilatation(d);
#pragma omp parallel for
    for (long p = 0; p < np; p++) {
      V2 pic = at(W[p], vg);
      v[p] = o.apic ? pic : pic * (1 - o.flip) + (v[p] + pic - at(W[p], vs)) * o.flip;
      if (o.apic) {
        M2 B;
        each(W[p], [&](int i, double w, V2) {
          V2 q = node(i) - x[p], u = vg[i] * (w * 4 / (h * h));
          if (periodic) q.x -= std::round(q.x), q.y -= std::round(q.y);
          B.a += u.x * q.x, B.b += u.x * q.y, B.c += u.y * q.x, B.d += u.y * q.y;
        });
        C[p] = B;
      }
      advect(x[p], F[p]);
      J[p] *= 1 + dt * d[p];
    }
  }
  void advect(V2 &q, M2 &f) const { // move a point and its deformation gradient with the grid velocity
    Weights w = weights(q);
    if (o.rk2) w = weights(q + at(w, vg) * (0.5 * dt));
    M2 L = grad(w, vg), S = L * L;
    double t = dt * dt / 2;
    f = M2{1 + dt * L.a + t * S.a, dt * L.b + t * S.b, dt * L.c + t * S.c, 1 + dt * L.d + t * S.d} * f;
    q += at(w, vg) * dt;
    if (periodic) q.x -= std::floor(q.x), q.y -= std::floor(q.y);
  }
  void solve(const vector<V2> &p0) { // (M + dt A) v = M vs + dt (f - p0), Jacobi-preconditioned CG
    const int N = m * m;
    vector<V2> r(N), z(N), s(N), q(N), Av;
    auto free = [&](int i) { return !fixed[i] && diag[i] > 1e-14; };
    auto apply = [&](const vector<V2> &a, vector<V2> &out) {
      internal(a, Av, true, false);
      for (int i = 0; i < N; i++) out[i] = free(i) ? a[i] * mass[i] + Av[i] * dt : V2{};
    };
    apply(vg, q);
    double rz = 0;
    for (int i = 0; i < N; i++) {
      if (!free(i)) continue;
      r[i] = vs[i] * mass[i] + (fext[i] - p0[i]) * dt - q[i];
      z[i] = r[i] * (1 / diag[i]), s[i] = z[i], rz += dot(r[i], z[i]);
    }
    const double b2 = rz;
    for (int it = 0; it < 20000 && rz > o.tol * o.tol * b2 && rz > 1e-26; it++, cgIters++) {
      apply(s, q);
      double sq = 0, rz2 = 0;
      for (int i = 0; i < N; i++) sq += dot(s[i], q[i]);
      double a = rz / sq;
      for (int i = 0; i < N; i++) if (free(i)) vg[i] += s[i] * a, r[i] += q[i] * -a, z[i] = r[i] * (1 / diag[i]), rz2 += dot(r[i], z[i]);
      for (int i = 0; i < N; i++) s[i] = z[i] + s[i] * (rz2 / rz);
      rz = rz2;
    }
  }
  void occupancy(int &empty, int &most, double &spread) const { // how evenly particles still fill the cells
    vector<int> c(n * n);
    for (V2 p : x) c[std::clamp((int)(p.y / h), 0, n - 1) * n + std::clamp((int)(p.x / h), 0, n - 1)]++;
    empty = 0, most = 0, spread = 0;
    for (int k : c) empty += k == 0, most = std::max(most, k), spread += std::pow(k - o.ppd * o.ppd, 2);
    spread = std::sqrt(spread / c.size()) / (o.ppd * o.ppd);
  }
};

void wave() { // decay of a shear wave: effective viscosity of the scheme
  Sim s(true);
  s.seed([](V2) { return true; });
  const double k = 2 * PI, T = 1 / (s.mu * k * k);
  if (o.impl) s.dt = o.cfl * s.h * s.h / (4 * s.mu); // same meaning of cfl for both schemes here
  for (size_t p = 0; p < s.x.size(); p++) s.v[p] = {std::sin(k * s.x[p].y), 0}, s.C[p].b = k * std::cos(k * s.x[p].y);
  auto amp = [&] { double a = 0, b = 0; for (size_t p = 0; p < s.x.size(); p++) { double q = std::sin(k * s.x[p].y); a += q * s.v[p].x, b += q * q; } return a / b; };
  int steps = std::max(4, (int)std::ceil(T / s.dt)), skip = std::max(1, steps / 5);
  double a0 = 0;
  for (int i = 0; i < steps + skip; i++) { if (i == skip) a0 = amp(); s.step([](V2) { return V2{}; }); }
  double nu = -std::log(amp() / a0) / (steps * s.dt * k * k);
  printf("n=%d ppc=%d cfl=%g extra viscosity %+.4f of the real one\n", s.n, o.ppd * o.ppd, o.cfl, nu / s.mu - 1);
}

void poiseuille() { // channel of width 1/2 between solid nodes; steady flow rate and peak
  Sim s(true);
  const double H = 0.5, lo = 0.25 + o.shift * s.h, hi = lo + H, g = 8 * s.mu / (H * H);
  s.seed([&](V2 p) { return p.y > lo && p.y < hi; });
  for (int i = 0; i < s.m * s.m; i++) s.fixed[i] = s.node(i).y < lo + 1e-9 || s.node(i).y > hi - 1e-9;
  double T = 2 * H * H / s.mu;
  if (o.impl) s.dt = T / 200;
  int steps = std::ceil(T / s.dt);
  for (int i = 0; i < steps; i++) s.step([&](V2) { return V2{g, 0}; });
  double e = 0, q = 0, qe = 0;
  for (size_t p = 0; p < s.x.size(); p++) {
    double y = (s.x[p].y - lo) / H, ex = 4 * y * (1 - y), u = s.at(s.weights(s.x[p]), s.vg).x;
    e += (u - ex) * (u - ex), q += u, qe += ex;
  }
  printf("n=%d cells across=%g ppc=%d steps=%d L2 velocity error %.4f, flow rate %+.4f\n", s.n, H / s.h, o.ppd * o.ppd, steps, std::sqrt(e / s.x.size()), q / qe - 1);
}

void locking() { // steady Taylor-Green cells held by a body force; the exact pressure is zero
  Sim s(true);
  s.balance = true;
  s.seed([](V2) { return true; });
  const double k = 2 * PI;
  auto ex = [&](V2 x) { return V2{std::sin(k * x.x) * std::cos(k * x.y), -std::cos(k * x.x) * std::sin(k * x.y)}; };
  int steps = std::ceil(o.turns / s.dt);
  for (int i = 0; i < steps; i++) s.step([&](V2 x) { return ex(x) * (2 * s.mu * k * k); });
  double a = 0, b = 0, e = 0, pr = 0;
  vector<double> P(s.J.size());
  for (size_t p = 0; p < P.size(); p++) P[p] = s.K * (s.J[p] - 1);
  P = s.dilatation(P);
  for (size_t p = 0; p < P.size(); p++) {
    V2 u = s.at(s.weights(s.x[p]), s.vg), q = ex(s.x[p]);
    a += dot(u, q), b += dot(q, q), e += dot(u - q, u - q), pr += P[p] * P[p];
  }
  printf("n=%d ppc=%d K=%g bbar=%d steps=%d amplitude %+.4f, L2 velocity error %.4f, rms pressure %.3g mu U/L, CG its/step %.0f\n",
         s.n, o.ppd * o.ppd, o.k, o.bbar, steps, a / b - 1, std::sqrt(e / b), std::sqrt(pr / P.size()) / s.mu, double(s.cgIters) / steps);
}

void couette() { // inner cylinder turns, outer one stands: velocity profile and torque
  Sim s(false);
  const V2 c{0.5 + o.shift * s.h, 0.5 + 0.37 * o.shift * s.h};
  const double a = o.r1, b = o.r2, w = 1 / a, A = -w * a * a / (b * b - a * a), B = w * a * a * b * b / (b * b - a * a);
  auto rad = [&](V2 p) { return std::sqrt(dot(p - c, p - c)); };
  s.seed([&](V2 p) { return rad(p) > a && rad(p) < b; });
  if (o.wall) {
    for (int k = 0; k < 2; k++) {
      double R = k ? b : a;
      int cnt = std::ceil(2 * PI * R / (s.h / 3));
      for (int q = 0; q < cnt; q++) {
        V2 r{R * std::cos(2 * PI * q / cnt), R * std::sin(2 * PI * q / cnt)};
        s.walls.push_back({c + r, k ? V2{} : V2{-r.y * w, r.x * w}, o.gamma * s.mu / s.h * 2 * PI * R / cnt});
      }
    }
  } else
    for (int i = 0; i < s.m * s.m; i++) {
      V2 r = s.node(i) - c;
      s.fixed[i] = rad(s.node(i)) <= a || rad(s.node(i)) >= b;
      s.vfix[i] = rad(s.node(i)) <= a ? V2{-r.y * w, r.x * w} : V2{};
    }
  const double exact = 4 * PI * s.mu * w * a * a * b * b / (b * b - a * a), T = o.turns * 2 * PI / w;
  int steps = std::max(3, (int)std::ceil(T / s.dt)), report = 1;
  for (int i = 1; i <= steps; i++) {
    s.step([](V2) { return V2{}; });
    for (V2 &p : s.x) { double r = rad(p), q = std::clamp(r, a, b); p = c + (p - c) * (q / r); }
    if (i != steps && i != report) continue;
    if (i == report) report = std::max(3, report * 4);
    double tq = 0, e = 0, e0 = 0;
    if (o.wall) { for (size_t q = 0; q < s.walls.size() ; q++) if (rad(s.walls[q].x) < 0.5 * (a + b)) tq += cross(s.walls[q].x - c, (s.walls[q].v - s.at(s.WW[q], s.vg)) * s.walls[q].beta); }
    else for (int k = 0; k < s.m * s.m; k++) if (rad(s.node(k)) <= a) tq += cross(s.node(k) - c, s.wallForce[k]);
    for (size_t p = 0; p < s.x.size(); p++) {
      V2 r = s.x[p] - c; double R = std::max(rad(s.x[p]), 1e-9), ex = A * R + B / R, vt = cross(r, s.at(s.weights(s.x[p]), s.vg)) / R;
      e += (vt - ex) * (vt - ex), e0 += ex * ex;
    }
    printf("n=%d gap=%.3g cells ppc=%d wall=%d turns=%.3g torque %+.4f, L2 velocity error %.4f, CG its/step %.0f\n", s.n,
           (b - a) / s.h, o.ppd * o.ppd, o.wall, i * s.dt * w / (2 * PI), tq / exact - 1, std::sqrt(e / e0), double(s.cgIters) / i);
  }
}

void mixing() { // sine flow: shear in x and y by turns, chaotic, with a closed-form particle map
  Sim s(true);
  s.balance = true;
  s.seed([](V2) { return true; });
  const double k = 2 * PI, H = o.half;
  int sub = std::ceil(H / s.dt);
  s.dt = H / sub;
  vector<V2> X = s.x, tx = s.x; // exact particles; tracers for o.fixed
  vector<M2> G = s.F, tF = s.F;
  auto wrap = [](double a) { return a - std::floor(a); };
  auto lam = [](const M2 &f) { double t = f.a * f.a + f.b * f.b + f.c * f.c + f.d * f.d, q = f.a * f.d - f.b * f.c; return 0.5 * std::log(0.5 * (t + std::sqrt(std::max(0.0, t * t - 4 * q * q)))); };
  auto seg = [&](const vector<V2> &P) { // intensity of segregation on 16 x 16 boxes
    vector<double> c(256), w(256);
    for (size_t p = 0; p < P.size(); p++) { int q = std::min(15, int(P[p].y * 16)) * 16 + std::min(15, int(P[p].x * 16)); c[q] += s.x0[p].x < 0.5, w[q] += 1; }
    double r = 0, t = 0;
    for (int q = 0; q < 256; q++) if (w[q]) r += w[q] * std::pow(c[q] / w[q] - 0.5, 2), t += w[q];
    return r / t / 0.25;
  };
  for (int P = 1; P <= o.periods; P++) {
    for (int half = 0; half < 2; half++) {
      for (int i = 0; i < sub; i++) {
        s.step([&](V2 x) { return half ? V2{0, s.mu * k * k * std::sin(k * x.x)} : V2{s.mu * k * k * std::sin(k * x.y), 0}; });
        if (!o.fixed) continue;
        for (size_t p = 0; p < tx.size(); p++) s.advect(tx[p], tF[p]);
        s.x = s.x0;
      }
      for (size_t p = 0; p < X.size(); p++) {
        if (half) G[p] = M2{1, 0, H * k * std::cos(k * X[p].x), 1} * G[p], X[p].y = wrap(X[p].y + H * std::sin(k * X[p].x));
        else G[p] = M2{1, H * k * std::cos(k * X[p].y), 0, 1} * G[p], X[p].x = wrap(X[p].x + H * std::sin(k * X[p].y));
      }
    }
    if (o.fixed) s.x = tx, s.F = tF; // for the measurements below
    double e = 0, l = 0, le = 0, dj = 0; int em, mo; double sp;
    for (size_t p = 0; p < X.size(); p++) {
      V2 d = s.x[p] - X[p]; d.x -= std::round(d.x), d.y -= std::round(d.y);
      e += dot(d, d), l += lam(s.F[p]), le += lam(G[p]);
      dj += std::abs(s.F[p].a * s.F[p].d - s.F[p].b * s.F[p].c - 1);
    }
    s.occupancy(em, mo, sp);
    double np = X.size();
    printf("n=%d ppc=%d period %d: rms position error %.4f, mean log stretch %.4f (exact %.4f), segregation %.4f (exact %.4f), mean |det F-1| %.2g, count spread %.2f, empty cells %.2f%%, most %d, CG its/step %.0f\n",
           s.n, o.ppd * o.ppd, P, std::sqrt(e / np), l / np, le / np, seg(s.x), seg(X), dj / np, sp, 100.0 * em / (s.n * s.n), mo, double(s.cgIters) / (2 * sub * P));
    if (o.fixed) s.x = s.x0;
  }
}

int main(int argc, char **argv) {
  for (int i = 2; i < argc; i++) {
    std::string a = argv[i]; size_t q = a.find('=');
    std::string k = a.substr(0, q); double v = atof(a.c_str() + q + 1);
    bool ok = false;
#define KEY(f) if (k == #f) o.f = v, ok = true;
    KEY(n) KEY(ppd) KEY(tol) KEY(re) KEY(k) KEY(jitter) KEY(cfl) KEY(impl) KEY(bbar) KEY(apic) KEY(flip) KEY(rk2) KEY(wall) KEY(r1) KEY(r2) KEY(turns) KEY(gamma) KEY(shift) KEY(periods) KEY(half) KEY(fixed)
    if (!ok) { fprintf(stderr, "unknown key %s\n", k.c_str()); return 1; }
  }
  std::string t = argc > 1 ? argv[1] : "";
  if (t == "wave") wave();
  else if (t == "poiseuille") poiseuille();
  else if (t == "locking") locking();
  else if (t == "couette") couette();
  else if (t == "mixing") mixing();
  else return fprintf(stderr, "tests: wave poiseuille locking couette mixing\n"), 1;
}
