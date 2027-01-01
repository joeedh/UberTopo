#pragma once

/* The surface kind interface (plan P4b §3.2).
 *
 * A surface kind is a pool value type plus a SurfaceKindOps (a KindOps whose
 * as_surface() returns itself) that builds an evaluator for an entry. The
 * parameters are (u, v); for road3 they are road coordinates (s, t).
 *
 * Every evaluator reports certified bounds, as curves do (curve.h):
 *  - eval_error(): |computed S - exact S| anywhere in the domain;
 *  - deriv_eval_error(k): the same for every partial of order k <= 2;
 *  - deriv_bound(box, i, j): max |d^(i+j) S / du^i dv^j| over the box. A
 *    kind with creases in v (road3's borders) extends one smooth piece over
 *    the whole box: the piece at the box's middle on side sv, or the one
 *    deriv_bound_piece names.
 *
 * An evaluator may point into its store's entries: it is valid until the
 * next intern, collect, canonicalize or assignment of that store. */

#include "ubertopo/curves/curve.h"

namespace ubertopo::curves {

struct ParamBox {
  Interval u, v;
};

/** Holds one sample of a surface's own sample grid (heightfield), as grid
 * indices (i, j) and the point's position in the frame. */
struct SurfaceSample {
  uint32_t i = 0, j = 0;
  Vec<3> p;
};

class SurfaceEval {
public:
  virtual ~SurfaceEval() = default;
  /** The u range (station range for road3). */
  virtual Interval domain_u() const = 0;
  /** The v range at u (one-sided at u breaks). */
  virtual Interval domain_v(double u, Side su = Side::Above) const = 0;
  /** S and its partials at (u, v): out[0] = S; n >= 1 adds S_u, S_v; n >= 2
   * adds S_uu, S_uv, S_vv (n <= 2). The sides pick one-sided limits at
   * breaks in u and creases in v. */
  virtual void eval(double u, double v, int n, Vec<3> *out, Side su = Side::Above, Side sv = Side::Above) const = 0;
  virtual double eval_error() const = 0;
  virtual double deriv_eval_error(int k) const = 0;
  virtual double deriv_bound(const ParamBox &box, int i, int j, Side sv = Side::Above) const = 0;
  /** Breaks in u within [u0, u1], sorted (as CurveEval::special_params). */
  virtual void special_u(double u0, double u1, util::Vector<SpecialParam> &out) const = 0;
  /** How far beyond the domain eval and the bounds still hold (the
   * heightfield's boundary cells extend for one cell); 0 by default. */
  virtual double margin() const
  {
    return 0;
  }
  /** The surface's own sample points whose (u, v) lie in the closed box, row
   * by row (j, then i), for T(f)'s interior points (plan P4c §5.4); returns
   * the grid's spacing, or 0 for a kind without samples (the default: road3
   * and slope3 add none in P4c). */
  virtual double interior_samples(const ParamBox &, util::Vector<SurfaceSample> &) const
  {
    return 0;
  }

  /* Pieces in v. A kind with creases in v (road3's borders) splits its
   * domain into smooth pieces, numbered from the lowest v (road3: piece k is
   * link k). The piece calls name one piece explicitly, so a caller that
   * knows which piece a face lies on (the validator) needn't infer it from
   * a point. A piece extends smoothly past its creases; eval_error and
   * deriv_eval_error cover points on the piece's closed range. */
  virtual int piece_count() const
  {
    return 1;
  }
  /** The piece eval would use at (u, v). */
  virtual int piece_at(double, double, Side = Side::Above, Side = Side::Above) const
  {
    return 0;
  }
  /** eval on @p piece (bitwise eval's result wherever eval picks it). */
  virtual void eval_piece(double u, double v, int n, Vec<3> *out, int, Side su = Side::Above) const
  {
    eval(u, v, n, out, su);
  }
  /** deriv_bound for @p piece extended over the box. */
  virtual double deriv_bound_piece(const ParamBox &box, int i, int j, int) const
  {
    return deriv_bound(box, i, j);
  }
  /** For a kind whose pieces are strips between borders v = b_j(u) (road3:
   * piece j lies between borders j and j + 1, j <= piece_count()), border
   * j; null for a kind without such borders. The validator decides which
   * piece holds a face from these (plan P4c §5.6). */
  virtual const Fn1D *piece_border(int) const
  {
    return nullptr;
  }
};

class SurfaceKindOps : public KindOps {
public:
  int dim(const attr::PoolStore &, attr::PoolRef) const override
  {
    return 0; /* not a curve */
  }
  const SurfaceKindOps *as_surface() const override
  {
    return this;
  }
  /** True if r is a live, well-formed entry of this kind. */
  virtual bool valid(const attr::PoolStore &s, attr::PoolRef r) const = 0;
  /** The evaluator (null if r isn't valid or the kind has none yet). */
  virtual util::UniquePtr<SurfaceEval> make_surface(const attr::PoolStore &s, attr::PoolRef r) const = 0;
  /** True if the kind's parameters are the frame's xy, so a coedge's pcurve
   * is its edge's own xy projection and coedges store none (plan P4c D4). */
  virtual bool implicit_pcurves() const
  {
    return false;
  }
  /** True if the kind's evaluator has interior_samples, so a z-projected
   * face's T(f) depends on the surface (plan P4c §5.4). */
  virtual bool samples_interior() const
  {
    return false;
  }
  /** True if an edge with 3D carrier @p carrier lies on surface @p surface
   * by construction (no certified check needed): road3's borders, for
   * instance. @p graph is the coedge's pcurve when it is a graph2 (t = f(s)),
   * else null; @p piece the face's piece. */
  virtual bool structural_edge(const attr::PoolStore &, attr::PoolRef, attr::PoolRef, const Fn1D *, int) const
  {
    return false;
  }
};

/** The kind of a live, valid surface entry (null otherwise). */
const SurfaceKindOps *surface_kind_of(const attr::PoolStore &s, attr::PoolRef r);
/** An evaluator for a live, valid surface (null otherwise). */
util::UniquePtr<SurfaceEval> surface(const attr::PoolStore &s, attr::PoolRef r);

} // namespace ubertopo::curves
