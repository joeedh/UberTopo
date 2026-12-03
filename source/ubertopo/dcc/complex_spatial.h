#pragma once

/** \file
 * coredcc's Spatial and Invalidation for `ubertopo.Complex` blocks (plan
 * 2026-12-01-complex-spatial), so coredcc's scene can see a complex: its
 * bounds, and its vertices, edges and faces near a point.
 *
 * - Space: the complex's tile-local frame. The frame's origin isn't added;
 *   the object's transform carries it (§2.2), put there by
 *   `ubertopo.complex.newObject` (complex_object.h).
 * - Elements are rows: vertex rows (Point), edge rows (Edge), face rows
 *   (Face), as the complex is when asked (§2.1).
 * - Edges are their skeleton chains; faces are T(f), or their loop segments
 *   when T(f) fails. The bounds hold every point either can report: the
 *   vertices, the edges' flattening points and the faces' interior points
 *   (§2.2).
 * - Everything comes from the block's SpatialCache, refilled when the stamps
 *   of the columns it reads change (§2.3). A refill samples again only the
 *   faces whose loops or surface changed, so a drag doesn't resample a
 *   terrain. It reads the complex alone, never the editor, so a call changes
 *   nothing the document can see.
 * - Registered as one adaptor under the block's type name (§2.4).
 * - `pick` gives a pick's sink the same shapes, culled by the query's planes
 *   (plan 2026-12-02-complex-pick).
 * - `elementsInRegion` gives the rows of a domain that touch a region, for box
 *   select (plan 2026-12-03-complex-region).
 */

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/dcc/region_clip.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/face_tess.h"

#include "coredcc/base/iface/registry.h"
#include "coredcc/bvh/kernels.h"
#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/element_domain.h"
#include "coredcc/scene/nearest.h"
#include "coredcc/scene/pick.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>

