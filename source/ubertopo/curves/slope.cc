/* slope3 (slope.h). */

#include "ubertopo/curves/slope.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "litestl/util/memory.h"
#include "ubertopo/curves/alignment.h"
#include "ubertopo/curves/cesaro.h"
#include "ubertopo/curves/error_bound.h"
#include "ubertopo/curves/offset.h"
#include "ubertopo/curves/road.h"

namespace ubertopo::curves {

namespace {

using detail::EB;
using detail::eb;
using detail::eb_add;
using detail::eb_mul;

/* the rules that need no store: one domain, constant g within the limit,
 * the side, the reach */
const char *check_shape(const Slope3 &d)
{
  if (d.hinge_b.empty() || d.hinge_z.empty() || d.g.empty()) {
    return "slope3: empty hinge or slope";
  }
  const double lo = d.hinge_b.lo(), hi = d.hinge_b.hi();
  for (const Fn1D *f : {&d.hinge_z, &d.g}) {
    if (f->lo() != lo || f->hi() != hi) {
      return "slope3: the hinge and the slope must share one domain";
    }
  }
  for (const Poly &p : d.g.pieces) {
    if (p.c.size() > 1) {
      return "slope3: g's pieces must be constant";
    }
    if (p.c.size() == 1 && !(std::fabs(p.c[0]) <= Slope3::kMaxSlope)) {
      return "slope3: |g| exceeds kMaxSlope";
    }
  }
  if (d.side != 1 && d.side != -1) {
    return "slope3: the side must be +1 or -1";
  }
  if (!std::isfinite(d.reach) || !(d.reach > 0)) {
    return "slope3: the reach must be finite and > 0";
  }
  return nullptr;
}

/* the reference of an entry whose domain lies inside it, else null */
const Cesaro2 *resolve(const attr::PoolStore &s, const Slope3 &d)
{
  if (kind_of(d.reference) != &cesaro2_kind()) {
    return nullptr;
  }
  const Cesaro2 *c = s.try_get<Cesaro2Pool>(d.reference);
  if (!c || check_shape(d) || !(d.hinge_b.lo() >= 0) || !(d.hinge_b.hi() <= c->length())) {
    return nullptr;
  }
  return c;
}

/* the rules that need the reference: continuity of the hinge, no fold */
const char *check_geometry(const Cesaro2 &c, const Slope3 &d)
{
  for (const Fn1D *f : {&d.hinge_b, &d.hinge_z}) {
    for (int b = 1; b < f->pieces.size(); b++) {
      if (f->continuity_at(b) < 0) {
        return "slope3: the hinge jumps at a break";
      }
    }
  }
  const double lo = d.hinge_b.lo(), hi = d.hinge_b.hi();
  Fn1D far;
  if (Fn1D::add(d.hinge_b, Fn1D::constant(double(d.side) * d.reach, lo, hi), far)) {
    return "slope3: the far edge b_h + sigma R does not form";
  }
  const Fn1D *far_c = &far;
  for (const Fn1D *w : {&d.hinge_b, far_c}) {
    Offset2 o;
    o.base = d.reference;
    o.w = *w;
    const Offset2View v(&c, &o);
    if (!v.offset_valid(lo, hi)) {
      return "slope3: the slope folds over its reach (1 - t kappa <= 0)";
    }
  }
  return nullptr;
}

const Cesaro2 *resolve_valid(const attr::PoolStore &s, const Slope3 &d)
{
  const Cesaro2 *c = resolve(s, d);
  return c && !check_geometry(*c, d) ? c : nullptr;
}

class Slope3View final : public SurfaceEval {
public:
  Slope3View(const Cesaro2 *c, const Slope3 *d) : c_(*c), d_(*d), ref_(c->evaluator())
  {
    lo_ = d_.hinge_b.lo();
    hi_ = d_.hinge_b.hi();
    sigma_ = double(d_.side);
    bounds();
  }

  Interval domain_u() const override
  {
    return {lo_, hi_};
  }
  Interval domain_v(double u, Side su) const override
  {
    u = std::clamp(u, lo_, hi_);
    const double b = d_.hinge_b.eval(u, 0, su);
    return d_.side > 0 ? Interval{b, b + d_.reach} : Interval{b - d_.reach, b};
  }

