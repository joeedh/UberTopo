#pragma once

/* Editor<C>: curved edges, surfaces and the geometry store (plan P4a W6,
 * §5.2; plan P4b W5, §5).
 * Template definitions, included only by editor.cc. */

#include <bit>
#include <cmath>

#include "ubertopo/topo/curve_geom.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/radial.h"

namespace ubertopo::topo {

namespace edit_detail {

/* doubles in op payloads: two words, low first */
inline void put_f64(litestl::util::Vector<uint32_t, 8> &u, double x)
{
  const uint64_t b = std::bit_cast<uint64_t>(x);
  u.append(uint32_t(b));
  u.append(uint32_t(b >> 32));
}
inline double get_f64(const uint32_t *w)
{
  return std::bit_cast<double>(uint64_t(w[0]) | (uint64_t(w[1]) << 32));
}
inline bool zero_bits(double x)
{
  return std::bit_cast<uint64_t>(x) == 0;
}

} // namespace edit_detail

template <geom::CoordType C>
EditCode Editor<C>::set_edge_curve(EdgeRef e, litestl::attr::PoolRef ref, double t0, double t1)
{
  Prim pr(*this, OpKind::SetEdgeCurve);
  if (pr.done) {
    return pr.code;
  }
  if (e.i >= k_.edges.capacity() || !k_.edges.live(e.i)) {
    return pr.fail(EditCode::DeadElement, ident::ElemKind::Edge, e.i);
  }
  if (ref.none()) {
    if (!edit_detail::zero_bits(t0) || !edit_detail::zero_bits(t1)) {
      return pr.fail(EditCode::BadArgument, ident::ElemKind::Edge, e.i, "a straight edge's range is (0, 0)");
    }
  }
  else {
    const char *why = nullptr;
    if (!edge_carrier(k_.geom, ref, t0, t1, nullptr, &why)) {
      return pr.fail(EditCode::BadArgument, ident::ElemKind::Edge, e.i, why);
    }
  }
  setE<".e.curve">(e, ref);
  setE<".e.range">(e, litestl::math::double2(t0, t1));
  /* the faces on e have a new skeleton (plan P4b §4.3): their coedges join
   * the commit filter, and the radial order is re-sorted about the new first
   * segment */
  if (k_.edge_coedge(e)) {
    k_.for_each_radial(e, [&](CoedgeRef c) { touch(Grp::Coedges, c.i); });
    set_dirty();
    const EditCode rc = resort_radial(e);
    if (rc != EditCode::Ok) {
      return pr.fail(rc, rep_.kind, rep_.index);
    }
  }
  pr.op.u.append(e.i);
  pr.op.u.append(ref.pool);
  pr.op.u.append(ref.slot);
  edit_detail::put_f64(pr.op.u, t0);
  edit_detail::put_f64(pr.op.u, t1);
  return pr.finish();
}

template <geom::CoordType C> EditCode Editor<C>::split_edge_at(EdgeRef e, double t, VertRef *v_out, EdgeRef *e_out)
{
  Prim pr(*this, OpKind::SplitEdgeAt);
  if (pr.done) {
    return pr.code;
  }
  if (e.i >= k_.edges.capacity() || !k_.edges.live(e.i)) {
    return pr.fail(EditCode::DeadElement, ident::ElemKind::Edge, e.i);
  }
  const litestl::attr::PoolRef ref = k_.edges.template get<".e.curve">()[e.i];
  if (ref.none()) {
    return pr.fail(EditCode::BadArgument, ident::ElemKind::Edge, e.i, "a straight edge: use split_edge");
  }
  const auto rg = k_.edges.template get<".e.range">()[e.i];
  const double t0 = rg[0], t1 = rg[1];
  if (!(std::fmin(t0, t1) < t && t < std::fmax(t0, t1))) {
    return pr.fail(EditCode::NotOnEdge, ident::ElemKind::Edge, e.i, "t is not strictly inside the range");
  }
  const auto c = edge_carrier(k_.geom, ref, t0, t1);
  if (!c) {
    return pr.fail(EditCode::BadArgument, ident::ElemKind::Edge, e.i, "the edge's carrier does not validate");
  }
  curves::Vec<3> x;
  c->eval(t, 0, &x);
  Point p;
  if (!round_point<C>(litestl::math::double3(x[0], x[1], x[2]), p)) {
    return pr.fail(EditCode::BadArgument, ident::ElemKind::Edge, e.i, "the point is not representable");
  }
  if (!geom::to_input<C>(p)) {
    return pr.fail(EditCode::BadCoordinate, ident::ElemKind::Edge, e.i, edit_detail::kBadCoordinate);
  }
  const auto vs = k_.edge_verts(e);
  if (geom::lex_compare<C>(p, k_.pos(vs[0])) == 0 || geom::lex_compare<C>(p, k_.pos(vs[1])) == 0) {
    return pr.fail(EditCode::NotOnEdge, ident::ElemKind::Edge, e.i, "the point rounds onto an end vertex");
  }
  const double frac = (t - t0) / (t1 - t0);
  VertRef v;
  EdgeRef e2;
  const EditCode sc = split_impl(pr, e, p, frac, &t, &v, &e2);
  if (sc != EditCode::Ok) {
    return sc;
  }
  if (e_out) {
    *e_out = e2;
  }
  /* the skeleton gained a corner at v: flat faces must stay flat */
  litestl::util::Vector<uint32_t, 8> faces;
  k_.for_each_radial(e, [&](CoedgeRef co) { faces.append(k_.face_of(co).i); });
  if (faces.size()) {
    set_dirty();
  }
  Skeleton<C> sk(k_);
  for (uint32_t f : faces) {
    const int was = k_.face_proj_axis(FaceRef(f));
    if (was < 0) {
      FacePoints<C> fv, fp;
      bool degenerate = false;
      if (!fv.gather(k_, FaceRef(f)) || !fp.gather(k_, FaceRef(f), sk) ||
          (!face_planar_rule<C>(fv.view(), fp.view(), &degenerate) &&
           !face_flat_enough<C>(fv.view(), fp.view())) ||
          degenerate)
      {
        rep_.off = face_flatness<C>(fv.view(), fp.view()).off();
        return pr.fail(EditCode::NonPlanarFace, ident::ElemKind::Face, f);
      }
    }
    if constexpr (kFlatTolerance<C>) {
      EditCode rc = fix_projection(FaceRef(f));
      if (rc == EditCode::Ok && k_.face_proj_axis(FaceRef(f)) != was) {
        rc = resort_face_edges(FaceRef(f));
      }
      if (rc != EditCode::Ok) {
        return pr.fail(rc, rep_.kind, rep_.index);
      }
    }
  }
  /* both pieces sort about their own first skeleton segment */
  for (const EdgeRef x : {e, e2}) {
    if (x && k_.edge_coedge(x)) {
      const EditCode rc = resort_radial(x);
      if (rc != EditCode::Ok) {
        return pr.fail(rc, rep_.kind, rep_.index);
      }
    }
  }
  pr.op.u.append(e.i);
  edit_detail::put_f64(pr.op.u, t);
  if (v_out) {
    *v_out = v;
  }
  return pr.finish();
}

/* ---- surfaces (plan P4b §5.1) ---- */

template <geom::CoordType C> bool Editor<C>::edge_surfaced(EdgeRef e) const
{
  bool any = false;
  if (k_.edge_coedge(e)) {
    k_.for_each_radial(e, [&](CoedgeRef c) { any = any || surfaced(k_.face_of(c)); });
  }
  return any;
}

template <geom::CoordType C> bool Editor<C>::vert_surfaced(VertRef v) const
{
  bool any = false;
  k_.for_each_edge_at(v, [&](EdgeRef e) { any = any || edge_surfaced(e); });
  return any;
}

template <geom::CoordType C>
EditCode Editor<C>::set_face_surface(FaceRef f,
                                     litestl::attr::PoolRef ref,
                                     bool reversed,
                                     std::span<const std::pair<CoedgeRef, litestl::attr::PoolRef>> pcurves)
{
  using litestl::attr::PoolRef;
  Prim pr(*this, OpKind::SetFaceSurface);
  if (pr.done) {
    return pr.code;
  }
  if (f.i >= k_.faces.capacity() || !k_.faces.live(f.i)) {
    return pr.fail(EditCode::DeadElement, ident::ElemKind::Face, f.i);
  }
  /* refs the journal roots must be entries of the store */
  auto usable = [&](PoolRef r) { return r.none() || (litestl::attr::well_formed(r) && k_.geom.live(r)); };
  if (!usable(ref)) {
    return pr.fail(EditCode::BadArgument, ident::ElemKind::Face, f.i, "the surface is not a live store entry");
  }
  if (ref.none() && (reversed || !pcurves.empty())) {
    return pr.fail(EditCode::BadArgument, ident::ElemKind::Face, f.i, "no surface: no pcurves and not reversed");
  }
  {
    /* a kind with implicit pcurves stores none (plan P4c D4) */
    const curves::SurfaceKindOps *ops = ref.none() ? nullptr : curves::surface_kind_of(k_.geom, ref);
    if (ops && ops->implicit_pcurves() && !pcurves.empty()) {
      return pr.fail(EditCode::BadArgument, ident::ElemKind::Face, f.i, "the surface's pcurves are implicit");
    }
  }
  litestl::util::Vector<uint32_t, 32> cs;
  k_.for_each_loop(f, [&](LoopRef l) { k_.for_each_coedge(l, [&](CoedgeRef c) { cs.append(c.i); }); });
  litestl::util::Vector<PoolRef, 32> pcs;
  litestl::util::Vector<uint8_t, 32> listed;
  for (uint32_t j = 0; j < uint32_t(cs.size()); j++) {
    pcs.append(PoolRef{});
    listed.append(0);
  }
  for (const auto &[c, r] : pcurves) {
    uint32_t j = 0;
    while (j < uint32_t(cs.size()) && cs[j] != c.i) {
      j++;
    }
    if (j == uint32_t(cs.size())) {
      return pr.fail(EditCode::BadArgument, ident::ElemKind::Coedge, c.i, "not a coedge of the face");
    }
    if (listed[j]) {
      return pr.fail(EditCode::BadArgument, ident::ElemKind::Coedge, c.i, "a coedge is listed twice");
    }
    if (!usable(r)) {
      return pr.fail(EditCode::BadArgument, ident::ElemKind::Coedge, c.i, "the pcurve is not a live store entry");
    }
    listed[j] = 1;
    pcs[j] = r;
  }
  /* a sampled surface (a heightfield) puts interior points in the T(f) of a
   * face triangulated along z, so a change to or from one changes T(f)
   * (plan P4c §5.4) */
  auto sampled = [&](PoolRef r) {
    const curves::SurfaceKindOps *ops = r.none() ? nullptr : curves::surface_kind_of(k_.geom, r);
    return ops && ops->samples_interior();
  };
  const PoolRef old = k_.faces.template get<".f.surface">()[f.i];
  bool tess_changes = !(old == ref) && (sampled(old) || sampled(ref));
  if (tess_changes && k_.face_proj_axis(f) != 2) {
    /* a planar face whose T(f) runs along z gets the samples too */
    Skeleton<C> sk(k_);
    FacePoints<C> fp;
    tess_changes = k_.face_proj_axis(f) < 0 && fp.gather(k_, f, sk) && planar_tess_axis<C>(fp.view()) == 2;
  }
  setF<".f.surface">(f, ref);
  const uint8_t fl = k_.face_flags(f);
  setF<".f.flags">(f, uint8_t(reversed ? fl | face_flags::Reversed : fl & ~face_flags::Reversed));
  for (uint32_t j = 0; j < uint32_t(cs.size()); j++) {
    setC<".c.pcurve">(CoedgeRef(cs[j]), pcs[j]);
  }
  if (tess_changes) {
    /* the radial order of the face's edges reads T(f)'s apexes, and regions
     * read T(f) */
    set_dirty();
    const EditCode rc = resort_face_edges(f);
    if (rc != EditCode::Ok) {
      return pr.fail(rc, rep_.kind, rep_.index);
    }
  }
  pr.op.u.append(f.i);
  pr.op.u.append(ref.pool);
  pr.op.u.append(ref.slot);
  pr.op.u.append(reversed ? 1u : 0u);
  for (const auto &[c, r] : pcurves) {
    pr.op.u.append(c.i);
    pr.op.u.append(r.pool);
    pr.op.u.append(r.slot);
  }
  return pr.finish();
}

template <geom::CoordType C> EditCode Editor<C>::set_coedge_pcurve(CoedgeRef c, litestl::attr::PoolRef ref)
{
  Prim pr(*this, OpKind::SetCoedgePcurve);
  if (pr.done) {
    return pr.code;
  }
  if (c.i >= k_.coedges.capacity() || !k_.coedges.live(c.i)) {
    return pr.fail(EditCode::DeadElement, ident::ElemKind::Coedge, c.i);
  }
  if (!ref.none() && !(litestl::attr::well_formed(ref) && k_.geom.live(ref))) {
    return pr.fail(EditCode::BadArgument, ident::ElemKind::Coedge, c.i, "the pcurve is not a live store entry");
  }
  setC<".c.pcurve">(c, ref);
  pr.op.u.append(c.i);
  pr.op.u.append(ref.pool);
  pr.op.u.append(ref.slot);
  return pr.finish();
}

template <geom::CoordType C> EditCode Editor<C>::set_edge_tol(EdgeRef e, double tol)
{
  Prim pr(*this, OpKind::SetEdgeTol);
  if (pr.done) {
    return pr.code;
  }
  if (e.i >= k_.edges.capacity() || !k_.edges.live(e.i)) {
    return pr.fail(EditCode::DeadElement, ident::ElemKind::Edge, e.i);
  }
  if (!(tol >= 0 && tol <= k_.global.template get<".g.max_edge_tol">()[0])) {
    return pr.fail(EditCode::BadArgument, ident::ElemKind::Edge, e.i, "tolerance outside [0, .g.max_edge_tol]");
  }
  if (tol < k_.edges.template get<".e.tol">()[e.i]) {
    /* the checks at a vertex use the largest tolerance of its edges, so its
     * other edges and faces may have relied on this one */
    const auto vs = k_.edge_verts(e);
    recheck_vert(vs[0]);
    recheck_vert(vs[1]);
  }
  setE<".e.tol">(e, tol == 0 ? 0.0 : tol);
  pr.op.u.append(e.i);
  edit_detail::put_f64(pr.op.u, tol);
  return pr.finish();
}

template <geom::CoordType C>
bool Editor<C>::collect_internal(std::span<litestl::attr::RefRoot *const> extra, const char **err)
{
  litestl::util::Vector<litestl::attr::RefRoot *, 4> roots;
  std::unique_ptr<JournalRoots<C>> jr;
  if (journal_) {
    jr = std::make_unique<JournalRoots<C>>(*journal_, k_);
    roots.append(jr.get());
  }
  for (litestl::attr::RefRoot *r : extra) {
    roots.append(r);
  }
  const GeomRoots<C> gr(k_, litestl::util::span<litestl::attr::RefRoot *const>(roots.data(), roots.size()));
  return k_.geom.collect(gr.roots(), err);
}

template <geom::CoordType C> EditCode Editor<C>::collect_geometry(std::span<litestl::attr::RefRoot *const> extra)
{
  litestl::attr::WriteScope write_scope(guard_);
  rep_ = EditReport{};
  if (!sp_.empty()) {
    rep_.code = EditCode::OpenTransaction;
    return rep_.code;
  }
  /* a journal an outside write invalidated holds refs nothing may need */
  if (journal_ && (!journal_->done_.empty() || !journal_->undone_.empty()) &&
      k_.version() != journal_->expected_version_)
  {
    journal_->clear();
  }
  const char *err = nullptr;
  if (!collect_internal(extra, &err)) {
    rep_.code = EditCode::Invalid;
    rep_.detail = err;
    return rep_.code;
  }
  return EditCode::Ok;
}

template <geom::CoordType C> void Editor<C>::restore_snapshot(Complex<C> &&snapshot)
{
  litestl::attr::PoolStore live = std::move(k_.geom);
  k_ = std::move(snapshot);
  k_.geom = std::move(live);
}

} // namespace ubertopo::topo
