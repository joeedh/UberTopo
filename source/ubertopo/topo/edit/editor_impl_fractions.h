#pragma once

/* Editor<C>::split_edges: edges split at fractions of their length, many
 * edges and many cuts as one primitive (plan 2026-12-27-mesh-bands, stage 2).
 * split_edge takes a point that must be exactly on the edge, and a slanted
 * edge has almost no such points with double coordinates. Its faces are also
 * settled after each cut, so an edge with many cuts costs their product.
 * Included only by editor.cc. */

#include <algorithm>
#include <vector>

#include "ubertopo/topo/curve_geom.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/face_geom.h"

namespace ubertopo::topo {

namespace edit_detail {

/** The point of @p cut on the segment from @p a to @p b. False if the coordinate type can't hold it. */
template <geom::CoordType C>
bool cut_point(const EdgeCut &cut, const geom::Point<C> &a, const geom::Point<C> &b, geom::Point<C> &out)
{
  const litestl::math::double3 da = geom::to_double3<C>(a), db = geom::to_double3<C>(b);
  litestl::math::double3 p;
  for (int i = 0; i < 3; i++) {
    /* each coordinate moves one way as t rises, also after rounding */
    p[i] = i == cut.axis ? cut.at : da[i] + cut.t * (db[i] - da[i]);
  }
  return round_point<C>(p, out) && geom::to_input<C>(out);
}

/** True if @p q is another point than @p p, further on the way from @p a to @p b. Points on an edge don't always come
 * in lexicographic order. On an edge from (4, 0) to (3.9999999999999996, 4), one from the middle is rounded to x = 4:
 * then y tells it from the start, and y rises although x falls. So the first coordinate in which p and q differ has to
 * change as it does from a to b. */
template <geom::CoordType C>
bool further_on(const geom::Point<C> &p, const geom::Point<C> &q, const geom::Point<C> &a, const geom::Point<C> &b)
{
  for (int i = 0; i < 3; i++) {
    if (const int way = geom::CoordTraits<C>::compare(p, q, i)) {
      return way == geom::CoordTraits<C>::compare(a, b, i);
    }
  }
  return false;
}

} // namespace edit_detail

template <geom::CoordType C>
EditCode Editor<C>::split_edges(std::span<const EdgeCut> cuts, litestl::util::Vector<VertRef> *made,
                                std::span<const ident::PersistentId> keys)
{
  using ident::ElemKind;
  Prim pr(*this, OpKind::SplitEdges);
  if (pr.done) {
    return pr.code;
  }
  if (cuts.empty()) {
    return pr.fail(EditCode::BadArgument, ElemKind::Edge, NONE, "no cuts");
  }

  /* every check and every point before the first write */
  std::vector<Point> pts(cuts.size());
  std::vector<uint32_t> rows;
  for (size_t i = 0; i < cuts.size(); i++) {
    const EdgeCut &cut = cuts[i];
    const EdgeRef e = cut.edge;
    const bool first = i == 0 || cuts[i - 1].edge != e;
    if (first) {
      if (e.i >= k_.edges.capacity() || !k_.edges.live(e.i)) {
        return pr.fail(EditCode::DeadElement, ElemKind::Edge, e.i);
      }
      if (!k_.edges.template get<".e.curve">()[e.i].none()) {
        return pr.fail(EditCode::CurvedEdge, ElemKind::Edge, e.i);
      }
      if (edge_surfaced(e)) {
        return pr.fail(EditCode::SurfacedFace, ElemKind::Edge, e.i);
      }
      rows.push_back(e.i);
    }
    if (cut.axis < -1 || cut.axis > 2) {
      return pr.fail(EditCode::BadArgument, ElemKind::Edge, e.i, "axis must be 0, 1 or 2, or -1 for none");
    }
    if (!((first ? 0.0 : cuts[i - 1].t) < cut.t && cut.t < 1)) {
      return pr.fail(EditCode::NotOnEdge, ElemKind::Edge, e.i, "the fractions must rise, between 0 and 1");
    }
    const auto vs = k_.edge_verts(e);
    const Point &a = k_.pos(vs[0]), &b = k_.pos(vs[1]);
    if (!edit_detail::cut_point<C>(cut, a, b, pts[i])) {
      return pr.fail(EditCode::BadCoordinate, ElemKind::Edge, e.i, edit_detail::kBadCoordinate);
    }
    if (!edit_detail::further_on<C>(first ? a : pts[i - 1], pts[i], a, b) ||
        !edit_detail::further_on<C>(pts[i], b, a, b))
    {
      return pr.fail(EditCode::NotOnEdge, ElemKind::Edge, e.i, "too close to another cut or to an end of the edge");
    }
    if constexpr (!kFlatTolerance<C>) {
      if (!edit_detail::strictly_inside<C>(pts[i], a, b)) {
        return pr.fail(EditCode::NotOnEdge, ElemKind::Edge, e.i, "the coordinates can't hold a point there exactly");
      }
    }
  }
  std::sort(rows.begin(), rows.end());
  if (const auto it = std::adjacent_find(rows.begin(), rows.end()); it != rows.end()) {
    return pr.fail(EditCode::BadArgument, ElemKind::Edge, *it, "the cuts of one edge must be next to each other");
  }

  /* the faces round the edges, each once */
  std::vector<uint32_t> faces;
  for (const uint32_t e : rows) {
    k_.for_each_radial(EdgeRef(e), [&](CoedgeRef c) { faces.push_back(k_.face_of(c).i); });
  }
  std::sort(faces.begin(), faces.end());
  faces.erase(std::unique(faces.begin(), faces.end()), faces.end());

  for (size_t i = 0; i < cuts.size();) {
    size_t n = 1;
    while (i + n < cuts.size() && cuts[i + n].edge == cuts[i].edge) {
      n++;
    }
    const EditCode c = split_edge_run(cuts.subspan(i, n), pts.data() + i, keys, pr.op.ids, made);
    if (c != EditCode::Ok) {
      return pr.fail(c, rep_.kind, rep_.index);
    }
    i += n;
  }

  /* Every face is settled before any cycle is sorted: while one of two faces
   * that share an edge has no axis yet, both can seem to lie at the same angle
   * round it, which is refused as RadialTie. */
  std::vector<uint32_t> edges;
  for (const uint32_t f : faces) {
    const bool was = k_.face_proj_axis(FaceRef(f)) >= 0;
    if (const EditCode c = fix_projection(FaceRef(f)); c != EditCode::Ok) {
      return pr.fail(c, rep_.kind, rep_.index);
    }
    if (was || k_.face_proj_axis(FaceRef(f)) >= 0) {
      k_.for_each_loop(FaceRef(f), [&](LoopRef l) {
        k_.for_each_coedge(l, [&](CoedgeRef c) { edges.push_back(k_.edge_of(c).i); });
      });
    }
  }
  if (!edges.empty()) {
    set_dirty();
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    edit_detail::HalfPlanes<C> hp(k_); /* one cache: the geometry doesn't change here */
    for (const uint32_t e : edges) {
      if (const EditCode c = resort_radial(EdgeRef(e), {}, &hp, true); c != EditCode::Ok) {
        return pr.fail(c, rep_.kind, rep_.index);
      }
    }
  }

  for (const EdgeCut &cut : cuts) {
    pr.op.u.append(cut.edge.i);
    pr.op.u.append(uint32_t(cut.axis + 1));
    edit_detail::put_f64(pr.op.u, cut.t);
    edit_detail::put_f64(pr.op.u, cut.at);
  }
  return pr.finish();
}

template <geom::CoordType C>
EditCode Editor<C>::split_edge_run(std::span<const EdgeCut> cuts, const Point *pts,
                                   std::span<const ident::PersistentId> keys,
                                   litestl::util::Vector<ident::PersistentId, 4> &given,
                                   litestl::util::Vector<VertRef> *made)
{
  const uint32_t n = uint32_t(cuts.size());
  const EdgeRef e = cuts[0].edge;
  const auto vs = k_.edge_verts(e);
  const VertRef a = vs[0], b = vs[1];
  const ident::PersistentId eid = k_.edge_id(e);
  const auto members = radial_members(e);

  /* Keys from the edge's key and the place. An edge can come back with the key
   * it had before it was split (a face added to two of its corners), so a key
   * that is taken gets a number added until it is free. The journal keeps the
   * keys given, and a redo passes them in. */
  const auto free_key = [&](Grp g, std::string_view what, double t) {
    ident::PersistentId id = ident::derive(ident::tag::OpDerived, eid, what, t);
    if (given.size() < keys.size()) {
      id = keys[given.size()];
    }
    for (uint32_t i = 1; keys.empty() && id_used(g, id); i++) {
      id = ident::derive(ident::tag::OpDerived, eid, what, t, i);
    }
    given.append(id);
    return id;
  };
  std::vector<ident::PersistentId> vert_ids(n), edge_ids(n + 1);
  for (uint32_t i = 0; i <= n; i++) {
    edge_ids[i] = free_key(Grp::Edges, "split_edges.e", i == 0 ? 0.0 : cuts[i - 1].t);
    if (i < n) {
      vert_ids[i] = free_key(Grp::Verts, "split_edges.v", cuts[i].t);
    }
  }

  /* the vertices v[i], and the pieces p[0] = e from a to v[0], ..., p[n] from v[n - 1] to b */
  MixBuild vm, em;
  std::vector<VertRef> v(n);
  std::vector<EdgeRef> p(n + 1);
  for (uint32_t i = 0; i < n; i++) {
    v[i] = VertRef(alloc(Grp::Verts));
    setV<"pos">(v[i], pts[i]);
    setV<".id">(v[i], vert_ids[i]);
    if (members.size() == 0) { /* a wire's container and hint carry over (C1) */
      setV<".v.container">(v[i], k_.edges.template get<".e.container">()[e.i]);
      setV<".v.container_hint">(v[i], k_.edges.template get<".e.container_hint">()[e.i]);
    }
    vm.add(v[i].i, {{a.i, 1.0 - cuts[i].t}, {b.i, cuts[i].t}});
  }
  p[0] = e;
  em.add(e.i, {{e.i, cuts[0].t}});
  for (uint32_t i = 1; i <= n; i++) {
    p[i] = EdgeRef(alloc(Grp::Edges));
    setE<".e.vs">(p[i], U32x2{v[i - 1].i, i < n ? v[i].i : b.i});
    setE<".id">(p[i], edge_ids[i]);
    setE<".e.container">(p[i], k_.edges.template get<".e.container">()[e.i]);
    setE<".e.container_hint">(p[i], k_.edges.template get<".e.container_hint">()[e.i]);
    setE<".e.geom_flags">(p[i], k_.edges.template get<".e.geom_flags">()[e.i]);
    setE<".e.tol">(p[i], k_.edges.template get<".e.tol">()[e.i]);
    em.add(p[i].i, {{e.i, (i < n ? cuts[i].t : 1.0) - cuts[i - 1].t}});
  }
  disk_replace(e, 1, p[n], 1);
  setE<".e.vs">(e, U32x2{a.i, v[0].i});
  setE<".id">(e, edge_ids[0]);
  for (uint32_t i = 0; i < n; i++) {
    disk_insert(p[i], 1);
    disk_insert(p[i + 1], 0);
  }

  /* n new coedges for each coedge of e, in the same loop. The corners at new
   * vertices are mixed from the corners at the edge's own ends, not from each
   * other, so they don't depend on the number of cuts. As in split_impl, a
   * corner that moves to another coedge is a Split of weight 1. */
  MixBuild corners, moved;
  std::vector<uint32_t> twins(size_t(n) * members.size());
  for (uint32_t m = 0; m < uint32_t(members.size()); m++) {
    const CoedgeRef c = members[m], next = k_.next(c), prev = k_.prev(c);
    const LoopRef l = k_.loop_of(c);
    const bool forward = k_.sense(c);
    std::vector<CoedgeRef> on(n + 1); /* on[i] runs along p[i] */
    on[0] = c;
    for (uint32_t i = 1; i <= n; i++) {
      on[i] = CoedgeRef(alloc(Grp::Coedges));
      setC<".c.e">(on[i], p[i].i);
      setC<".c.l">(on[i], l.i);
      setC<".c.flags">(on[i], k_.coedges.template get<".c.flags">()[c.i]);
      setC<".c.v">(on[i], forward ? v[i - 1].i : i < n ? v[i].i : b.i);
      twins[size_t(i - 1) * members.size() + m] = on[i].i;
    }
    const auto link = [&](CoedgeRef x, CoedgeRef y) {
      setC<".c.next">(x, y.i);
      setC<".c.prev">(y, x.i);
    };
    if (forward) { /* c, on[1], ..., on[n], next */
      for (uint32_t i = 1; i <= n; i++) {
        link(on[i - 1], on[i]);
        const double t = cuts[i - 1].t;
        corners.add(on[i].i, {{c.i, 1.0 - t}, {next.i, t}});
      }
      link(on[n], next);
    }
    else { /* prev, on[n], ..., on[1], c */
      setC<".c.v">(c, v[0].i);
      link(prev, on[n]);
      moved.add(on[n].i, {{c.i, 1.0}});
      for (uint32_t i = n; i-- > 0;) {
        link(on[i + 1], on[i]);
        const double t = cuts[i].t;
        corners.add(on[i].i, {{c.i, t}, {next.i, 1.0 - t}});
      }
    }
    setL<".l.size">(l, k_.loop_size(l) + n);
  }
  for (uint32_t i = 1; i <= n; i++) {
    link_radial(p[i], std::span<const uint32_t>(twins.data() + size_t(i - 1) * members.size(), members.size()));
  }

  /* moved first: it reads c's corner before the Interp batch rewrites c */
  if (!propagate(Grp::Verts, PropEvent::Interp, vm) || !propagate(Grp::Edges, PropEvent::Split, em) ||
      !propagate(Grp::Coedges, PropEvent::Split, moved) || !propagate(Grp::Coedges, PropEvent::Interp, corners))
  {
    return fail_report(EditCode::PropagationFailed, ident::ElemKind::Edge, e.i);
  }
  for (uint32_t i = 0; i <= n; i++) {
    lineage_.push_back({eid, edge_ids[i], ident::ElemKind::Edge, LineageKind::Split});
    if (i < n) {
      lineage_.push_back({eid, vert_ids[i], ident::ElemKind::Vertex, LineageKind::Split});
      if (made) {
        made->append(v[i]);
      }
    }
  }
  return EditCode::Ok;
}

} // namespace ubertopo::topo