  void eval(double s, double t, int n, Vec<3> *out, Side su, Side) const override
  {
    s = std::clamp(s, lo_, hi_);
    n = std::clamp(n, 0, 2);
    Vec<2> r[4];
    ref_->eval(s, n + 1, r, su);
    /* xy: Offset2View's and road3's expression and order */
    const double x = r[0][0] - t * r[1][1], y = r[0][1] + t * r[1][0];
    const Fn1D &B = d_.hinge_b, &Z = d_.hinge_z;
    const double bh = B.eval(s, 0, su), zh = Z.eval(s, 0, su);
    const double gs = sigma_ * d_.g.eval(s, 0, su); /* exact: sigma is +-1 */
    /* 0 at the hinge, so z = zh there (slope.h) */
    out[0] = Vec<3>(x, y, zh + gs * (t - bh));
    if (n < 1) {
      return;
    }
    /* g is constant on each piece: Z_s = Z_h' - sigma g b_h', Z_t = sigma g */
    const double Zs = Z.eval(s, 1, su) - gs * B.eval(s, 1, su);
    out[1] = Vec<3>(r[1][0] - t * r[2][1], r[1][1] + t * r[2][0], Zs);
    out[2] = Vec<3>(-r[1][1], r[1][0], gs);
    if (n < 2) {
      return;
    }
    const double Zss = Z.eval(s, 2, su) - gs * B.eval(s, 2, su);
    out[3] = Vec<3>(r[2][0] - t * r[3][1], r[2][1] + t * r[3][0], Zss);
    out[4] = Vec<3>(-r[2][1], r[2][0], 0.0);
    out[5] = Vec<3>(0.0, 0.0, 0.0);
  }

  double eval_error() const override
  {
    return terms_.e0;
  }
  double deriv_eval_error(int k) const override
  {
    return k == 0 ? terms_.e0 : k == 1 ? terms_.e1 : k == 2 ? terms_.e2 : INFINITY;
  }

  double deriv_bound(const ParamBox &box, int i, int j, Side) const override
  {
    const int ord = i + j;
    if (i < 0 || j < 0 || ord > 2) {
      return INFINITY;
    }
    if (j == 2) {
      return 0; /* S is linear in t */
    }
    const double u0 = std::max(lo_, std::min(box.u.lo, box.u.hi)), u1 = std::min(hi_, std::max(box.u.lo, box.u.hi));
    const double v0 = std::min(box.v.lo, box.v.hi), v1 = std::max(box.v.lo, box.v.hi);
    if (!(u0 <= u1) || !(v0 <= v1)) {
      return INFINITY;
    }
    const Fn1D &B = d_.hinge_b, &Z = d_.hinge_z;
    auto mag = [&](const Fn1D &f, int q) { return f.range(u0, u1, q).abs_max(); };
    const double tm = std::max(std::fabs(v0), std::fabs(v1));
    const double G = mag(d_.g, 0); /* both sides of a jump */
    const Range rb = B.range(u0, u1, 0);
    const double dt = std::max(std::fabs(v1 - rb.lo), std::fabs(v0 - rb.hi)); /* |t - b_h| */
    double ph = 0, z = 0;
    if (ord == 0) {
      ph = std::fabs(c_.x0) + std::fabs(c_.y0) + c_.length() + tm;
      z = mag(Z, 0) + G * dt;
    }
    else if (i == 1 && j == 0) {
      ph = 1 + tm * ref_->deriv_bound(u0, u1, 2);
      z = mag(Z, 1) + G * mag(B, 1);
    }
    else if (i == 0 && j == 1) {
      ph = 1;
      z = G;
    }
    else if (i == 2) {
      ph = ref_->deriv_bound(u0, u1, 2) + tm * ref_->deriv_bound(u0, u1, 3);
      z = mag(Z, 2) + G * mag(B, 2);
    }
    else { /* i == 1, j == 1: Z_st = 0 on each piece of g */
      ph = ref_->deriv_bound(u0, u1, 2);
    }
    return up(std::sqrt(ph * ph + z * z) * (1 + gamma_n(16)));
  }