namespace ubertopo::dcc {

namespace spatial_detail {

using d3 = litestl::math::double3;

inline d3 sub(const d3 &a, const d3 &b)
{
  return d3(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}
inline double dot(const d3 &a, const d3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline d3 axpy(const d3 &a, double t, const d3 &d)
{
  return d3(a[0] + t * d[0], a[1] + t * d[1], a[2] + t * d[2]);
}
inline double dist2(const d3 &a, const d3 &b)
{
  const d3 d = sub(a, b);
  return dot(d, d);
}

/** The point of segment [a, b] nearest to @p p. */
inline d3 closest_on_segment(const d3 &p, const d3 &a, const d3 &b)
{
  const d3 ab = sub(b, a);
  const double len2 = dot(ab, ab);
  if (!(len2 > 0)) {
    return a;
  }
  const double t = std::clamp(dot(sub(p, a), ab) / len2, 0.0, 1.0);
  return axpy(a, t, ab);
}

/** The point of triangle (a, b, c) nearest to @p p (Ericson, Real-Time
 * Collision Detection §5.1.5). A degenerate triangle gives a point of its
 * edges. */
inline d3 closest_on_triangle(const d3 &p, const d3 &a, const d3 &b, const d3 &c)
{
  const d3 ab = sub(b, a), ac = sub(c, a), ap = sub(p, a);
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0 && d2 <= 0) {
    return a;
  }
  const d3 bp = sub(p, b);
  const double d3_ = dot(ab, bp), d4 = dot(ac, bp);
  if (d3_ >= 0 && d4 <= d3_) {
    return b;
  }
  const double vc = d1 * d4 - d3_ * d2;
  if (vc <= 0 && d1 >= 0 && d3_ <= 0) {
    return axpy(a, d1 / (d1 - d3_), ab);
  }
  const d3 cp = sub(p, c);
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) {
    return c;
  }
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) {
    return axpy(a, d2 / (d2 - d6), ac);
  }
  const double va = d3_ * d6 - d5 * d4;
  if (va <= 0 && (d4 - d3_) >= 0 && (d5 - d6) >= 0) {
    return axpy(b, (d4 - d3_) / ((d4 - d3_) + (d5 - d6)), sub(c, b));
  }
  const double sum = va + vb + vc;
  if (!(std::abs(sum) > 0) || !std::isfinite(sum)) {
    /* degenerate: the nearest of its edges */
    const d3 e[3] = {closest_on_segment(p, a, b), closest_on_segment(p, b, c), closest_on_segment(p, c, a)};
    int best = 0;
    for (int i = 1; i < 3; i++) {
      if (dist2(p, e[i]) < dist2(p, e[best])) {
        best = i;
      }
    }
    return e[best];
  }
  const double v = vb / sum, w = vc / sum;
  return d3(a[0] + ab[0] * v + ac[0] * w, a[1] + ab[1] * v + ac[1] * w, a[2] + ab[2] * v + ac[2] * w);
}

/** Distance from @p p to box @p b; infinite for an empty box. */
inline double box_distance(const coredcc::Box3d &b, const d3 &p)
{
  if (b.empty()) {
    return INFINITY;
  }
  double s = 0;
  for (int i = 0; i < 3; i++) {
    const double d = p[i] < b.min[i] ? b.min[i] - p[i] : p[i] > b.max[i] ? p[i] - b.max[i] : 0.0;
    s += d * d;
  }
  return std::sqrt(s);
}

inline void include(coredcc::Box3d &b, const d3 &p)
{
  b.include(p[0], p[1], p[2]);
}

/** The stamps of every column the cache reads (§2.3): T(f)'s (tess_stamps), and the
 * vertices' and edges' `.live`, for lone vertices and wires. */
template <geom::CoordType C> std::array<uint64_t, 17> spatial_stamps(const topo::Complex<C> &k)
{
  const topo::TessStamps b = topo::tess_stamps(k);
  std::array<uint64_t, 17> s{};
  std::copy(b.begin(), b.end(), s.begin());
  s[15] = k.verts.template get<".live">().version();
  s[16] = k.edges.template get<".live">().version();
  return s;
}

inline void include(coredcc::Box3d &b, const coredcc::Box3d &o)
{
  if (!o.empty()) {
    b.include(o.min[0], o.min[1], o.min[2]);
    b.include(o.max[0], o.max[1], o.max[2]);
  }
}

/** Drops every kept edge and face when what their keys can't see moved: the
 * pool store (a collect may reuse a slot for another value) or the skeleton
 * tolerance. */
template <geom::CoordType C> void check_kept(SpatialCache<C> &sc, const topo::Complex<C> &k)
{
  const uint64_t gs = k.geom.version(), ts = k.global.template get<".g.skeleton_tol">().version();
  if (gs != sc.geom_stamp || ts != sc.tol_stamp) {
    sc.edge_entries.clear();
    sc.face_entries.clear();
    sc.geom_stamp = gs;
    sc.tol_stamp = ts;
  }
}

/** Brings the edge entries up to the complex, flattening only the edges whose
 * curve ref or range changed, and fills the chains and their boxes. */
template <geom::CoordType C> void refill_edges(SpatialCache<C> &sc, const topo::Complex<C> &k)
{
  using Entry = typename SpatialCache<C>::EdgeEntry;
  const auto &cv = k.edges.template get<".e.curve">();
  const auto &rv = k.edges.template get<".e.range">();
  const uint32_t E = k.edges.capacity();
  sc.edge_entries.resize(E);
  sc.edges.clear();
  sc.chain.clear();
  for (uint32_t e = 0; e < E; e++) {
    Entry &en = sc.edge_entries[e];
    if (!k.edges.live(e)) {
      en = Entry();
      continue;
    }
    const litestl::attr::PoolRef cr = cv[e];
    const auto rg = rv[e];
    const auto vs = k.edge_verts(topo::EdgeRef(e));
    /* a straight edge has no flattening, so its ends aren't part of its key */
    geom::Point<C> ends[2] = {};
    if (!cr.none()) {
      ends[0] = k.pos(vs[0]);
      ends[1] = k.pos(vs[1]);
    }
    if (!(en.live && en.curve == cr && en.range[0] == rg[0] && en.range[1] == rg[1] &&
          geom::lex_compare<C>(en.ends[0], ends[0]) == 0 && geom::lex_compare<C>(en.ends[1], ends[1]) == 0))
    {
      en = Entry();
      en.live = true;
      en.curve = cr;
      en.range[0] = rg[0];
      en.range[1] = rg[1];
      en.ends[0] = ends[0];
      en.ends[1] = ends[1];
      en.gen = ++sc.next_gen;
      if (!cr.none()) {
        topo::Skeleton<C> &sk = *sc.sk;
        for (uint32_t id : sk.interior(topo::EdgeRef(e))) {
          en.interior.append(geom::to_double3<C>(sk.pos(id)));
        }
        sc.edge_flattens++;
      }
    }
    typename SpatialCache<C>::Run r;
    r.row = e;
    r.first = uint32_t(sc.chain.size());
    auto add = [&](const d3 &p) {
      sc.chain.append(p);
      include(r.box, p);
    };
    add(sc.pts[vs[0].i]);
    for (const d3 &p : en.interior) {
      add(p);
    }
    add(sc.pts[vs[1].i]);
    r.count = uint32_t(sc.chain.size()) - r.first;
    include(sc.box, r.box);
    sc.edges.append(r);
  }
}

/** Brings the face entries up to the complex, sampling only the faces whose
 * key changed, and adds their interior points' boxes to the bounds. */
template <geom::CoordType C> void refill_faces(SpatialCache<C> &sc, const topo::Complex<C> &k)
{
  using Entry = typename SpatialCache<C>::FaceEntry;
  const auto &surf = k.faces.template get<".f.surface">();
  const uint32_t F = k.faces.capacity();
  sc.face_entries.resize(F);
  topo::FacePoints<C> fp;
  litestl::util::Vector<uint32_t, 32> les;
  litestl::util::Vector<uint64_t, 32> gens;
  for (uint32_t f = 0; f < F; f++) {
    Entry &e = sc.face_entries[f];
    if (!k.faces.live(f)) {
      e = Entry();
      continue;
    }
    const topo::FaceRef fr(f);
    /* the loops' stored vertices only: nothing is flattened for the key */
    const bool gathered = fp.gather(k, fr);
    les.clear();
    gens.clear();
    for (uint32_t c : fp.owner) {
      const topo::CoedgeRef cr(c);
      const uint32_t ed = k.edge_of(cr).i;
      les.append(ed << 1 | uint32_t(k.sense(cr)));
      gens.append(sc.edge_entries[ed].gen);
    }
    const litestl::attr::PoolRef sr = surf[f];
    const int axis = k.face_proj_axis(fr);
    bool same = e.live && e.surface == sr && e.axis == axis && e.gathered == gathered &&
                e.loop_off.size() == fp.off.size() && e.loop_pts.size() == fp.pts.size() &&
                e.loop_edges.size() == les.size();
    for (size_t i = 0; same && i < fp.off.size(); i++) {
      same = e.loop_off[i] == fp.off[i];
    }
    for (size_t i = 0; same && i < les.size(); i++) {
      same = e.loop_edges[i] == les[i] && e.loop_gens[i] == gens[i];
    }
    for (size_t i = 0; same && i < fp.pts.size(); i++) {
      same = geom::lex_compare<C>(e.loop_pts[i], fp.pts[i]) == 0;
    }
    if (!same) {
      e = Entry();
      e.live = true;
      e.surface = sr;
      e.axis = axis;
      e.gathered = gathered;
      for (const auto &p : fp.pts) {
        e.loop_pts.append(p);
      }
      for (uint32_t o : fp.off) {
        e.loop_off.append(o);
      }
      for (size_t i = 0; i < les.size(); i++) {
        e.loop_edges.append(les[i]);
        e.loop_gens.append(gens[i]);
      }
      if (!sr.none()) {
        topo::Skeleton<C> &sk = *sc.sk;
        for (uint32_t id : sk.face_points(fr)) {
          include(e.sample_box, geom::to_double3<C>(sk.pos(id)));
        }
        sc.face_samples++;
      }
    }
    include(sc.box, e.sample_box);
  }
}

/** Refills the vertices, edges and bounds if a stamp moved, flattening and
 * sampling again only the edges and faces whose keys changed (§2.3). */
template <geom::CoordType C> SpatialCache<C> &current(const ComplexBlock<C> &b)
{
  SpatialCache<C> &sc = b.spatial_cache();
  const topo::Complex<C> &k = b.complex();
  const std::array<uint64_t, 17> st = spatial_stamps(k);
  if (sc.filled && sc.stamps == st) {
    return sc;
  }
  sc.filled = false;
  sc.faces_filled = false;
  sc.fills++;
  sc.stamps = st;
  check_kept(sc, k);
  /* a fresh skeleton: it flattens and samples only what changed */
  sc.sk = std::make_unique<topo::Skeleton<C>>(k);
  sc.pts.clear();
  sc.pts.resize(k.verts.capacity());
  sc.verts.clear();
  sc.box = coredcc::Box3d();
  k.verts.for_each_live([&](uint32_t v) {
    sc.verts.append(v);
    sc.pts[v] = geom::to_double3<C>(k.pos(topo::VertRef(v)));
    include(sc.box, sc.pts[v]);
  });
  refill_edges(sc, k);
  refill_faces(sc, k);
  sc.filled = true;
  return sc;
}

/** current(), then the faces if they aren't filled yet. */
template <geom::CoordType C> SpatialCache<C> &current_faces(const ComplexBlock<C> &b)
{
  SpatialCache<C> &sc = current(b);
  if (sc.faces_filled) {
    return sc;
  }
  const topo::Complex<C> &k = b.complex();
  topo::FaceTess<C> tess;
  for (uint32_t f = 0; f < uint32_t(sc.face_entries.size()); f++) {
    auto &r = sc.face_entries[f];
    if (!r.live || r.tess_filled) {
      continue;
    }
    r.tess_filled = true;
    r.tris = false;
    r.tess_pts.clear();
    r.tess_box = coredcc::Box3d();
    auto add = [&](const geom::Point<C> &p) {
      const d3 q = geom::to_double3<C>(p);
      r.tess_pts.append(q);
      include(r.tess_box, q);
    };
    if (tess.build(k, topo::FaceRef(f), *sc.sk) == topo::TessStatus::Ok && !tess.triangles().empty()) {
      r.tris = true;
      for (const geom::Triangle &t : tess.triangles()) {
        for (int i = 0; i < 3; i++) {
          add(tess.corner(t, i));
        }
      }
    }
    else {
      /* no T(f): the loops' segments (§2.2) */
      const topo::FacePoints<C> &fp = tess.points();
      for (uint32_t l = 0; l + 1 < fp.off.size(); l++) {
        const uint32_t lo = fp.off[l], hi = fp.off[l + 1];
        for (uint32_t i = lo; i < hi; i++) {
          add(fp.pts[i]);
          add(fp.pts[i + 1 < hi ? i + 1 : lo]);
        }
      }
    }
  }
  sc.faces_filled = true;
  return sc;
}

/* ---- the slots ---- */

template <geom::CoordType C> coredcc::Box3d local_bounds(const ComplexBlock<C> &b)
{
  return current(b).box;
}

template <geom::CoordType C> uint32_t domains(const ComplexBlock<C> &)
{
  return coredcc::domainBit(coredcc::ElementDomain::Point) | coredcc::domainBit(coredcc::ElementDomain::Edge) |
         coredcc::domainBit(coredcc::ElementDomain::Face);
}

/** The nearest point of each element near enough, to the sink, in ascending
 * rows. An element is skipped only when its box is strictly farther than the
 * sink's radius (§2.4). */
template <geom::CoordType C>
void closest_elements(const ComplexBlock<C> &b, const coredcc::NearQuery &query, coredcc::NearSink &sink)
{
  const d3 &q = query.point();
  auto far = [&](const coredcc::Box3d &box) { return box_distance(box, q) > sink.radius(); };
  switch (query.domain()) {
    case coredcc::ElementDomain::Point: {
      const SpatialCache<C> &sc = current(b);
      for (uint32_t v : sc.verts) {
        if (v > uint32_t(INT32_MAX)) {
          break;
        }
        const d3 &p = sc.pts[v];
        if (!(std::sqrt(dist2(p, q)) > sink.radius())) {
          sink.add(int32_t(v), p);
        }
      }
      break;
    }
    case coredcc::ElementDomain::Edge: {
      const SpatialCache<C> &sc = current(b);
      for (const auto &r : sc.edges) {
        if (r.row > uint32_t(INT32_MAX)) {
          break;
        }
        if (far(r.box)) {
          continue;
        }
        d3 best = sc.chain[r.first];
        double bd = dist2(best, q);
        for (uint32_t i = r.first; i + 1 < r.first + r.count; i++) {
          const d3 c = closest_on_segment(q, sc.chain[i], sc.chain[i + 1]);
          const double d = dist2(c, q);
          if (d < bd) {
            bd = d;
            best = c;
          }
        }
        sink.add(int32_t(r.row), best);
      }
      break;
    }
    case coredcc::ElementDomain::Face: {
      const SpatialCache<C> &sc = current_faces(b);
      for (uint32_t f = 0; f < uint32_t(sc.face_entries.size()); f++) {
        if (f > uint32_t(INT32_MAX)) {
          break;
        }
        const auto &r = sc.face_entries[f];
        const auto &fp = r.tess_pts;
        if (!r.live || fp.size() == 0 || far(r.tess_box)) {
          continue;
        }
        d3 best = fp[0];
        double bd = dist2(best, q);
        const size_t step = r.tris ? 3 : 2;
        for (size_t i = 0; i + step <= fp.size(); i += step) {
          const d3 c = r.tris ? closest_on_triangle(q, fp[i], fp[i + 1], fp[i + 2]) : closest_on_segment(q, fp[i], fp[i + 1]);
          const double d = dist2(c, q);
          if (d < bd) {
            bd = d;
            best = c;
          }
        }
        sink.add(int32_t(f), best);
      }
      break;
    }
    default:
      break;
  }
}

/** Whether the box [lo, hi] is certainly outside one of the planes. */
inline bool outside_any(std::span<const coredcc::BvhPlane> planes, const double *lo, const double *hi)
{
  for (const coredcc::BvhPlane &pl : planes) {
    if (coredcc::bvh::boxOutside(lo, hi, pl)) {
      return true;
    }
  }
  return false;
}

inline bool outside_any(std::span<const coredcc::BvhPlane> planes, const coredcc::Box3d &b)
{
  const double lo[3] = {b.min[0], b.min[1], b.min[2]}, hi[3] = {b.max[0], b.max[1], b.max[2]};
  return outside_any(planes, lo, hi);
}

/** Whether the box of @p n points is certainly outside one of the planes. */
inline bool outside_any(std::span<const coredcc::BvhPlane> planes, const d3 *p, int n)
{
  double lo[3] = {p[0][0], p[0][1], p[0][2]}, hi[3] = {lo[0], lo[1], lo[2]};
  for (int i = 1; i < n; i++) {
    for (int a = 0; a < 3; a++) {
      lo[a] = std::min(lo[a], p[i][a]);
      hi[a] = std::max(hi[a], p[i][a]);
    }
  }
  return outside_any(planes, lo, hi);
}

/**
 * The shapes that may be near the cursor, to a pick's sink (plan
 * 2026-12-02-complex-pick §2): vertices as points, edges as their chains'
 * segments, faces as T(f)'s triangles or their loop segments. Faces are given
 * whenever occlusion is on, so they hide what is behind them even when faces
 * aren't wanted. Elements, then each segment and triangle, are culled by the
 * query's planes; @p cull false gives everything, for tests.
 */
template <geom::CoordType C>
void pick(const ComplexBlock<C> &b, const coredcc::PickQuery &query, coredcc::PickSink &sink, bool cull = true)
{
  using coredcc::ElementDomain;
  const std::span<const coredcc::BvhPlane> planes = cull ? query.planes() : std::span<const coredcc::BvhPlane>();
  const bool faces = query.wants(ElementDomain::Face) || query.occlusion();
  const SpatialCache<C> &sc = faces ? current_faces(b) : current(b);
  if (query.wants(ElementDomain::Point)) {
    for (uint32_t v : sc.verts) {
      if (v > uint32_t(INT32_MAX)) {
        break;
      }
      const d3 &p = sc.pts[v];
      if (outside_any(planes, &p, 1)) {
        continue;
      }
      sink.element(ElementDomain::Point, int32_t(v));
      sink.point(p);
    }
  }
  if (query.wants(ElementDomain::Edge)) {
    for (const auto &r : sc.edges) {
      if (r.row > uint32_t(INT32_MAX)) {
        break;
      }
      if (outside_any(planes, r.box)) {
        continue;
      }
      sink.element(ElementDomain::Edge, int32_t(r.row));
      for (uint32_t i = r.first; i + 1 < r.first + r.count; i++) {
        if (!outside_any(planes, &sc.chain[i], 2)) {
          sink.segment(sc.chain[i], sc.chain[i + 1]);
        }
      }
    }
  }
  if (!faces) {
    return;
  }
  const bool want_faces = query.wants(ElementDomain::Face);
  for (uint32_t f = 0; f < uint32_t(sc.face_entries.size()); f++) {
    if (f > uint32_t(INT32_MAX)) {
      break;
    }
    const auto &r = sc.face_entries[f];
    const auto &fp = r.tess_pts;
    /* loop segments are thin and never occlude, so only a wanted face gives them */
    if (!r.live || fp.size() == 0 || r.tess_box.empty() || (!r.tris && !want_faces) || outside_any(planes, r.tess_box))
    {
      continue;
    }
    /* every time: the sink keeps a hit by the domain last set */
    sink.element(ElementDomain::Face, int32_t(f));
    const int step = r.tris ? 3 : 2;
    for (size_t i = 0; i + step <= fp.size(); i += step) {
      if (outside_any(planes, &fp[i], step)) {
        continue;
      }
      if (r.tris) {
        sink.triangle(fp[i], fp[i + 1], fp[i + 2]);
      }
      else {
        sink.segment(fp[i], fp[i + 1]);
      }
    }
  }
}

/**
 * The live elements of @p domain with a point of their shown geometry (as
 * `pick` gives it) in the query's region, by ascending row (plan
 * 2026-12-03-complex-region §2). Elements are culled by their boxes, and an
 * element whose box is inside every plane is taken whole; @p cull false tests
 * every shape, for tests. Both give the same answer (region_clip.h).
 */
template <geom::CoordType C>
litestl::util::Vector<int32_t>
elements_in_region(const ComplexBlock<C> &b, const coredcc::RegionQuery &query, coredcc::ElementDomain domain,
                   bool cull = true)
{
  using coredcc::ElementDomain;
  const region::Planes planes = query.planes();
  litestl::util::Vector<int32_t> out;
  /* the box tests, or -1 when the shapes decide */
  auto by_box = [&](const coredcc::Box3d &box) {
    if (!cull) {
      return -1;
    }
    if (outside_any(planes, box)) {
      return 0;
    }
    return region::inside_all(planes, box) ? 1 : -1;
  };
  switch (domain) {
    case ElementDomain::Point: {
      const SpatialCache<C> &sc = current(b);
      for (uint32_t v : sc.verts) {
        if (v > uint32_t(INT32_MAX)) {
          break;
        }
        if (region::point_in(planes, sc.pts[v])) {
          out.append(int32_t(v));
        }
      }
      break;
    }
    case ElementDomain::Edge: {
      const SpatialCache<C> &sc = current(b);
      for (const auto &r : sc.edges) {
        if (r.row > uint32_t(INT32_MAX)) {
          break;
        }
        int in = by_box(r.box);
        for (uint32_t i = r.first; in < 0 && i + 1 < r.first + r.count; i++) {
          in = region::segment_in(planes, sc.chain[i], sc.chain[i + 1]) ? 1 : -1;
        }
        if (in > 0) {
          out.append(int32_t(r.row));
        }
      }
      break;
    }
    case ElementDomain::Face: {
      const SpatialCache<C> &sc = current_faces(b);
      for (uint32_t f = 0; f < uint32_t(sc.face_entries.size()); f++) {
        if (f > uint32_t(INT32_MAX)) {
          break;
        }
        const auto &r = sc.face_entries[f];
        const auto &fp = r.tess_pts;
        /* pick's guards, before any box is tested */
        if (!r.live || fp.size() == 0 || r.tess_box.empty()) {
          continue;
        }
        int in = by_box(r.tess_box);
        const size_t step = r.tris ? 3 : 2;
        for (size_t i = 0; in < 0 && i + step <= fp.size(); i += step) {
          const bool hit = r.tris ? region::triangle_in(planes, fp[i], fp[i + 1], fp[i + 2])
                                  : region::segment_in(planes, fp[i], fp[i + 1]);
          in = hit ? 1 : -1;
        }
        if (in > 0) {
          out.append(int32_t(f));
        }
      }
      break;
    }
    default:
      break;
  }
  return out;
}

template <geom::CoordType C> void invalidate(ComplexBlock<C> &b, uint32_t)
{
  b.spatial_cache().drop();
}

/* Adaptor functions with the exact signatures BIND_ADAPTOR_METHOD takes. */
template <geom::CoordType C> struct Slots {
  static coredcc::Box3d localBounds(const ComplexBlock<C> &b)
  {
    return local_bounds(b);
  }
  static uint32_t domainsOf(const ComplexBlock<C> &b)
  {
    return domains(b);
  }
  static void closestElements(const ComplexBlock<C> &b, const coredcc::NearQuery &q, coredcc::NearSink &s)
  {
    closest_elements(b, q, s);
  }
  static void pickShapes(const ComplexBlock<C> &b, const coredcc::PickQuery &q, coredcc::PickSink &s)
  {
    pick(b, q, s);
  }
  static litestl::util::Vector<int32_t>
  regionElements(const ComplexBlock<C> &b, const coredcc::RegionQuery &q, coredcc::ElementDomain d)
  {
    return elements_in_region(b, q, d);
  }
  static void invalidateKinds(ComplexBlock<C> &b, uint32_t kinds)
  {
    invalidate(b, kinds);
  }
};

} // namespace spatial_detail

