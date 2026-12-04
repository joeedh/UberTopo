#pragma once

/* The refined skeleton (plan P4b §4.3, §12).
 *
 * The exact geometric tests (projection, T(f) in face_tess.h, radial order,
 * contacts, containers, regions, face boxes) read a face as loops of points
 * (FacePoints, below). A straight
 * edge contributes its end vertices; a curved edge also contributes the
 * interior points of its certified flattening at .g.skeleton_tol, rounded to
 * C. The skeleton lies within skeleton_tol plus rounding of the carrier.
 *
 * Rules:
 *  - each curved edge is flattened once, in edge order over (range[0],
 *    range[1]) (flatten runs on the sorted range, then reversed if needed);
 *    a coedge of opposite sense reads the same points reversed, so every face
 *    naming the edge sees the same points and segments;
 *  - a rounded point equal to its predecessor, to the start vertex or to the
 *    end vertex is dropped;
 *  - points are numbered from the vertex count, in one table per Skeleton
 *    (one per validation pass or editor operation), so ids index positions:
 *    below the vertex count a stored vertex, above it a flattening point;
 *  - a complex with no curved edges gives exactly the stored vertices;
 *  - a face triangulated along z (projected along z, or planar with z as its
 *    axis) whose surface has samples (a heightfield) also has interior points (plan P4c §5.4, face_samples.h): the selected
 *    samples, rounded to C, numbered after the flattening points seen so
 *    far, in sample order. FacePoints::gather_all appends them after the
 *    loops, with owner NONE; they belong to no edge (edge_of is NONE).
 * A curved edge whose carrier doesn't flatten (no evaluator, tolerance below
 * the curve's evaluation error, rounding out of range) gets no interior
 * points and is reported by failed(). */

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <unordered_map>
#include <utility>

#include "litestl/util/vector.h"
#include "ubertopo/curves/approx.h"
#include "ubertopo/curves/curve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/curve_geom.h"
#include "ubertopo/topo/face_samples.h"