  void special_u(double u0, double u1, util::Vector<SpecialParam> &out) const override
  {
    util::Vector<SpecialParam> found;
    ref_->special_params(u0, u1, found);
    for (const Fn1D *f : {&d_.hinge_b, &d_.hinge_z, &d_.g}) {
      for (int b = 1; b < f->pieces.size(); b++) {
        if (f->breaks[b] >= u0 && f->breaks[b] <= u1) {
          found.append({f->breaks[b], uint8_t(std::max(0, f->continuity_at(b)))});
        }
      }
    }
    std::sort(found.begin(), found.end(), [](const SpecialParam &x, const SpecialParam &y) { return x.t < y.t; });
    for (const SpecialParam &x : found) {
      if (out.size() > 0 && out.last().t == x.t) {
        out.last().continuity = std::min(out.last().continuity, x.continuity);
        continue;
      }
      out.append(x);
    }
  }

  const detail::Slope3Terms &terms() const
  {
    return terms_;
  }

private:
  /* the certified error terms over the whole domain; each EB step mirrors
   * one step of eval */
  void bounds()
  {
    const detail::ReferenceTerms rt = detail::reference_terms(c_, *ref_);
    const Fn1D &B = d_.hinge_b, &Z = d_.hinge_z;
    double Bm[3], Be[3], Zm[3], Ze[3];
    for (int q = 0; q < 3; q++) {
      Bm[q] = B.range(lo_, hi_, q).abs_max();
      Zm[q] = Z.range(lo_, hi_, q).abs_max();
      Be[q] = up(B.eval_error(q) + (q == 0 ? B.max_jump() : 0.0));
      Ze[q] = up(Z.eval_error(q) + (q == 0 ? Z.max_jump() : 0.0));
    }
    const double R = d_.reach;
    const double tmax = up(Bm[0] + R * (1 + 2 * kUnit));
    /* value: xy as road3's (the same expression) */
    terms_.xy = up(rt.be0 + tmax * rt.be1 + std::sqrt(2.0) * gamma_n(3) * (rt.R0 + tmax));
    /* z = zh + gs (t - bh). |t - b_h| <= R inside the domain, and the
     * computed far end b~_h +- R adds a rounding and b~_h's error */
    const EB dt = eb(up(R * (1 + 2 * kUnit) + Be[0]), up(Be[0] + kUnit * (R + 2 * Be[0])));
    const EB gs = eb(d_.g.range(lo_, hi_, 0).abs_max(), d_.g.eval_error(0));
    const EB z = eb_add(eb(Zm[0], Ze[0]), eb_mul(gs, dt));
    terms_.z = z.e;
    terms_.e0 = up(terms_.xy + terms_.z);

    /* first partials: S_s = (r' + t N', Z_h' - gs b_h'), S_t = (N, gs) */
    const EB t = eb(tmax, 0);
    const EB r1 = eb(1, rt.be1), r2 = eb(rt.K2, rt.be2), r3 = eb(rt.K3, rt.be3);
    const EB Ps = eb_add(r1, eb_mul(t, r2)); /* each component */
    const EB Zs = eb_add(eb(Zm[1], Ze[1]), eb_mul(gs, eb(Bm[1], Be[1])));
    terms_.e1 = up(std::max(2 * Ps.e + Zs.e, 2 * rt.be1 + gs.e));

    /* second partials: S_ss = (r'' + t N'', Z_h'' - gs b_h''), S_st = (N', 0) */
    const EB Pss = eb_add(r2, eb_mul(t, r3));
    const EB Zss = eb_add(eb(Zm[2], Ze[2]), eb_mul(gs, eb(Bm[2], Be[2])));
    terms_.e2 = up(std::max(2 * Pss.e + Zss.e, 2 * rt.be2));
  }