/** Registers Spatial and Invalidation for complex blocks under the block's
 * type name (one adaptor, so the first registration binds every slot). */
template <geom::CoordType C> coredcc::Status register_complex_spatial(coredcc::Runtime &rt)
{
  using S = spatial_detail::Slots<C>;
  auto bind = [](coredcc::lbt::Struct<ComplexBlock<C>> *st) {
    BIND_ADAPTOR_METHOD(st, localBounds, S::localBounds, MARGS());
    BIND_ADAPTOR_METHOD(st, domains, S::domainsOf, MARGS());
    BIND_ADAPTOR_METHOD(st, closestElements, S::closestElements, MARGS("query", "sink"));
    BIND_ADAPTOR_METHOD(st, pick, S::pickShapes, MARGS("query", "sink"));
    BIND_ADAPTOR_METHOD(st, elementsInRegion, S::regionElements, MARGS("query", "domain"));
    BIND_ADAPTOR_METHOD(st, invalidate, S::invalidateKinds, MARGS("kinds"));
  };
  if (coredcc::Status s = coredcc::registerAdaptor<coredcc::Spatial, ComplexBlock<C>>(rt, complex_type_name<C>(), bind);
      !s.ok())
  {
    return s;
  }
  return coredcc::registerAdaptor<coredcc::Invalidation, ComplexBlock<C>>(rt, complex_type_name<C>(), bind);
}

} // namespace ubertopo::dcc
