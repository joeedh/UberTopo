/* Embedding layer, surface part (plan P4b §4.2, P4c §5.6): surfaced faces
 * and their coedges' pcurves.
 *
 * Per face, in order (a failure skips the later checks of that face):
 *  1. SurfaceKind, PcurveKind, PcurveRange: refs, kinds and domains. Pcurves
 *     come from coedge_pcurve: stored on road3 and slope3, implicit (the
 *     edge's xy, .c.pcurve NONE) on a heightfield;
 *     HeightfieldFace (a heightfield face first): projected along z, or
 *     planar with z as its axis, and every vertex inside the grid;
 *  2. SurfaceLink: the one piece in v (road3 link) holding every pcurve;
 *  3. PcurveVertex: S(pcurve) at each coedge end against its vertex; on a
 *     heightfield, SurfaceGap: each vertex against H at its xy;
 *  4. PcurveDeviation: the edge against S(pcurve) along its whole range,
 *     structurally where the kind says so (road3 borders, the slope3 hinge,
 *     a drape3 on the face's own heightfield), else by a second-order bound;
 *     on a heightfield the failure is SurfaceGap, on the edge;
 *  5. SurfaceOrientation: Reversed against the surface normal.
 *
 * Tolerances follow P4a's endpoint rule (curve_geom.h): certified evaluation
 * errors, sqrt(3) rounding_C of stored points, curve_tol, and a relative
 * allowance for the distance's own rounding. */

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>
#include <vector>

#include "ubertopo/curves/pcurve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/topo/coedge_pcurve.h"
#include "ubertopo/topo/curve_geom.h"
#include "ubertopo/topo/geom_store.h"
#include "ubertopo/topo/radial.h"
#include "ubertopo/topo/validate.h"

