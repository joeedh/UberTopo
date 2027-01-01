#pragma once

/* A curved edge's points for the refined skeleton (face_skeleton.h): one edge
 * by itself (flatten_edge_points), or a list of edges in parallel, with each
 * curve prepared once (for_each_curved_edge).
 *
 * Preparing a curve means building its evaluator (curves::curve3). For a
 * road's border that costs far more than flattening one edge, and all pieces
 * of the border share the curve. An evaluator may point into the complex's
 * geometry store, which any later intern or collect can move. Callers therefore keep no evaluator.
 * for_each_curved_edge owns the evaluators that it prepares and drops them when it returns. */

#include <algorithm>
#include <cstdint>
#include <span>

#include "litestl/util/map.h"
#include "litestl/util/vector.h"
#include "ubertopo/curves/approx.h"
#include "ubertopo/curves/curve.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/curve_geom.h"
#include "ubertopo/topo/for_each_pulled.h"

namespace ubertopo::topo {

/** As flatten_edge_points, for a curved edge whose curve is prepared: @p c is
 * the evaluator of its .e.curve, or null if it has none. */
template <geom::CoordType C>
bool flatten_edge_points_on(const Complex<C> &k, EdgeRef e, const curves::Curve3 *c, double tol,
                            litestl::util::Vector<geom::Point<C>> &pts)
{
  pts.clear();
  const auto rg = k.edges.template get<".e.range">()[e.i];
  const double lo = std::min(rg[0], rg[1]), hi = std::max(rg[0], rg[1]);
  litestl::util::Vector<double> ts;
  if (!c || !(lo < hi) || !curves::flatten<3>(*c, lo, hi, tol, ts) || ts.size() < 2) {
    return false;
  }
  if (rg[0] > rg[1]) {
    std::reverse(ts.begin(), ts.end());
  }
  const auto vs = k.edge_verts(e);
  const geom::Point<C> &a = k.pos(vs[0]), &b = k.pos(vs[1]);
  geom::Point<C> prev = a;
  for (int i = 1; i + 1 < ts.size(); i++) {
    curves::Vec<3> out[1];
    c->eval(ts[i], 0, out, curves::Side::Above);
    geom::Point<C> p;
    if (!round_point<C>(litestl::math::double3(out[0][0], out[0][1], out[0][2]), p)) {
      pts.clear();
      return false;
    }
    if (geom::lex_compare<C>(p, prev) == 0 || geom::lex_compare<C>(p, a) == 0) {
      continue;
    }
    pts.append(p);
    prev = p;
  }
  while (pts.size() > 0 && geom::lex_compare<C>(pts[pts.size() - 1], b) == 0) {
    pts.pop_back();
  }
  return true;
}

/** The interior points of edge @p e's certified flattening at @p tol, rounded
 * to C, in edge order (vs[0] -> vs[1]), by the rules in face_skeleton.h: a
 * rounded point equal to its predecessor or to either end vertex is dropped.
 * They depend only on the edge's curve ref, its .e.range, its end vertices'
 * positions and @p tol, so a cache keyed on those may keep them (TessCache::
 * refresh). Empty and true for a straight edge; empty and false if the
 * carrier doesn't flatten. Reads @p k only, so threads may run it at once. */
template <geom::CoordType C>
bool flatten_edge_points(const Complex<C> &k, EdgeRef e, double tol, litestl::util::Vector<geom::Point<C>> &pts)
{
  const litestl::attr::PoolRef ref = k.edges.template get<".e.curve">()[e.i];
  if (ref.none()) {
    pts.clear();
    return true;
  }
  const auto c = curves::curve3(k.geom, ref);
  return flatten_edge_points_on<C>(k, e, c.get(), tol, pts);
}

/** Calls fn(i, edge, evaluator of its curve or null) in parallel for each edge
 * of @p edges, all of them curved. fn may write only what belongs to i.
 * A curve that several edges share is prepared once, before the first call. A
 * curve with one edge is prepared for its call and then dropped, so a list of
 * many such edges needs no more memory than one edge for each thread. */
template <geom::CoordType C, typename Fn>
void for_each_curved_edge(const Complex<C> &k, std::span<const uint32_t> edges, Fn &&fn)
{
  using litestl::attr::PoolRef;
  if (edges.size() == 0) {
    return;
  }
  const auto &cv = k.edges.template get<".e.curve">();
  struct Shared {
    PoolRef ref;
    int uses = 0;
    litestl::util::UniquePtr<curves::Curve3> ev;
  };
  litestl::util::Vector<Shared> all;
  litestl::util::Vector<uint32_t> of; /* each edge's place in all */
  litestl::util::Map<uint64_t, uint32_t> at;
  for (const uint32_t e : edges) {
    const PoolRef r = cv[e];
    const uint64_t key = uint64_t(r.pool) << 32 | r.slot;
    uint32_t i = uint32_t(all.size());
    if (const uint32_t *had = at.lookup_ptr(key)) {
      i = *had;
    }
    else {
      at.add_overwrite(key, i);
      all.append(Shared{r, 0, {}});
    }
    all[int(i)].uses++;
    of.append(i);
  }
  for_each_pulled(int(all.size()), [&](int i) {
    if (all[i].uses > 1) {
      all[i].ev = curves::curve3(k.geom, all[i].ref);
    }
  });
  for_each_pulled(int(edges.size()), [&](int i) {
    const Shared &s = all[int(of[i])];
    if (s.uses > 1) {
      fn(i, EdgeRef(edges[i]), s.ev.get());
      return;
    }
    const auto ev = curves::curve3(k.geom, s.ref);
    fn(i, EdgeRef(edges[i]), ev.get());
  });
}

} // namespace ubertopo::topo
