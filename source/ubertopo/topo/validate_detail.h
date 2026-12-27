#pragma once

/* Validator internals shared by the full and the filtered geometric layers
 * (validate_geom.cc, validate_grid.cc). Not a public API. */

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

#include "litestl/util/vector.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/geom/segment_tri.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/face_grid.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/radial.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/side_winding.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/topo/validate.h"

namespace ubertopo::topo::vdetail {

namespace util = litestl::util;

/** The filter's TessCache (ValidateFilter::tess), or null. */
template <geom::CoordType C> const TessCache<C> *filter_tess(const ValidateFilter *flt)
{
  return flt ? static_cast<const TessCache<C> *>(flt->tess) : nullptr;
}

/** The axis for 2D tests on a face's points that don't read its T(f): the
 * stored axis of a projected face, else the dominant Newell axis. (T(f) has
 * an axis of its own: FaceTess::axis().) */
template <geom::CoordType C> int face_axis(const Complex<C> &k, FaceRef f, const geom::PolyView<C> &v)
{
  const int a = k.face_proj_axis(f);
  return a >= 0 ? a : geom::project_axis<C>(v);
}

/** Adds the sides that face region @p r: p is in r if its winding about them
 * is 1, or 0 for region 0. */
template <geom::CoordType C>
void add_region_sides(const Complex<C> &k, RegionRef r, Skeleton<C> &sk, FaceTess<C> &tess, SideWinding<C> &out)
{
  const auto &sn = k.faces.sides().template get<".fs.shell_next">();
  for (uint32_t s = k.regions.template get<".r.shell">()[r.i]; s != NONE; s = k.shells.template get<".s.next">()[s]) {
    for (uint32_t side = k.shells.template get<".s.first">()[s]; side != NONE; side = sn[side]) {
      out.add(k, side, sk, tess);
    }
  }
}

/** Windings about region 0's sides, from the faces along one short segment
 * through a grid, which must be up to date (validate_grid.cc). T(f) is read
 * from @p tess, a current TessCache (the grid's large faces' triangles by
 * index); without one, a private cache is built on first use. */
template <geom::CoordType C> class Region0Winding {
public:
  Region0Winding(const Complex<C> &k, const FaceGrid &grid, const TessCache<C> *tess) : k_(k), grid_(grid), tess_(tess)
  {
  }
  WindingResult winding(const geom::Point<C> &p);

private:
  const Complex<C> &k_;
  const FaceGrid &grid_;
  const TessCache<C> *tess_;
  TessCache<C> own_;
  SideWinding<C> about_;
};
extern template class Region0Winding<double>;
extern template class Region0Winding<float>;
extern template class Region0Winding<geom::Lattice>;

/** Does segment (p, q) (skeleton ids) of one face (or a wire) meet triangle t of another
 * face other than at shared vertices (@p shared_v) and along shared edges
 * (@p shared_e, only when (p, q) is a boundary edge)? */
template <geom::CoordType C, typename SharedV, typename SharedE>
bool bad_contact(const Skeleton<C> &sk,
                 uint32_t p,
                 uint32_t q,
                 bool pq_boundary,
                 const std::array<uint32_t, 3> &t,
                 SharedV &&shared_v,
                 SharedE &&shared_e)
{
  using P = geom::Point<C>;
  auto pos = [&](uint32_t v) -> const P & { return sk.pos(v); };
  const P &P0 = pos(p), &Q0 = pos(q), &A = pos(t[0]), &B = pos(t[1]), &Cc = pos(t[2]);
  const int op = geom::vol3<C>(A, B, Cc, P0), oq = geom::vol3<C>(A, B, Cc, Q0);
  if (op * oq > 0) {
    return false;
  }
  if (op == 0 && oq == 0) {
    /* coplanar: 2D in a projection where t is non-degenerate */
    int ax = -1;
    for (int a = 0; a < 3 && ax < 0; a++) {
      if (geom::orient2d_proj<C>(A, B, Cc, a) != 0) {
        ax = a;
      }
    }
    if (ax < 0) {
      return false;
    }
    for (const uint32_t e : {p, q}) {
      if (geom::in_coplanar_triangle_ext<C>(pos(e), A, B, Cc) && !shared_v(e)) {
        return true; /* a non-shared endpoint on or in t */
      }
    }
    const uint32_t te[3][2] = {{t[0], t[1]}, {t[1], t[2]}, {t[2], t[0]}};
    for (auto &e : te) {
      const geom::SegIsect s = geom::segments_intersect_proj<C>(P0, Q0, pos(e[0]), pos(e[1]), ax);
      if (s == geom::SegIsect::Proper) {
        return true;
      }
      if (s == geom::SegIsect::Overlap) {
        const bool same = (std::min(p, q) == std::min(e[0], e[1]) && std::max(p, q) == std::max(e[0], e[1]));
        if (!(same && pq_boundary && shared_e(p, q))) {
          return true;
        }
      }
      if (s == geom::SegIsect::Touch) {
        /* touching at a t vertex inside (p, q), or at p / q */
        for (const uint32_t tv : e) {
          if (tv != p && tv != q && geom::orient2d_proj<C>(P0, Q0, pos(tv), ax) == 0 &&
              geom::on_segment_collinear_proj<C>(pos(tv), P0, Q0, ax) && !shared_v(tv))
          {
            return true;
          }
        }
      }
    }
    return false;
  }
  if (op == 0 || oq == 0) {
    const uint32_t on = op == 0 ? p : q;
    return geom::in_coplanar_triangle_ext<C>(pos(on), A, B, Cc) && !shared_v(on);
  }
  /* strict crossing of t's plane at an interior point of (p, q) */
  const int e1 = geom::vol3<C>(P0, Q0, A, B), e2 = geom::vol3<C>(P0, Q0, B, Cc), e3 = geom::vol3<C>(P0, Q0, Cc, A);
  const bool pos_ = e1 > 0 || e2 > 0 || e3 > 0, neg = e1 < 0 || e2 < 0 || e3 < 0;
  return !(pos_ && neg); /* the crossing point lies in the closed triangle */
}

/** Loop checks of face @p f (with @p checks: simple, disjoint, holes inside
 * the outer loop) and its T(f) (face_tess.h) as skeleton-id triples (vertex
 * indices when the face has no curved edge). False if the face fails a check
 * or doesn't triangulate. With @p tess (a current TessCache), T(f) is read
 * from its entry and only the loops are gathered here (plan
 * 2026-12-02-uv-generation W1c); its corners map to @p sk's ids in order. */
template <geom::CoordType C>
bool face_checks_and_tris(const Complex<C> &k,
                          uint32_t f,
                          bool checks,
                          ValidationReport &rep,
                          util::Vector<std::array<uint32_t, 3>> &tris,
                          Skeleton<C> &sk,
                          const TessCache<C> *tess = nullptr)
{
  using ident::ElemKind;
  using VC = ValidateCode;
  tris.clear();
  FaceTess<C> own;
  FacePoints<C> gathered;
  const FacePoints<C> *fpp = nullptr;
  bool ok = false;
  int axis = -1;
  TessFace<C> e;
  if (tess) {
    e = tess->face(f);
    if (e.status != TessFaceStatus::Unbuilt) {
      /* T(f)'s corners in this pass's ids (FaceTess::build without the CDT) */
      const bool walked = gathered.gather_all(k, FaceRef(f), sk);
      if (gathered.pts.size() == e.pts.size()) {
        fpp = &gathered;
        ok = e.status != TessFaceStatus::NoTess;
        if (walked) {
          axis = k.face_proj_axis(FaceRef(f));
          if (axis < 0) {
            axis = planar_tess_axis<C>(gathered.view());
          }
        }
      }
    }
  }
  if (!fpp) {
    /* no cache, or an entry that isn't this face's (no editor path) */
    ok = own.build(k, FaceRef(f), sk) == TessStatus::Ok;
    fpp = &own.points();
    axis = own.axis();
  }
  const FacePoints<C> &fp = *fpp;
  const auto v = fp.view();
  if (checks && axis >= 0) {
    const uint32_t outer = geom::outer_loop_proj<C>(v, axis);
    /* a segment with a flattening point at either end belongs to a curved
     * edge's skeleton: a meeting that involves one is SkeletonDegenerate */
    auto skel_seg = [&](uint32_t l, size_t i) {
      const auto L = v.loop(l);
      const uint32_t o = v.off[l];
      return !sk.is_vertex(fp.ids[o + i]) || !sk.is_vertex(fp.ids[o + (i + 1) % L.size()]);
    };
    bool loops_ok = true, skel = false;
    for (uint32_t l = 0; l < v.loop_count() && loops_ok; l++) {
      const auto L1 = v.loop(l);
      for (uint32_t m = l; m < v.loop_count() && loops_ok; m++) {
        const auto L2 = v.loop(m);
        for (size_t i = 0; i < L1.size() && loops_ok; i++) {
          for (size_t j = (l == m ? i + 1 : 0); j < L2.size() && loops_ok; j++) {
            const bool adjacent = l == m && (j == i + 1 || (i == 0 && j == L1.size() - 1));
            const geom::SegIsect s = geom::segments_intersect_proj<C>(L1[i], L1[(i + 1) % L1.size()], L2[j],
                                                                      L2[(j + 1) % L2.size()], axis);
            if (adjacent ? (s == geom::SegIsect::Overlap || s == geom::SegIsect::Proper) : s != geom::SegIsect::None) {
              loops_ok = false;
              skel = skel_seg(l, i) || skel_seg(m, j);
            }
          }
        }
      }
    }
    if (!loops_ok) {
      rep.add(skel ? VC::SkeletonDegenerate : VC::LoopIntersection, ElemKind::Face, f);
      return false;
    }
    for (uint32_t l = 0; l < v.loop_count(); l++) {
      if (l == outer) {
        continue;
      }
      const uint32_t off[2] = {0, uint32_t(v.loop(outer).size())};
      const geom::PolyView<C> ov2{v.loop(outer), std::span<const uint32_t>(off, 2)};
      if (geom::point_in_poly_proj<C>(v.loop(l)[0], ov2, axis) != geom::PointClass::Inside) {
        rep.add(VC::HoleOutside, ElemKind::Face, f);
      }
    }
  }
  if (!ok) {
    if (checks) {
      rep.add(VC::LoopIntersection, ElemKind::Face, f);
    }
    return false;
  }
  const std::span<const geom::Triangle> ts = fpp == &gathered ? e.tris : own.triangles();
  for (const geom::Triangle &x : ts) {
    tris.append({fp.ids[x[0]], fp.ids[x[1]], fp.ids[x[2]]});
  }
  return true;
}

/** True if vertex @p v is a corner of face @p f (a disk and radial walk:
 * independent of the face's size). */
template <geom::CoordType C> bool vertex_on_face(const Complex<C> &k, uint32_t v, uint32_t f)
{
  bool on = false;
  k.for_each_edge_at(VertRef(v), [&](EdgeRef e) {
    k.for_each_radial(e, [&](CoedgeRef c) { on = on || k.face_of(c).i == f; });
  });
  return on;
}

/** True if an edge (a, b) bounds face @p f. */
template <geom::CoordType C> bool edge_on_face(const Complex<C> &k, uint32_t a, uint32_t b, uint32_t f)
{
  bool on = false;
  k.for_each_edge_at(VertRef(a), [&](EdgeRef e) {
    const auto vs = k.edge_verts(e);
    if ((vs[0].i == a && vs[1].i == b) || (vs[0].i == b && vs[1].i == a)) {
      k.for_each_radial(e, [&](CoedgeRef c) { on = on || k.face_of(c).i == f; });
    }
  });
  return on;
}

/** True if edge @p e bounds face @p f. */
template <geom::CoordType C> bool edge_bounds_face(const Complex<C> &k, EdgeRef e, uint32_t f)
{
  bool on = false;
  k.for_each_radial(e, [&](CoedgeRef c) { on = on || k.face_of(c).i == f; });
  return on;
}

/** vertex_on_face for skeleton ids (plan P4b §4.3): a flattening point is on
 * f when its edge bounds f; a face's interior point (P4c §5.4) is on its own
 * face only. */
template <geom::CoordType C> bool skel_point_on_face(const Complex<C> &k, Skeleton<C> &sk, uint32_t id, uint32_t f)
{
  if (sk.is_vertex(id)) {
    return vertex_on_face<C>(k, id, f);
  }
  if (sk.is_face_point(id)) {
    return sk.face_of_point(id).i == f;
  }
  return edge_bounds_face<C>(k, sk.edge_of(id), f);
}

/** edge_on_face for skeleton ids: (a, b) is a boundary segment of f, either a
 * straight edge (or a curved one with no interior points) between two
 * vertices, or two consecutive points of a curved edge bounding f. */
template <geom::CoordType C> bool skel_segment_on_face(const Complex<C> &k, Skeleton<C> &sk, uint32_t a, uint32_t b, uint32_t f)
{
  if (sk.is_vertex(a) && sk.is_vertex(b)) {
    bool on = false;
    k.for_each_edge_at(VertRef(a), [&](EdgeRef e) {
      const auto vs = k.edge_verts(e);
      if (((vs[0].i == a && vs[1].i == b) || (vs[0].i == b && vs[1].i == a)) && sk.interior(e).size() == 0) {
        on = on || edge_bounds_face<C>(k, e, f);
      }
    });
    return on;
  }
  EdgeRef e;
  return sk.consecutive(a, b, &e) && edge_bounds_face<C>(k, e, f);
}

/** The embedded-wire rule (plan P3b C5): a wire (p, q) embedded in face f
 * crosses no loop edge of f, overlaps none, passes through no corner of f,
 * and has its exact midpoint strictly inside f. */
template <geom::CoordType C>
bool embedded_wire_ok(const Complex<C> &k, uint32_t p, uint32_t q, uint32_t f, Skeleton<C> &sk)
{
  using P = geom::Point<C>;
  auto pos = [&](uint32_t v) -> const P & { return sk.pos(v); };
  FacePoints<C> fp;
  fp.gather(k, FaceRef(f), sk);
  const auto v = fp.view();
  const int axis = face_axis<C>(k, FaceRef(f), v);
  for (uint32_t l = 0; l < v.loop_count(); l++) {
    const auto L = v.loop(l);
    for (size_t i = 0; i < L.size(); i++) {
      const P &u = L[i], &t = L[(i + 1) % L.size()];
      const geom::SegIsect s = geom::segments_intersect_proj<C>(pos(p), pos(q), u, t, axis);
      if (s == geom::SegIsect::Proper || s == geom::SegIsect::Overlap) {
        return false;
      }
      if (geom::lex_compare<C>(u, pos(p)) != 0 && geom::lex_compare<C>(u, pos(q)) != 0 &&
          geom::orient2d_proj<C>(pos(p), pos(q), u, axis) == 0 &&
          geom::on_segment_collinear_proj<C>(u, pos(p), pos(q), axis))
      {
        return false; /* a corner of f on the wire */
      }
    }
  }
  util::Vector<P, 32> twice;
  for (const P &x : v.pts) {
    twice.append(P{x[0] + x[0], x[1] + x[1], x[2] + x[2]});
  }
  const geom::PolyView<C> v2{std::span<const P>(twice.data(), twice.size()), v.off};
  const P mid2{pos(p)[0] + pos(q)[0], pos(p)[1] + pos(q)[1], pos(p)[2] + pos(q)[2]};
  return geom::point_in_poly_proj<C>(mid2, v2, axis) == geom::PointClass::Inside;
}

/** True if the wire segment (p, q) only touches face @p g: one end, which
 * @p shared_v knows, is on it, and the other is off its plane by more than
 * the face's tolerance (flat_enough.h). bad_contact is exact, so for a face that
 * rounding has folded it can find such a wire in T(g) beside the end they share. */
template <geom::CoordType C, typename SharedV>
bool wire_leaves_face(const Complex<C> &k, FaceRef g, uint32_t p, uint32_t q, SharedV &&shared_v, Skeleton<C> &sk)
{
  if constexpr (kFlatTolerance<C>) {
    const bool on_p = shared_v(p);
    if (on_p == bool(shared_v(q)) || !k.faces.template get<".f.surface">()[g.i].none()) {
      return false;
    }
    const FaceFlatness flat = face_flatness<C>(k, g, sk);
    return flat.flat() && !flat.takes(geom::to_double3<C>(sk.pos(on_p ? q : p)));
  }
  return false;
}

/** Stored regions agree with a fresh build_regions on a copy: O(N), for the
 * full layer and for barriers. */
template <geom::CoordType C> void check_regions_fresh(const Complex<C> &k, ValidationReport &rep)
{
  using ident::ElemKind;
  Complex<C> copy = k;
  RegionReport rr;
  if (!build_regions(copy, rr)) {
    rep.add(ValidateCode::RegionsStale, ElemKind::Region, 0);
    return;
  }
  bool same = copy.regions.capacity() == k.regions.capacity() && copy.shells.capacity() == k.shells.capacity();
  for (uint32_t f = 0; same && f < k.faces.capacity(); f++) {
    if (!k.faces.live(f)) {
      continue;
    }
    for (uint32_t s = 0; s < 2 && same; s++) {
      const RegionRef r0 = k.region(FaceRef(f), s), r1 = copy.region(FaceRef(f), s);
      same = r0.i < k.regions.capacity() && r1.i < copy.regions.capacity() &&
             k.regions.template get<".id">()[r0.i] == copy.regions.template get<".id">()[r1.i] &&
             k.shell(FaceRef(f), s) == copy.shell(FaceRef(f), s);
    }
  }
  if (!same) {
    rep.add(ValidateCode::RegionsStale, ElemKind::Region, 0);
  }
}

} // namespace ubertopo::topo::vdetail