namespace ubertopo::topo {

namespace util = litestl::util;
using ident::ElemKind;
using VC = ValidateCode;
using CSide = curves::Side;
using curves::Vec;

namespace {

constexpr double kSqrt3Up = 1.7320508075688774; /* > sqrt(3) */
constexpr double kSlack = 0x1p-49;              /* the distance's own rounding (as on_carrier) */
constexpr int kMaxSubranges = 1 << 12;          /* per coedge (§4.2) */
constexpr int kMaxLinkPieces = 1 << 8;          /* per coedge and link */

double norm3(const Vec<3> &v)
{
  return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

bool within(double d, double tol)
{
  return std::isfinite(d) && d * (1 - kSlack) <= tol * (1 + kSlack);
}

CSide flip(CSide s)
{
  return s == CSide::Above ? CSide::Below : CSide::Above;
}

/* one coedge of a surfaced face, its kind and range checked */
struct PRec {
  CoedgeRef c;
  EdgeRef e;
  bool curved = false;
  double t0 = 0, t1 = 1; /* the edge's parameter at vs[0] and vs[1] */
  util::UniquePtr<curves::Curve3> carrier;
  CoedgePcurve pc;

  double lo() const
  {
    return std::min(t0, t1);
  }
  double hi() const
  {
    return std::max(t0, t1);
  }
  /* the side of u that the side of lambda maps to */
  CSide u_side(CSide s) const
  {
    return pc.segment && pc.segment->p[2] < pc.segment->p[0] ? flip(s) : s;
  }
};

/* S's first-order bound over a box, on one piece: |S(x) - S(y)| <= grad |x - y|_inf */
double grad_bound(const curves::SurfaceEval &ev, const curves::ParamBox &box, int piece)
{
  return curves::up(ev.deriv_bound_piece(box, 1, 0, piece) + ev.deriv_bound_piece(box, 0, 1, piece));
}

/* m * w where a zero weight adds nothing, even against an infinite bound
 * (deriv_bound is +inf on a box at a break; a zero pcurve error makes the
 * box a point, and inf * 0 would be NaN) */
double weighted(double m, double w)
{
  return w == 0 ? 0.0 : m * w;
}

/* the pcurve point at lambda (one-sided) */
void pcurve_at(const PRec &r, double lam, CSide side, double &u, double &v)
{
  Vec<2> q;
  r.pc.eval->eval(lam, 0, &q, side);
  u = q[0];
  v = q[1];
}

template <geom::CoordType C> struct FaceCheck {
  const Complex<C> &k;
  ValidationReport &rep;
  const attr::PoolStore &st;
  double curve_tol;

  /* the edge's point at lambda: its carrier, or the chord from vs[0] to vs[1] */
  Vec<3> edge_point(const PRec &r, double lam, CSide side) const
  {
    if (r.curved) {
      Vec<3> x;
      r.carrier->eval(lam, 0, &x, side);
      return x;
    }
    const auto vs = k.edge_verts(r.e);
    const auto p0 = geom::to_double3<C>(k.pos(vs[0])), p1 = geom::to_double3<C>(k.pos(vs[1]));
    return Vec<3>(p0[0] + lam * (p1[0] - p0[0]), p0[1] + lam * (p1[1] - p0[1]), p0[2] + lam * (p1[2] - p0[2]));
  }
  /* the error of edge_point */
  double edge_error(const PRec &r) const
  {
    if (r.curved) {
      return r.carrier->eval_error();
    }
    const auto vs = k.edge_verts(r.e);
    const auto p0 = geom::to_double3<C>(k.pos(vs[0])), p1 = geom::to_double3<C>(k.pos(vs[1]));
    double m = 0;
    for (int i = 0; i < 3; i++) {
      m = std::max(m, std::fabs(p0[i]) + std::fabs(p1[i]));
    }
    return curves::up(kSqrt3Up * curves::gamma_n(4) * m);
  }

  /* 1. kinds and ranges; false if the face can't be checked further */
  bool gather(FaceRef f, const curves::SurfaceEval &ev, const curves::SurfaceKindOps &ops, std::vector<PRec> &out)
  {
    const auto &curve = k.edges.template get<".e.curve">();
    const auto &range = k.edges.template get<".e.range">();
    const curves::Interval du = ev.domain_u();
    bool ok = true;
    k.for_each_loop(f, [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) {
        PRec r;
        r.c = c;
        r.e = k.edge_of(c);
        r.curved = !curve[r.e.i].none();
        const PcurveRead got = coedge_pcurve(k, c, ops, r.pc);
        if (got != PcurveRead::Ok) {
          if (got == PcurveRead::Kind) {
            rep.add(VC::PcurveKind, ElemKind::Coedge, c.i);
          }
          else if (got == PcurveRead::Degenerate) {
            rep.add(VC::SurfaceGap, ElemKind::Edge, r.e.i); /* a vertical edge */
          }
          /* Carrier: validate_curves' report */
          ok = false;
          return;
        }
        if (r.curved) {
          r.t0 = range[r.e.i][0];
          r.t1 = range[r.e.i][1];
          r.carrier = edge_carrier(st, curve[r.e.i], r.t0, r.t1);
          if (!r.carrier) {
            ok = false; /* validate_curves' report */
            return;
          }
        }
        const curves::Interval dg = r.pc.eval->domain();
        bool in_u = true;
        if (r.pc.implicit) {
          if (r.curved) {
            /* the edge's xy where the surface and its bounds are defined: the
             * domain and its margin (the box's own padding puts an edge on the
             * grid's boundary a little outside the grid). The vertices are
             * inside the grid (heightfield_face_ok), and a chord between them
             * stays inside. */
            const curves::Box<2> bx = curves::bounds(*r.pc.eval, r.lo(), r.hi());
            const curves::Interval dv = ev.domain_v(du.lo);
            const double m = ev.margin();
            in_u = bx.lo[0] >= du.lo - m && bx.hi[0] <= du.hi + m && bx.lo[1] >= dv.lo - m && bx.hi[1] <= dv.hi + m;
          }
        }
        else if (r.pc.graph) {
          in_u = r.lo() >= du.lo && r.hi() <= du.hi;
        }
        else {
          const double *p = r.pc.segment->p;
          in_u = p[0] >= du.lo && p[0] <= du.hi && p[2] >= du.lo && p[2] <= du.hi;
        }
        if (!(r.lo() >= dg.lo && r.hi() <= dg.hi) || !in_u) {
          rep.add(VC::PcurveRange, ElemKind::Coedge, c.i);
          ok = false;
          return;
        }
        out.push_back(std::move(r));
      });
    });
    return ok;
  }