  const Cesaro2 &c_;
  const Slope3 &d_;
  util::UniquePtr<Curve2> ref_;
  double lo_ = 0, hi_ = 0, sigma_ = 1;
  detail::Slope3Terms terms_;
};

class Slope3Kind final : public SurfaceKindOps {
public:
  uint64_t entry_bytes(const attr::PoolStore &s, attr::PoolRef r) const override
  {
    return pool_entry_bytes<Slope3Pool>(s, r);
  }
  const char *key() const override
  {
    return "curves.slope3";
  }
  void add_pool(attr::PoolStore &s) const override
  {
    s.add_pool<Slope3Pool>(key());
  }
  bool valid(const attr::PoolStore &s, attr::PoolRef r) const override
  {
    const Slope3 *d = s.try_get<Slope3Pool>(r);
    return d && resolve_valid(s, *d);
  }
  util::UniquePtr<SurfaceEval> make_surface(const attr::PoolStore &s, attr::PoolRef r) const override
  {
    const Slope3 *d = s.try_get<Slope3Pool>(r);
    const Cesaro2 *c = d ? resolve_valid(s, *d) : nullptr;
    if (!c) {
      return {};
    }
    return util::UniquePtr<SurfaceEval>(litestl::alloc::New<Slope3View>("curves::Slope3View", c, d));
  }
  /* the hinge's own carrier: alignment3(reference or offset2(reference,
   * b_h), Z_h), with the coedge's pcurve t = b_h (as road3's borders) */
  bool structural_edge(const attr::PoolStore &s,
                       attr::PoolRef surface,
                       attr::PoolRef carrier,
                       const Fn1D *graph,
                       int) const override
  {
    const Slope3 *d = s.try_get<Slope3Pool>(surface);
    if (!d || !graph || !d->hinge_b.equal(*graph)) {
      return false;
    }
    const Alignment3 *a = kind_of(carrier) == &alignment3_kind() ? s.try_get<Alignment3Pool>(carrier) : nullptr;
    if (!a || !d->hinge_z.equal(a->z)) {
      return false;
    }
    if (a->horizontal == d->reference) {
      return graph->is_zero();
    }
    if (kind_of(a->horizontal) != &offset2_kind()) {
      return false;
    }
    const Offset2 *o = s.try_get<Offset2Pool>(a->horizontal);
    return o && o->base == d->reference && o->w.equal(*graph);
  }
};

} // namespace

const char *Slope3::make(const attr::PoolStore &s, attr::PoolRef reference, const Fn1D &hinge_b, const Fn1D &hinge_z,
                         const Fn1D &g, int side, double reach, Slope3 &out)
{
  Slope3 d;
  d.reference = reference;
  d.hinge_b = hinge_b;
  d.hinge_z = hinge_z;
  d.g = g;
  d.side = side;
  d.reach = reach;
  if (const char *e = check_shape(d)) {
    return e;
  }
  if (kind_of(reference) != &cesaro2_kind() || !s.try_get<Cesaro2Pool>(reference)) {
    return "slope3: the reference must be a live cesaro2";
  }
  const Cesaro2 *c = resolve(s, d);
  if (!c) {
    return "slope3: the domain must lie inside the reference's";
  }
  if (const char *e = check_geometry(*c, d)) {
    return e;
  }
  out = std::move(d);
  return nullptr;
}

void Slope3::hash_into(hash::Hasher128 &h) const
{
  h.u32(reference.pool).u32(reference.slot);
  hinge_b.hash_into(h);
  hinge_z.hash_into(h);
  g.hash_into(h);
  h.i32(side).f64_bits(reach);
}

bool Slope3::equal(const Slope3 &b) const
{
  return reference == b.reference && hinge_b.equal(b.hinge_b) && hinge_z.equal(b.hinge_z) && g.equal(b.g) &&
         side == b.side && std::bit_cast<uint64_t>(reach) == std::bit_cast<uint64_t>(b.reach);
}

void Slope3::write(io::ByteWriter &w) const
{
  w.u32(reference.pool);
  w.u32(reference.slot);
  hinge_b.write(w);
  hinge_z.write(w);
  g.write(w);
  w.u32(uint32_t(side));
  w.u64(std::bit_cast<uint64_t>(reach));
}

bool Slope3::read(io::ByteReader &r, Slope3 &v, const attr::PoolReadLimits &)
{
  Slope3 d;
  d.reference.pool = r.u32();
  d.reference.slot = r.u32();
  if (r.failed() || !attr::well_formed(d.reference) || d.reference.none()) {
    return false;
  }
  if (!Fn1D::read(r, d.hinge_b) || !Fn1D::read(r, d.hinge_z) || !Fn1D::read(r, d.g)) {
    return false;
  }
  d.side = int32_t(r.u32());
  d.reach = std::bit_cast<double>(r.u64());
  if (r.failed() || check_shape(d)) {
    return false;
  }
  v = std::move(d);
  return true;
}

const KindOps &slope3_kind()
{
  static const Slope3Kind k;
  return k;
}

bool detail::slope3_terms(const attr::PoolStore &s, attr::PoolRef r, Slope3Terms &out)
{
  const Slope3 *d = s.try_get<Slope3Pool>(r);
  const Cesaro2 *c = d ? resolve_valid(s, *d) : nullptr;
  if (!c) {
    return false;
  }
  const Slope3View view(c, d);
  out = view.terms();
  return true;
}

} // namespace ubertopo::curves
