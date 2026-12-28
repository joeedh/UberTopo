#pragma once

/* Editor<C>: disk and radial cycle maintenance (plan P3 §3.4, C4, C5).
 * Template definitions, included only by editor.cc.
 *
 * Disk cycles: .e.disk[2·slot] = prev, [2·slot + 1] = next, entries packed
 * (edge << 1) | slot. A new edge is inserted just before the vertex's .v.e
 * entry (at the end of the walk). Radial cycles are always re-sorted from
 * geometry with radial_order() (the same rule as the builder and the
 * validator), so .e.c is the coedge whose face has the smallest ID. */

#include <algorithm>
#include <map>
#include <optional>
#include <unordered_set>
#include <vector>

#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/radial.h"

namespace ubertopo::topo {

namespace edit_detail {

/** Half-planes of coedges for radial_order (planar rule or T(f) triangle),
 * on the refined skeleton (plan P4b §4.3). */
template <geom::CoordType C> struct HalfPlanes {
  const Complex<C> &k;
  Skeleton<C> sk;
  std::map<uint32_t, FaceFrame> frames;
  std::map<uint32_t, std::vector<std::pair<CoedgeRef, geom::Point<C>>>> third; /* sorted by coedge */
  FaceRef failed; /* the face whose half-plane couldn't be formed */

  explicit HalfPlanes(const Complex<C> &kk) : k(kk), sk(kk) {}

  bool operator()(CoedgeRef c, geom::HalfPlane<C> &h)
  {
    const FaceRef f = k.face_of(c);
    if (half_planes_from_tess<C>(k, f, sk)) {
      auto it = third.find(f.i);
      if (it == third.end()) {
        litestl::util::Vector<std::pair<CoedgeRef, geom::Point<C>>> tv;
        std::vector<std::pair<CoedgeRef, geom::Point<C>>> v;
        if (projected_third_vertices<C>(k, f, tv, sk)) {
          for (const auto &x : tv) {
            v.push_back(x);
          }
          std::stable_sort(v.begin(), v.end(), [](const auto &x, const auto &y) { return x.first.i < y.first.i; });
        }
        it = third.emplace(f.i, std::move(v)).first;
      }
      const auto &v = it->second;
      const auto at = std::lower_bound(v.begin(), v.end(), c.i, [](const auto &x, uint32_t i) { return x.first.i < i; });
      if (at != v.end() && at->first == c) {
        h.q = at->second;
        h.s = 1; /* T(f) triangles lie on the interior side */
        return true;
      }
      failed = f;
      return false;
    }
    auto it = frames.find(f.i);
    if (it == frames.end()) {
      FacePoints<C> fp;
      fp.gather(k, f, sk);
      it = frames.emplace(f.i, face_frame<C>(fp.view())).first;
    }
    if (!coedge_half_plane<C>(k, c, it->second, h, &sk)) {
      failed = f;
      return false;
    }
    return true;
  }
};

/** fn(EdgeRef) -> EditCode for the edges of face @p f that aren't in @p seen,
 * in the order of its loops, and adds them to it. Stops at the first code that
 * isn't Ok and returns it. With one set for many faces, an edge is sorted once
 * and not again for the face on its other side. */
template <geom::CoordType C, typename F>
EditCode each_new_edge(const Complex<C> &k, FaceRef f, std::unordered_set<uint32_t> &seen, F &&fn)
{
  EditCode code = EditCode::Ok;
  k.for_each_loop(f, [&](LoopRef l) {
    k.for_each_coedge(l, [&](CoedgeRef c) {
      const EdgeRef e = k.edge_of(c);
      if (code == EditCode::Ok && seen.insert(e.i).second) {
        code = fn(e);
      }
    });
  });
  return code;
}

} // namespace edit_detail

template <geom::CoordType C> void Editor<C>::disk_insert(EdgeRef e, uint32_t slot)
{
  const VertRef v = k_.edge_verts(e)[slot];
  const EdgeRef first = k_.vert_edge(v);
  const uint32_t me = disk_pack(e.i, slot);
  if (!first) {
    set_disk(e, 2 * slot, me);
    set_disk(e, 2 * slot + 1, me);
    setV<".v.e">(v, e.i);
    return;
  }
  const uint32_t fs = edge_slot(first, v);
  const uint32_t first_p = disk_pack(first.i, fs);
  const uint32_t last_p = k_.edges.template get<".e.disk">()[first.i][2 * fs];
  set_disk(e, 2 * slot, last_p);
  set_disk(e, 2 * slot + 1, first_p);
  set_disk(EdgeRef(disk_edge(last_p)), 2 * disk_slot(last_p) + 1, me);
  set_disk(first, 2 * fs, me);
}

template <geom::CoordType C> void Editor<C>::disk_remove(EdgeRef e, uint32_t slot)
{
  const VertRef v = k_.edge_verts(e)[slot];
  const uint32_t me = disk_pack(e.i, slot);
  const U32x4 d = k_.edges.template get<".e.disk">()[e.i];
  const uint32_t p = d[2 * slot], n = d[2 * slot + 1];
  if (k_.edges.template get<".e.tol">()[e.i] > 0) {
    recheck_vert(v); /* its other edges may have relied on this tolerance */
  }
  if (p == me) {
    setV<".v.e">(v, NONE);
  }
  else {
    set_disk(EdgeRef(disk_edge(p)), 2 * disk_slot(p) + 1, n);
    set_disk(EdgeRef(disk_edge(n)), 2 * disk_slot(n), p);
    if (k_.vert_edge(v) == e) {
      setV<".v.e">(v, disk_edge(n));
    }
  }
  set_disk(e, 2 * slot, NONE);
  set_disk(e, 2 * slot + 1, NONE);
}

template <geom::CoordType C>
void Editor<C>::disk_replace(EdgeRef old_e, uint32_t old_slot, EdgeRef new_e, uint32_t new_slot)
{
  const VertRef v = k_.edge_verts(old_e)[old_slot];
  const uint32_t op = disk_pack(old_e.i, old_slot), np = disk_pack(new_e.i, new_slot);
  const U32x4 d = k_.edges.template get<".e.disk">()[old_e.i];
  const uint32_t p = d[2 * old_slot], n = d[2 * old_slot + 1];
  if (p == op) {
    set_disk(new_e, 2 * new_slot, np);
    set_disk(new_e, 2 * new_slot + 1, np);
  }
  else {
    set_disk(new_e, 2 * new_slot, p);
    set_disk(new_e, 2 * new_slot + 1, n);
    set_disk(EdgeRef(disk_edge(p)), 2 * disk_slot(p) + 1, np);
    set_disk(EdgeRef(disk_edge(n)), 2 * disk_slot(n), np);
  }
  if (k_.vert_edge(v) == old_e) {
    setV<".v.e">(v, new_e.i);
  }
  set_disk(old_e, 2 * old_slot, NONE);
  set_disk(old_e, 2 * old_slot + 1, NONE);
}

template <geom::CoordType C> void Editor<C>::link_radial(EdgeRef e, std::span<const uint32_t> order)
{
  const uint32_t n = uint32_t(order.size());
  if (n == 0) {
    setE<".e.c">(e, NONE);
    return;
  }
  for (uint32_t i = 0; i < n; i++) {
    const CoedgeRef c(order[i]);
    setC<".c.radial_next">(c, order[(i + 1) % n]);
    setC<".c.radial_prev">(c, order[(i + n - 1) % n]);
  }
  setE<".e.c">(e, order[0]);
}

template <geom::CoordType C>
EditCode Editor<C>::resort_radial(EdgeRef e,
                                  std::span<const uint32_t> extra,
                                  edit_detail::HalfPlanes<C> *shared,
                                  bool only_changes)
{
  litestl::util::Vector<uint32_t, 8> in, order;
  k_.for_each_radial(e, [&](CoedgeRef c) { in.append(c.i); });
  for (uint32_t c : extra) {
    in.append(c);
  }
  std::optional<edit_detail::HalfPlanes<C>> own;
  if (!shared) {
    own.emplace(k_);
  }
  edit_detail::HalfPlanes<C> &hp = shared ? *shared : *own;
  hp.failed = FaceRef();
  bool tie = false;
  const size_t had = hp.third.size();
  const bool sorted = radial_order<C>(k_, e, std::span<const uint32_t>(in.data(), in.size()), hp, order, &tie, &hp.sk);
  cycle_faces_ += hp.third.size() - had;
  if (!sorted) {
    rep_.kind = ident::ElemKind::Face;
    rep_.index = hp.failed.i;
    return hp.failed && k_.face_proj_axis(hp.failed) >= 0 ? EditCode::NotProjectable : EditCode::DegenerateLoop;
  }
  if (tie) {
    rep_.kind = ident::ElemKind::Edge;
    rep_.index = e.i;
    return EditCode::RadialTie;
  }
  /* `in` is the cycle as stored, from .e.c */
  if (only_changes && extra.empty() && std::equal(in.begin(), in.end(), order.begin(), order.end())) {
    return EditCode::Ok;
  }
  link_radial(e, std::span<const uint32_t>(order.data(), order.size()));
  return EditCode::Ok;
}

template <geom::CoordType C> void Editor<C>::radial_remove(CoedgeRef c)
{
  const EdgeRef e = k_.edge_of(c);
  const CoedgeRef p = k_.radial_prev(c), n = k_.radial_next(c);
  if (n == c) {
    setE<".e.c">(e, NONE);
  }
  else {
    setC<".c.radial_next">(p, n.i);
    setC<".c.radial_prev">(n, p.i);
    if (k_.edge_coedge(e) == c) {
      setE<".e.c">(e, n.i);
    }
    refresh_ec(e);
  }
  setC<".c.radial_next">(c, NONE);
  setC<".c.radial_prev">(c, NONE);
}

template <geom::CoordType C> void Editor<C>::refresh_ec(EdgeRef e)
{
  CoedgeRef best = k_.edge_coedge(e);
  if (!best) {
    return;
  }
  ident::PersistentId best_id = k_.face_id(k_.face_of(best));
  k_.for_each_radial(e, [&](CoedgeRef c) {
    const ident::PersistentId id = k_.face_id(k_.face_of(c));
    if (id < best_id) {
      best_id = id;
      best = c;
    }
  });
  if (best != k_.edge_coedge(e)) {
    setE<".e.c">(e, best.i);
  }
}

template <geom::CoordType C> EditCode Editor<C>::resort_face_edges(FaceRef f, bool only_changes)
{
  EditCode code = EditCode::Ok;
  edit_detail::HalfPlanes<C> hp(k_); /* one cache: the geometry doesn't change here */
  k_.for_each_loop(f, [&](LoopRef l) {
    k_.for_each_coedge(l, [&](CoedgeRef c) {
      if (code == EditCode::Ok) {
        code = resort_radial(k_.edge_of(c), {}, &hp, only_changes);
      }
    });
  });
  return code;
}

template <geom::CoordType C> EditCode Editor<C>::fix_projection(FaceRef f, bool may_bend)
{
  const uint8_t fl = k_.face_flags(f);
  const bool projected = proj_axis(fl) >= 0;
  if (!projected && !(kFlatTolerance<C> && may_bend)) {
    return EditCode::Ok;
  }
  Skeleton<C> sk(k_);
  FacePoints<C> fv, fp;
  if (!fv.gather(k_, f) || !fp.gather(k_, f, sk)) {
    return EditCode::Ok;
  }
  bool degenerate = false;
  const bool planar = face_planar_rule<C>(fv.view(), fp.view(), &degenerate);
  if (degenerate) {
    return EditCode::Ok;
  }
  if (planar) {
    if (projected) {
      setF<".f.flags">(f, uint8_t(fl & ~face_flags::ProjAxisMask));
    }
    return EditCode::Ok;
  }
  if constexpr (kFlatTolerance<C>) {
    /* redo repeats what passed; flat_at_commit leaves it to the commit */
    const bool later = redoing_ || (opt_.flat_at_commit && opt_.validate == ValidateMode::OnCommit);
    if (!k_.allows_projectable() && !later) {
      const FaceFlatness flat = face_flatness<C>(fv.view(), fp.view());
      if (!flat.flat()) {
        rep_.off = flat.off();
        return fail_report(EditCode::NonPlanarFace, ident::ElemKind::Face, f.i);
      }
    }
    if (!projected) {
      int8_t axis = -1;
      litestl::util::Vector<geom::Triangle> tris;
      const FaceGeom g = classify_face<C>(fv.view(), fp.view(), true, axis, tris);
      if (g != FaceGeom::Ok) {
        return fail_report(g == FaceGeom::HoleOrientation  ? EditCode::HoleOrientation
                           : g == FaceGeom::DegenerateLoop ? EditCode::DegenerateLoop
                                                           : EditCode::NotProjectable,
                           ident::ElemKind::Face, f.i);
      }
      setF<".f.flags">(f, with_proj_axis(fl, axis));
    }
  }
  return EditCode::Ok;
}

template <geom::CoordType C>
EditCode Editor<C>::settle_faces(std::initializer_list<FaceRef> faces, bool was_projected, bool may_bend)
{
  bool sort = was_projected;
  for (const FaceRef f : faces) {
    if (f) {
      const EditCode c = fix_projection(f, may_bend);
      if (c != EditCode::Ok) {
        return c;
      }
      sort = sort || k_.face_proj_axis(f) >= 0;
      if (sort_later_) { /* the parent's edges wait for it: they can be this face's now */
        sort = sort || pending_.holds(f.i);
      }
    }
  }
  if (sort && sort_later_) {
    for (const FaceRef f : faces) {
      if (f) {
        pending_.add(f.i);
      }
    }
    return EditCode::Ok;
  }
  for (const FaceRef f : faces) {
    if (f && sort) {
      const EditCode c = resort_face_edges(f);
      if (c != EditCode::Ok) {
        return c;
      }
    }
    else if (f) {
      k_.for_each_loop(f, [&](LoopRef l) { k_.for_each_coedge(l, [&](CoedgeRef c) { refresh_ec(k_.edge_of(c)); }); });
    }
  }
  return EditCode::Ok;
}

template <geom::CoordType C> EditCode Editor<C>::sort_cycles()
{
  litestl::attr::WriteScope write_scope(guard_);
  const std::span<const uint32_t> open = pending_.open();
  if (open.empty()) {
    return EditCode::Ok;
  }
  edit_detail::HalfPlanes<C> hp(k_); /* one cache: the geometry doesn't change here */
  std::unordered_set<uint32_t> sorted;
  for (const uint32_t f : open) {
    const EditCode code = edit_detail::each_new_edge(k_, FaceRef(f), sorted,
                                                     [&](EdgeRef e) { return resort_radial(e, {}, &hp); });
    if (code != EditCode::Ok) {
      return fail_report(code, ident::ElemKind::Face, f);
    }
  }
  pending_.settled();
  return EditCode::Ok;
}

template <geom::CoordType C> bool Editor<C>::join_flags_match(FaceRef a, FaceRef b)
{
  const uint8_t fa = k_.face_flags(a), fb = k_.face_flags(b);
  if constexpr (kFlatTolerance<C>) {
    if (fa != fb && ((fa ^ fb) & ~face_flags::ProjAxisMask) == 0) {
      Skeleton<C> sk(k_);
      return !face_is_bent<C>(k_, a, sk) && !face_is_bent<C>(k_, b, sk);
    }
  }
  return fa == fb;
}

template <geom::CoordType C> bool Editor<C>::join_coplanar(FaceRef a, FaceRef b)
{
  if constexpr (kFlatTolerance<C>) {
    Skeleton<C> sk(k_);
    if (face_is_bent<C>(k_, a, sk) || face_is_bent<C>(k_, b, sk)) {
      return true;
    }
  }
  else if (k_.face_proj_axis(a) >= 0) {
    return true;
  }
  FacePoints<C> all, more;
  all.gather(k_, a);
  more.gather(k_, b);
  const uint32_t n = uint32_t(all.pts.size());
  for (const Point &p : more.pts) {
    all.pts.append(p);
  }
  for (size_t i = 1; i < size_t(more.off.size()); i++) {
    all.off.append(n + more.off[int(i)]);
  }
  bool degenerate = false;
  if (face_points_planar<C>(all.view(), &degenerate)) {
    return true;
  }
  return !degenerate && face_flat_enough<C>(all.view(), all.view());
}

} // namespace ubertopo::topo