  /* 1b. a heightfield face (plan P4c §5.2): projected along z, or planar
   * with z as its axis, and every vertex inside the grid */
  bool heightfield_face_ok(FaceRef f, const curves::SurfaceEval &ev, Skeleton<C> &sk) const
  {
    const curves::Interval du = ev.domain_u();
    bool ok = true;
    k.for_each_loop(f, [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) {
        const auto p = geom::to_double3<C>(k.pos(k.start_vert(c)));
        const curves::Interval dv = ev.domain_v(p[0]);
        if (!(p[0] >= du.lo && p[0] <= du.hi && p[1] >= dv.lo && p[1] <= dv.hi)) {
          ok = false;
        }
      });
    });
    if (!ok) {
      return false;
    }
    const int axis = k.face_proj_axis(f);
    if (axis >= 0 && axis <= 2) {
      return axis == 2;
    }
    FacePoints<C> fp;
    if (!fp.gather(k, f, sk)) {
      return true; /* the combinatorial layer's report */
    }
    return face_frame<C>(fp.view()).axis == 2;
  }

  /* 3b. each vertex of a face with implicit pcurves against S at its own
   * xy (u, v = x, y): the vertical gap to H. Reports SurfaceGap per vertex. */
  bool vertex_gaps_ok(FaceRef f, const curves::SurfaceEval &ev, int link) const
  {
    bool ok = true;
    k.for_each_loop(f, [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) {
        const VertRef v = k.start_vert(c);
        const auto p = geom::to_double3<C>(k.pos(v));
        Vec<3> s;
        ev.eval_piece(p[0], p[1], 0, &s, link);
        const double tol = curves::up(ev.eval_error() + kSqrt3Up * rounding_of<C>(k.pos(v)) + curve_tol +
                                      vertex_edge_tol(k, v));
        if (!within(std::fabs(s[2] - p[2]), tol)) {
          rep.add(VC::SurfaceGap, ElemKind::Vertex, v.i);
          ok = false;
        }
      });
    });
    return ok;
  }

  /* 2. whether the pcurve lies in piece j (between borders j and j + 1)
   * over its range, within eps: enclosures of the piece's borders over
   * subranges, bisected */
  bool in_link(const curves::SurfaceEval &ev, const PRec &r, int j, double eps) const
  {
    const curves::Fn1D &lo_b = *ev.piece_border(j), &hi_b = *ev.piece_border(j + 1);
    const double ulo = lo_b.lo(), uhi = lo_b.hi();
    std::vector<std::pair<double, double>> todo = {{r.lo(), r.hi()}};
    int n = 1;
    while (!todo.empty()) {
      const auto [a, b] = todo.back();
      todo.pop_back();
      const PcurveComponents cp = r.pc.components(a, b);
      const double u0 = std::clamp(cp.box.u.lo, ulo, uhi), u1 = std::clamp(cp.box.u.hi, ulo, uhi);
      const curves::Range bl = lo_b.range(u0, u1, 0), bh = hi_b.range(u0, u1, 0);
      const double el = lo_b.eval_error(0), eh = hi_b.eval_error(0);
      if (cp.box.v.lo >= bl.hi + el - eps && cp.box.v.hi <= bh.lo - eh + eps) {
        continue;
      }
      if (cp.box.v.hi < bl.lo - el - eps || cp.box.v.lo > bh.hi + eh + eps) {
        return false;
      }
      if (n >= kMaxLinkPieces || !(a < b)) {
        return false;
      }
      const double m = a + 0.5 * (b - a);
      todo.push_back({a, m});
      todo.push_back({m, b});
      n++;
    }
    return true;
  }

  /* the face's piece: one bit per candidate, intersected over the pcurves.
   * A kind without piece borders has one piece. */
  int face_link(const curves::SurfaceEval &ev, const std::vector<PRec> &recs, double eps) const
  {
    if (!ev.piece_border(0)) {
      return ev.piece_count() == 1 ? 0 : -1;
    }
    const int m = ev.piece_count();
    uint64_t mask = m >= 64 ? ~uint64_t(0) : (uint64_t(1) << m) - 1;
    for (const PRec &r : recs) {
      uint64_t mr = 0;
      int border = -1;
      for (int j = 0; r.pc.graph && j <= m; j++) {
        if (ev.piece_border(j)->equal(r.pc.graph->f)) {
          border = j;
          break;
        }
      }
      if (border >= 0) {
        /* on border j: links j - 1 and j structurally */
        if (border > 0) {
          mr |= uint64_t(1) << (border - 1);
        }
        if (border < m) {
          mr |= uint64_t(1) << border;
        }
      }
      else {
        for (int j = 0; j < m; j++) {
          if ((mask >> j & 1) && in_link(ev, r, j, eps)) {
            mr |= uint64_t(1) << j;
          }
        }
      }
      mask &= mr;
      if (!mask) {
        return -1;
      }
    }
    return std::popcount(mask) == 1 ? std::countr_zero(mask) : -1;
  }

  /* 3. S(pcurve) at the coedge's ends against its vertices */
  bool vertices_ok(const PRec &r, const curves::SurfaceEval &ev, int link) const
  {
    const auto vs = k.edge_verts(r.e);
    for (int i = 0; i < 2; i++) {
      const double lam = i ? r.t1 : r.t0;
      const CSide side = lam == r.lo() ? CSide::Above : CSide::Below; /* toward the edge */
      double u, v;
      pcurve_at(r, lam, side, u, v);
      Vec<3> s;
      ev.eval_piece(u, v, 0, &s, link, r.u_side(side));
      const auto p = geom::to_double3<C>(k.pos(vs[i]));
      const double dx = s[0] - p[0], dy = s[1] - p[1], dz = s[2] - p[2];
      const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
      const curves::ParamBox box{{u - r.pc.pe, u + r.pc.pe}, {v - r.pc.pe, v + r.pc.pe}};
      const double tol = curves::up(ev.eval_error() + weighted(grad_bound(ev, box, link), r.pc.pe) +
                                    kSqrt3Up * rounding_of<C>(k.pos(vs[i])) + curve_tol + vertex_edge_tol(k, vs[i]));
      if (!within(d, tol)) {
        return false;
      }
    }
    return true;
  }

  /* 4a. the structural pass (§4.2): an edge the surface's kind places on it
   * by construction (road3: a border's own carrier and pcurve) */
  bool structural(const curves::SurfaceKindOps &ops, attr::PoolRef sr, const PRec &r, int link) const
  {
    if (!r.curved) {
      return false;
    }
    const attr::PoolRef cr = k.edges.template get<".e.curve">()[r.e.i];
    return ops.structural_edge(st, sr, cr, r.pc.graph ? &r.pc.graph->f : nullptr, link);
  }

  /* 4b. the general pass: D = C - S(gamma), max |D| on [a, b] bounded by
   * its ends plus (b - a)^2 / 8 M2, bisected up to kMaxSubranges */
  bool deviation_ok(const PRec &r, const curves::SurfaceEval &ev, int link) const
  {
    const double lo = r.lo(), hi = r.hi();
    /* cuts: the carrier's, the pcurve's and the surface's special parameters */
    std::vector<double> cuts = {lo, hi};
    util::Vector<curves::SpecialParam> sp;
    if (r.curved) {
      r.carrier->special_params(lo, hi, sp);
    }
    r.pc.eval->special_params(lo, hi, sp);
    bool mapped = false; /* a surface break mapped through a slanted segment2 */
    {
      util::Vector<curves::SpecialParam> su;
      if (r.pc.graph) {
        ev.special_u(lo, hi, su);
        for (const curves::SpecialParam &x : su) {
          sp.append(x);
        }
      }
      else if (r.pc.segment && r.pc.segment->p[2] != r.pc.segment->p[0]) {
        const double u0 = r.pc.segment->p[0], u1 = r.pc.segment->p[2];
        ev.special_u(std::min(u0, u1), std::max(u0, u1), su);
        for (const curves::SpecialParam &x : su) {
          sp.append({(x.t - u0) / (u1 - u0), x.continuity});
          mapped = true;
        }
      }
    }
    for (const curves::SpecialParam &x : sp) {
      if (x.t > lo && x.t < hi) {
        cuts.push_back(x.t);
      }
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

    const double cerr = edge_error(r), se0 = ev.eval_error();
    double tol = curve_tol + k.edges.template get<".e.tol">()[r.e.i];
    if (!r.curved) {
      const auto vs = k.edge_verts(r.e);
      tol += kSqrt3Up * std::max(rounding_of<C>(k.pos(vs[0])), rounding_of<C>(k.pos(vs[1])));
    }
    auto dev = [&](double lam, CSide side) {
      double u, v;
      pcurve_at(r, lam, side, u, v);
      Vec<3> s;
      ev.eval_piece(u, v, 0, &s, link, r.u_side(side));
      const Vec<3> x = edge_point(r, lam, side);
      const double dx = x[0] - s[0], dy = x[1] - s[1], dz = x[2] - s[2];
      return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    std::vector<std::pair<double, double>> todo;
    for (size_t i = 0; i + 1 < cuts.size(); i++) {
      todo.push_back({cuts[i], cuts[i + 1]});
    }
    int n = int(todo.size());
    while (!todo.empty()) {
      const auto [a, b] = todo.back();
      todo.pop_back();
      const double da = dev(a, CSide::Above), db = dev(b, CSide::Below);
      if (!std::isfinite(da) || !std::isfinite(db)) {
        return false;
      }
      const PcurveComponents cp = r.pc.components(a, b);
      const double Ms = ev.deriv_bound_piece(cp.box, 1, 0, link), Mt = ev.deriv_bound_piece(cp.box, 0, 1, link);
      const double Mss = ev.deriv_bound_piece(cp.box, 2, 0, link), Mst = ev.deriv_bound_piece(cp.box, 1, 1, link);
      const double Mtt = ev.deriv_bound_piece(cp.box, 0, 2, link);
      /* (S o gamma)'' = S_ss u'^2 + 2 S_st u'v' + S_tt v'^2 + S_s u'' + S_t v'' */
      double sg2 = 0;
      auto acc = [&](double m, double w) {
        if (w != 0) {
          sg2 += m * w; /* an infinite m with a zero weight adds nothing */
        }
      };
      acc(Mss, cp.U1 * cp.U1);
      acc(2 * Mst, cp.U1 * cp.V1);
      acc(Mtt, cp.V1 * cp.V1);
      acc(Ms, cp.U2);
      acc(Mt, cp.V2);
      const double c2 = r.curved ? r.carrier->deriv_bound(a, b, 2) : 0.0;
      const double M2 = curves::up(curves::up(c2 + sg2) * (1 + curves::gamma_n(8)));
      double err = cerr + se0 + weighted(curves::up(Ms + Mt), r.pc.pe);
      if (mapped) {
        /* a cut at a mapped surface break misses it by a few ulps of lambda */
        err += curves::up(8 * curves::kUnit * (Ms * cp.U1 + Mt * cp.V1));
      }
      err = curves::up(err * (1 + curves::gamma_n(4)));
      const double ends = std::max(da, db);
      if (!within(ends - err, tol)) {
        return false; /* definite: an end is off by more than the tolerance */
      }
      const double h = b - a;
      const double bound = curves::up(ends + err + curves::up(h * h * 0.125) * M2);
      if (within(bound, tol)) {
        continue;
      }
      if (n >= kMaxSubranges || !(a < b) || !(a + 0.5 * h > a && a + 0.5 * h < b)) {
        return false; /* inconclusive within the cap */
      }
      const double mid = a + 0.5 * h;
      todo.push_back({a, mid});
      todo.push_back({mid, b});
      n++;
    }
    return true;
  }

  /* 5. Reversed against the sign of (S_u x S_v) along the face's axis */
  bool orientation_ok(FaceRef f, const PRec &r, const curves::SurfaceEval &ev, int link, Skeleton<C> &sk) const
  {
    FacePoints<C> fp;
    if (!fp.gather(k, f, sk)) {
      return true; /* the combinatorial layer's report */
    }
    const auto v = fp.view();
    int axis = k.face_proj_axis(f), sigma = 0;
    if (axis >= 0 && axis <= 2) {
      sigma = geom::face_front_sign<C>(v, axis);
    }
    else {
      const FaceFrame fm = face_frame<C>(v);
      axis = fm.axis;
      sigma = fm.sigma;
    }
    if (axis < 0 || axis > 2 || sigma == 0) {
      return true; /* a degenerate face: the embedding layer's report */
    }
    const double lam = r.lo() + 0.5 * (r.hi() - r.lo());
    double u, vv;
    pcurve_at(r, lam, CSide::Above, u, vv);
    Vec<3> d[3];
    ev.eval_piece(u, vv, 1, d, link, r.u_side(CSide::Above));
    const Vec<3> &a = d[1], &b = d[2];
    const int i1 = (axis + 1) % 3, i2 = (axis + 2) % 3;
    const double n = a[i1] * b[i2] - a[i2] * b[i1];
    const double e1 = ev.deriv_eval_error(1);
    const double na = norm3(a), nb = norm3(b);
    const double err = curves::up((2 * (na + e1) * e1 + 2 * (nb + e1) * e1 + curves::gamma_n(3) * 2 * na * nb) *
                                  (1 + curves::gamma_n(4)));
    const bool reversed = (k.face_flags(f) & face_flags::Reversed) != 0;
    const double want = reversed ? -sigma : sigma;
    return std::isfinite(n) && n * want > err;
  }
};

} // namespace

