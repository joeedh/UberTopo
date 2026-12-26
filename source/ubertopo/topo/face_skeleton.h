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

#include "litestl/util/map.h"
#include "litestl/util/vector.h"
#include "ubertopo/curves/curve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/curve_geom.h"
#include "ubertopo/topo/edge_points.h"
#include "ubertopo/topo/face_samples.h"
#include "ubertopo/topo/for_each_pulled.h"

namespace ubertopo::topo {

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
    prepare_edges(f);
    (void)face_points(f);
  }
  /** Flattens face @p f's edges now. */
  void prepare_edges(FaceRef f)
  {
    k_.for_each_loop(f, [&](LoopRef l) { k_.for_each_coedge(l, [&](CoedgeRef c) { (void)interior(k_.edge_of(c)); }); });
  }
  /** Finds the interior points of the live faces @p faces now, in parallel,
   * with the same points and ids as face_points() called on each in turn.
   * Each surface with samples is checked and prepared once for all its faces,
   * and no other surface is prepared. For speed, flatten the faces' edges
   * first: a face with an edge that isn't flattened yet is done by itself. */
  void prepare_face_points(std::span<const uint32_t> faces);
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
   * never insert: safe from several threads at once. Runs in parallel, and
   * prepares each curve and surface once. The ids are numbered by row, the
   * edges' points first, whatever the number of threads. */
  void warm()
  {
    const auto &cv = k_.edges.template get<".e.curve">();
    litestl::util::Vector<uint32_t> rows;
    for (uint32_t e = 0; e < k_.edges.capacity(); e++) {
      if (k_.edges.live(e) && !cv[e].none() && span_.find(e) == span_.end()) {
        rows.append(e);
      }
    }
    flatten_all(std::span<const uint32_t>(rows.data(), rows.size()));
    const auto &sv = k_.faces.template get<".f.surface">();
    rows.clear();
    for (uint32_t f = 0; f < k_.faces.capacity(); f++) {
      if (k_.faces.live(f) && !sv[f].none()) {
        rows.append(f);
      }
    }
    prepare_face_points(std::span<const uint32_t>(rows.data(), rows.size()));
  }
  /** Flattens the curved edges @p edges now, in parallel, and numbers their
   * points in the list's order. */
  void flatten_all(std::span<const uint32_t> edges)
  {
    litestl::util::Vector<litestl::util::Vector<Point>> pts;
    litestl::util::Vector<uint8_t> ok;
    pts.resize(edges.size());
    ok.resize(edges.size());
    for_each_curved_edge<C>(k_, edges, [&](int i, EdgeRef e, const curves::Curve3 *c) {
      ok[i] = flatten_edge_points_on<C>(k_, e, c, tol_, pts[i]);
    });
    for (int i = 0; i < int(edges.size()); i++) {
      set_interior(EdgeRef(edges[i]), std::span<const Point>(pts[i].data(), pts[i].size()), !ok[i]);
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
  /* True if every curved edge of face f is flattened, so that reading the
   * face inserts nothing. */
  bool edges_ready(FaceRef f) const
  {
    const auto &cv = k_.edges.template get<".e.curve">();
    bool ready = true;
    k_.for_each_loop(f, [&](LoopRef l) {
      k_.for_each_coedge(l, [&](CoedgeRef c) {
        const uint32_t e = k_.edge_of(c).i;
        ready = ready && (cv[e].none() || span_.find(e) != span_.end());
      });
    });
    return ready;
  }
  /* Face f's samples of ev, if T(f) is along z. Reads the face's edges, so it
   * inserts those that aren't flattened. */
  void select_points(FaceRef f, const curves::SurfaceEval &ev, litestl::util::Vector<Point> &pts);
  std::pair<uint32_t, uint32_t> add_face_points(FaceRef f, const litestl::util::Vector<Point> &pts)
  {
    const uint32_t off = uint32_t(ids_.size());
    for (const Point &p : pts) {
      ids_.append(nv_ + uint32_t(extra_.size()));
      extra_.append(p);
      edge_of_.append(NONE);
      face_of_.append(f.i);
    }
    return {off, uint32_t(pts.size())};
  }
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

template <geom::CoordType C>
void Skeleton<C>::select_points(FaceRef f, const curves::SurfaceEval &ev, litestl::util::Vector<Point> &pts)
{
  FacePoints<C> fp;
  /* T(f) along z: projected along z, or planar with z as its axis (a
   * heightfield face may be either, plan P4c §5.2) */
  if (fp.gather(k_, f, *this) &&
      (k_.face_proj_axis(f) < 0 ? planar_tess_axis<C>(fp.view()) : k_.face_proj_axis(f)) == 2)
  {
    select_face_samples<C>(fp.view(), ev, pts);
  }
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
    litestl::util::Vector<Point> pts;
    if (const auto ev = curves::surface(k_.geom, sr)) {
      select_points(f, *ev, pts);
    }
    /* numbered now: on a skeleton that isn't warm, select_points appended the
     * edges' flattening points to the same table first */
    it = face_span_.emplace(f.i, add_face_points(f, pts)).first;
  }
  const auto [off, n] = it->second;
  return std::span<const uint32_t>(ids_.data() + off, n);
}

template <geom::CoordType C> void Skeleton<C>::prepare_face_points(std::span<const uint32_t> faces)
{
  using litestl::attr::PoolRef;
  const auto &sv = k_.faces.template get<".f.surface">();
  /* the faces to do, and each one's place in the list of sampled surfaces */
  litestl::util::Vector<uint32_t> todo, surface_of;
  litestl::util::Vector<PoolRef> refs;
  litestl::util::Map<uint64_t, uint32_t> at;
  for (const uint32_t f : faces) {
    const PoolRef r = sv[f];
    if (r.none() || face_span_.find(f) != face_span_.end()) {
      continue;
    }
    const curves::KindOps *kind = curves::kind_of(r);
    const curves::SurfaceKindOps *ops = kind ? kind->as_surface() : nullptr;
    uint32_t s = NONE;
    if (ops && ops->samples_interior()) {
      const uint64_t key = uint64_t(r.pool) << 32 | r.slot;
      if (const uint32_t *had = at.lookup_ptr(key)) {
        s = *had;
      }
      else {
        s = uint32_t(refs.size());
        at.add_overwrite(key, s);
        refs.append(r);
      }
    }
    todo.append(f);
    surface_of.append(s);
  }
  if (frozen_ && todo.size() > 0) {
    fprintf(stderr, "ubertopo::Skeleton: face %u prepared after freeze()\n", todo[0]);
    abort();
  }
  litestl::util::Vector<litestl::util::UniquePtr<curves::SurfaceEval>> evs;
  evs.resize(refs.size());
  for_each_pulled(int(refs.size()), [&](int i) { evs[i] = curves::surface(k_.geom, refs[i]); });
  litestl::util::Vector<litestl::util::Vector<Point>> pts;
  litestl::util::Vector<uint8_t> ready;
  pts.resize(todo.size());
  ready.resize(todo.size());
  for_each_pulled(int(todo.size()), [&](int i) {
    const FaceRef f(todo[i]);
    ready[i] = edges_ready(f); /* else reading it here would insert */
    if (ready[i] && surface_of[i] != NONE && evs[int(surface_of[i])]) {
      select_points(f, *evs[int(surface_of[i])], pts[i]);
    }
  });
  for (int i = 0; i < int(todo.size()); i++) {
    const FaceRef f(todo[i]);
    if (!ready[i]) {
      (void)face_points(f);
    }
    else if (face_span_.find(f.i) == face_span_.end()) { /* a face may be listed twice */
      face_span_.emplace(f.i, add_face_points(f, pts[i]));
    }
  }
}

} // namespace ubertopo::topo