namespace ubertopo::topo {

/** The interior points of edge @p e's certified flattening at @p tol, rounded
 * to C, in edge order (vs[0] -> vs[1]), by the rules in the header comment: a
 * rounded point equal to its predecessor or to either end vertex is dropped.
 * They depend only on the edge's curve ref, its .e.range, its end vertices'
 * positions and @p tol, so a cache keyed on those may keep them (TessCache::
 * refresh). Empty and true for a straight edge; empty and false if the
 * carrier doesn't flatten. Reads @p k only, so threads may run it at once. */
template <geom::CoordType C>
bool flatten_edge_points(const Complex<C> &k, EdgeRef e, double tol, litestl::util::Vector<geom::Point<C>> &pts)
{
  pts.clear();
  const litestl::attr::PoolRef ref = k.edges.template get<".e.curve">()[e.i];
  if (ref.none()) {
    return true;
  }
  const auto rg = k.edges.template get<".e.range">()[e.i];
  const auto c = curves::curve3(k.geom, ref);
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

template <geom::CoordType C> class Skeleton {
public:
  using Point = geom::Point<C>;

  explicit Skeleton(const Complex<C> &k)
      : k_(k), nv_(k.verts.capacity()), tol_(k.global.template get<".g.skeleton_tol">()[0])
  {
  }
  Skeleton(const Skeleton &) = delete;
  Skeleton &operator=(const Skeleton &) = delete;

  const Complex<C> &complex() const
  {
    return k_;
  }
  uint32_t vertex_count() const
  {
    return nv_;
  }
  bool is_vertex(uint32_t id) const
  {
    return id < nv_;
  }
  const Point &pos(uint32_t id) const
  {
    return id < nv_ ? k_.pos(VertRef(id)) : extra_[id - nv_];
  }

  /** The interior points of edge @p e in edge order (vs[0] -> vs[1]), as ids;
   * empty for a straight edge or one that failed. */
  std::span<const uint32_t> interior(EdgeRef e)
  {
    if (k_.edges.template get<".e.curve">()[e.i].none()) {
      return {}; /* straight: no table entry, so reads after warm() never insert */
    }
    auto it = span_.find(e.i);
    if (it == span_.end()) {
      if (frozen_) {
        /* a read from several threads would insert: the caller flattened
         * too few edges before freeze() */
        fprintf(stderr, "ubertopo::Skeleton: edge %u read after freeze() but not flattened\n", e.i);
        abort();
      }
      it = span_.emplace(e.i, flatten_edge(e)).first;
    }
    const auto [off, n] = it->second;
    return std::span<const uint32_t>(ids_.data() + off, n);
  }
  /** The edge a flattening point lies on (@p id >= vertex_count()); NONE
   * for a face's interior point. */
  EdgeRef edge_of(uint32_t id) const
  {
    return EdgeRef(edge_of_[id - nv_]);
  }
  /** True if @p id is a face's interior point (plan P4c §5.4). */
  bool is_face_point(uint32_t id) const
  {
    return id >= nv_ && edge_of_[id - nv_] == NONE;
  }
  /** The face whose interior point @p id is (is_face_point(id)). */
  FaceRef face_of_point(uint32_t id) const
  {
    return FaceRef(face_of_[id - nv_]);
  }
  /** The interior points of face @p f's T(f), as ids, in sample order; empty
   * for a face without a sampled surface or whose T(f) isn't along z. */
  std::span<const uint32_t> face_points(FaceRef f);
  /** Flattens face @p f's edges and finds its interior points now, so that
   * reads of the face after freeze() never insert. */
  void prepare_face(FaceRef f)
  {
    k_.for_each_loop(f, [&](LoopRef l) { k_.for_each_coedge(l, [&](CoedgeRef c) { (void)interior(k_.edge_of(c)); }); });
    (void)face_points(f);
  }
  /** True if ids a and b are consecutive on one edge's chain (vs[0],
   * interior points, vs[1]), at least one being a flattening point; *e is
   * that edge. Two vertices are never consecutive this way: an edge joining
   * them with interior points has no segment between them. */
  bool consecutive(uint32_t a, uint32_t b, EdgeRef *e)
  {
    const uint32_t x = !is_vertex(a) ? a : b;
    if (is_vertex(x) || is_face_point(a) || is_face_point(b)) {
      return false;
    }
    const EdgeRef ed = edge_of(x);
    const auto in = interior(ed);
    const auto vs = k_.edge_verts(ed);
    /* the position of an id in the chain, or -1 */
    auto at = [&](uint32_t id) -> int64_t {
      if (id == vs[0].i) {
        return 0;
      }
      if (id == vs[1].i) {
        return int64_t(in.size()) + 1;
      }
      for (size_t j = 0; j < in.size(); j++) {
        if (in[j] == id) {
          return int64_t(j) + 1;
        }
      }
      return -1;
    };
    const int64_t ia = at(a), ib = at(b);
    if (ia < 0 || ib < 0 || (ia - ib != 1 && ib - ia != 1)) {
      return false;
    }
    *e = ed;
    return true;
  }
  /** Flattens every live curved edge and finds every surfaced face's
   * interior points now, so later reads (interior, face_points, gather)
   * never insert: safe from several threads at once. */
  void warm()
  {
    const auto &cv = k_.edges.template get<".e.curve">();
    for (uint32_t e = 0; e < k_.edges.capacity(); e++) {
      if (k_.edges.live(e) && !cv[e].none()) {
        (void)interior(EdgeRef(e));
      }
    }
    const auto &sv = k_.faces.template get<".f.surface">();
    for (uint32_t f = 0; f < k_.faces.capacity(); f++) {
      if (k_.faces.live(f) && !sv[f].none()) {
        (void)face_points(FaceRef(f));
      }
    }
  }
  /** From now on reading an edge not flattened yet aborts, instead of
   * inserting it: call it after warm(), or after flattening the edges that
   * threads will read, so a missed edge fails at once rather than racing. */
  void freeze()
  {
    frozen_ = true;
  }
  /** True if a curved edge seen so far failed to flatten. */
  bool failed() const
  {
    return failed_;
  }
  /** True if curved edge @p e fails to flatten (flattens it if needed). */
  bool edge_failed(EdgeRef e)
  {
    (void)interior(e);
    return std::find(failed_edges_.begin(), failed_edges_.end(), e.i) != failed_edges_.end();
  }
  uint32_t extra_count() const
  {
    return uint32_t(extra_.size());
  }
  double tolerance() const
  {
    return tol_;
  }
  /** Gives curved edge @p e the interior points @p pts (or none, and failed,
   * if @p failed), as flatten_edge_points made them for this complex and
   * tolerance, instead of flattening it here. A no-op for a straight edge or
   * one already flattened; aborts after freeze(). */
  void set_interior(EdgeRef e, std::span<const Point> pts, bool failed)
  {
    if (k_.edges.template get<".e.curve">()[e.i].none() || span_.find(e.i) != span_.end()) {
      return;
    }
    if (frozen_) {
      fprintf(stderr, "ubertopo::Skeleton: set_interior of edge %u after freeze()\n", e.i);
      abort();
    }
    span_.emplace(e.i, add_interior(e, failed ? std::span<const Point>() : pts, failed));
  }

private:
  std::pair<uint32_t, uint32_t> flatten_edge(EdgeRef e)
  {
    litestl::util::Vector<Point> pts;
    const bool ok = flatten_edge_points<C>(k_, e, tol_, pts);
    return add_interior(e, std::span<const Point>(pts.data(), pts.size()), !ok);
  }
  std::pair<uint32_t, uint32_t> add_interior(EdgeRef e, std::span<const Point> pts, bool failed)
  {
    const uint32_t off = uint32_t(ids_.size());
    if (failed) {
      failed_ = true;
      failed_edges_.append(e.i);
      return {off, 0};
    }
    for (const Point &p : pts) {
      ids_.append(nv_ + uint32_t(extra_.size()));
      extra_.append(p);
      edge_of_.append(e.i);
      face_of_.append(NONE);
    }
    return {off, uint32_t(pts.size())};
  }

  const Complex<C> &k_;
  uint32_t nv_;
  double tol_;
  bool failed_ = false;
  bool frozen_ = false;
  litestl::util::Vector<Point> extra_;
  litestl::util::Vector<uint32_t> edge_of_; /* parallel to extra_; NONE for a face's point */
  litestl::util::Vector<uint32_t> face_of_; /* parallel to extra_; NONE for an edge's point */
  litestl::util::Vector<uint32_t> ids_;
  litestl::util::Vector<uint32_t> failed_edges_; /* few: a linear search */
  std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> span_; /* edge -> (offset, count) in ids_ */
  std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> face_span_; /* face -> (offset, count) in ids_ */
};

/** A wire's skeleton chain: vs[0], its flattening points, vs[1]. */
template <geom::CoordType C>
litestl::util::Vector<uint32_t, 16> wire_chain(const Complex<C> &k, Skeleton<C> &sk, uint32_t e)
{
  litestl::util::Vector<uint32_t, 16> chain;
  const auto vs = k.edge_verts(EdgeRef(e));
  chain.append(vs[0].i);
  for (uint32_t id : sk.interior(EdgeRef(e))) {
    chain.append(id);
  }
  chain.append(vs[1].i);
  return chain;
}

/** Gathers a face's loops as a geom::PolyView source.
 *
 * gather(k, f): the stored vertices, one per coedge (planarity reads these).
 * gather(k, f, sk): the refined skeleton (plan P4b §4.3): each coedge adds its
 * start vertex, then its edge's flattening points in the coedge's direction.
 * ids[i] is point i's skeleton id (a vertex index below sk's vertex count);
 * owner[i] is the coedge whose run point i belongs to (its start vertex
 * first). Without curved edges both give the same lists. */
template <geom::CoordType C> struct FacePoints {
  litestl::util::Vector<geom::Point<C>, 32> pts;
  litestl::util::Vector<uint32_t, 8> off;
  litestl::util::Vector<uint32_t, 32> ids;
  litestl::util::Vector<uint32_t, 32> owner;

  bool gather(const Complex<C> &k, FaceRef f)
  {
    return gather_impl(k, f, nullptr);
  }
  bool gather(const Complex<C> &k, FaceRef f, Skeleton<C> &sk)
  {
    return gather_impl(k, f, &sk);
  }
  /** Appends coedge c's run: its start vertex, then (with a skeleton) the
   * flattening points of its edge in c's direction. */
  void append_run(const Complex<C> &k, CoedgeRef c, Skeleton<C> *sk)
  {
    const VertRef v = k.start_vert(c);
    pts.append(k.pos(v));
    ids.append(v.i);
    owner.append(c.i);
    if (!sk) {
      return;
    }
    const auto in = sk->interior(k.edge_of(c));
    const bool fwd = k.sense(c);
    for (size_t j = 0; j < in.size(); j++) {
      const uint32_t id = in[fwd ? j : in.size() - 1 - j];
      pts.append(sk->pos(id));
      ids.append(id);
      owner.append(c.i);
    }
  }

private:
  /* False if a loop walk fails (a corrupt complex). The walk stops there,
   * keeping what it gathered: off closes the loop it was in, so the offsets
   * cover every point. */
  bool gather_impl(const Complex<C> &k, FaceRef f, Skeleton<C> *sk)
  {
    pts.clear();
    off.clear();
    ids.clear();
    owner.clear();
    off.append(0);
    bool ok = true;
    const bool loops_ok = k.for_each_loop(f, [&](LoopRef l) {
      if (!ok) {
        return;
      }
      ok = k.for_each_coedge(l, [&](CoedgeRef c) { append_run(k, c, sk); });
      off.append(uint32_t(pts.size()));
    });
    return ok && loops_ok;
  }

public:
  /** As gather(k, f, sk), then the face's interior points (Skeleton::
   * face_points), with their ids and owner NONE: T(f)'s corners. False if
   * the loop walk fails; then there are no interior points. */
  bool gather_all(const Complex<C> &k, FaceRef f, Skeleton<C> &sk)
  {
    if (!gather_impl(k, f, &sk)) {
      return false;
    }
    for (const uint32_t id : sk.face_points(f)) {
      pts.append(sk.pos(id));
      ids.append(id);
      owner.append(NONE);
    }
    return true;
  }
  /** The end of the loops' points: interior points, if any, follow. */
  uint32_t loop_end() const
  {
    return off.size() ? off[off.size() - 1] : 0;
  }
  /** The loops alone (what every polygon test reads). */
  geom::PolyView<C> view() const
  {
    return {std::span<const geom::Point<C>>(pts.data(), loop_end()), std::span<const uint32_t>(off.data(), off.size())};
  }
  /** The loops and the interior points after them: the CDT's input. */
  geom::PolyView<C> all_view() const
  {
    return {std::span<const geom::Point<C>>(pts.data(), pts.size()), std::span<const uint32_t>(off.data(), off.size())};
  }
};

/** The axis along which a planar face is triangulated: the canonical dominant
 * one, else (if the face is degenerate in that projection: a sliver, and
 * rounding in the choice) the first in which it isn't. -1 if there is none. */
template <geom::CoordType C> int planar_tess_axis(const geom::PolyView<C> &v)
{
  const int dom = geom::project_axis_canonical<C>(v);
  if (dom >= 0 && geom::face_front_sign<C>(v, dom) != 0) {
    return dom;
  }
  for (int axis = 0; axis < 3; axis++) {
    if (axis != dom && geom::face_front_sign<C>(v, axis) != 0) {
      return axis;
    }
  }
  return -1;
}

template <geom::CoordType C> std::span<const uint32_t> Skeleton<C>::face_points(FaceRef f)
{
  const litestl::attr::PoolRef sr = k_.faces.template get<".f.surface">()[f.i];
  if (sr.none()) {
    return {}; /* no table entry, so reads after warm() never insert */
  }
  auto it = face_span_.find(f.i);
  if (it == face_span_.end()) {
    if (frozen_) {
      fprintf(stderr, "ubertopo::Skeleton: face %u read after freeze() but not prepared\n", f.i);
      abort();
    }
    uint32_t off = uint32_t(ids_.size()), n = 0;
    const auto ev = curves::surface(k_.geom, sr);
    FacePoints<C> fp;
    /* T(f) along z: projected along z, or planar with z as its axis (a
     * heightfield face may be either, plan P4c §5.2) */
    if (ev && fp.gather(k_, f, *this) &&
        (k_.face_proj_axis(f) < 0 ? planar_tess_axis<C>(fp.view()) : k_.face_proj_axis(f)) == 2)
    {
      litestl::util::Vector<Point> pts;
      select_face_samples<C>(fp.view(), *ev, pts);
      /* after gather: on a skeleton that isn't warm, gather appends the
       * edges' flattening points to the same table first */
      off = uint32_t(ids_.size());
      for (const Point &p : pts) {
        ids_.append(nv_ + uint32_t(extra_.size()));
        extra_.append(p);
        edge_of_.append(NONE);
        face_of_.append(f.i);
      }
      n = uint32_t(pts.size());
    }
    it = face_span_.emplace(f.i, std::make_pair(off, n)).first;
  }
  const auto [off, n] = it->second;
  return std::span<const uint32_t>(ids_.data() + off, n);
}

} // namespace ubertopo::topo