template <geom::CoordType C>
void validate_surfaces(const Complex<C> &k, ValidationReport &rep, const ValidateFilter *flt)
{
  const auto &surface = k.faces.template get<".f.surface">();
  FaceCheck<C> fc{k, rep, k.geom, k.global.template get<".g.curve_tol">()[0]};
  Skeleton<C> sk(k);

  auto face = [&](uint32_t fi) {
    if (fi >= k.faces.capacity() || !k.faces.live(fi)) {
      return;
    }
    const FaceRef f(fi);
    const attr::PoolRef sr = surface[fi];
    if (sr.none()) {
      k.for_each_loop(f, [&](LoopRef l) {
        k.for_each_coedge(l, [&](CoedgeRef c) {
          if (stores_pcurve(k, c)) {
            rep.add(VC::PcurveKind, ElemKind::Coedge, c.i);
          }
        });
      });
      return;
    }
    const auto ev = curves::surface(k.geom, sr);
    const curves::SurfaceKindOps *ops = curves::surface_kind_of(k.geom, sr);
    const attr::RefSite site{attr::RefSite::Column, kRootFaces, attr::TypedGroup<FaceSchema>::slot<".f.surface">()};
    if (!ev || !ops || !accept_geom_ref(k.geom, site, sr)) {
      rep.add(VC::SurfaceKind, ElemKind::Face, fi);
      return;
    }
    const bool implicit = ops->implicit_pcurves();
    if (implicit && !fc.heightfield_face_ok(f, *ev, sk)) {
      rep.add(VC::HeightfieldFace, ElemKind::Face, fi);
      return;
    }
    std::vector<PRec> recs;
    if (!fc.gather(f, *ev, *ops, recs) || recs.empty()) {
      return;
    }
    double pe = 0;
    for (const PRec &r : recs) {
      pe = std::max(pe, r.pc.pe);
    }
    /* |S_t| >= |N| = 1 on road3 and slope3, so a distance tolerance bounds
     * the v offset (a heightfield has one piece and no borders) */
    const double eps = curves::up(fc.curve_tol + ev->eval_error() + pe);
    const int link = fc.face_link(*ev, recs, eps);
    if (link < 0) {
      rep.add(VC::SurfaceLink, ElemKind::Face, fi);
      return;
    }
    bool ok = true;
    if (implicit) {
      ok = fc.vertex_gaps_ok(f, *ev, link);
    }
    else {
      for (const PRec &r : recs) {
        if (!fc.vertices_ok(r, *ev, link)) {
          rep.add(VC::PcurveVertex, ElemKind::Coedge, r.c.i);
          ok = false;
        }
      }
    }
    if (!ok) {
      return;
    }
    for (const PRec &r : recs) {
      if (!fc.structural(*ops, sr, r, link) && !fc.deviation_ok(r, *ev, link)) {
        if (implicit) {
          rep.add(VC::SurfaceGap, ElemKind::Edge, r.e.i);
        }
        else {
          rep.add(VC::PcurveDeviation, ElemKind::Coedge, r.c.i);
        }
        ok = false;
      }
    }
    if (ok && !fc.orientation_ok(f, recs[0], *ev, link, sk)) {
      rep.add(VC::SurfaceOrientation, ElemKind::Face, fi);
    }
  };

  if (!flt) {
    for (uint32_t f = 0; f < k.faces.capacity(); f++) {
      face(f);
    }
    return;
  }
  /* the listed faces and the faces around the listed edges */
  util::Vector<uint32_t> faces;
  for (uint32_t f : flt->faces) {
    faces.append(f);
  }
  for (uint32_t e : flt->edges) {
    if (e < k.edges.capacity() && k.edges.live(e)) {
      k.for_each_radial(EdgeRef(e), [&](CoedgeRef c) { faces.append(k.face_of(c).i); });
    }
  }
  std::sort(faces.begin(), faces.end());
  for (int i = 0; i < faces.size(); i++) {
    if (i == 0 || faces[i] != faces[i - 1]) {
      face(faces[i]);
    }
  }
}

template void validate_surfaces<double>(const Complex<double> &, ValidationReport &, const ValidateFilter *);
template void validate_surfaces<float>(const Complex<float> &, ValidationReport &, const ValidateFilter *);
template void validate_surfaces<geom::Lattice>(const Complex<geom::Lattice> &,
                                               ValidationReport &,
                                               const ValidateFilter *);

} // namespace ubertopo::topo
