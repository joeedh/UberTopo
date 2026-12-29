#include "ubertopo/ops/extrude.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

#include "ubertopo/ops/op_support.h"

namespace ubertopo::ops {

using ident::ElemKind;
using ident::PersistentId;
using topo::CoedgeRef;
using topo::EdgeRef;
using topo::EditCode;
using topo::FaceRef;
using topo::Grp;
using topo::LoopRef;
using topo::VertRef;

PersistentId extrude_root(std::string_view seed, std::span<const PersistentId> faces)
{
  const std::string_view label("ubertopo.complex.extrude");
  if (!seed.empty()) {
    return ident::derive(ident::tag::GeneratorEmit, label, seed);
  }
  std::vector<PersistentId> sorted(faces.begin(), faces.end());
  std::sort(sorted.begin(), sorted.end());
  ident::Hasher128 h(ident::tag::GeneratorEmit);
  for (const PersistentId &id : sorted) {
    ident::detail::put(h, id);
  }
  return ident::derive(ident::tag::GeneratorEmit, label, std::string_view(), h.finish());
}

namespace {

/* One face of the region as it was: what make_face needs to make it again. */
struct OldFace {
  FaceRef f;
  PersistentId id;
  uint8_t flags = 0;
  PersistentId hint[2];
  std::vector<uint32_t> loop_sizes;
  std::vector<VertRef> verts;      /* the loops back to back */
  std::vector<CoedgeRef> coedges;  /* parallel to verts: coedge i starts at verts[i] */
  std::vector<LoopRef> loops;
};

/* The new face's coedges and loops for @p o's, in @p o's order (NONE for one
 * not found), matched by their ends' copies: coedge rows into @p cs, loop rows
 * into @p ls, as ValueCopy's targets. */
template <geom::CoordType C>
void match_corners(const topo::Complex<C> &k,
                   const OldFace &o,
                   const std::vector<std::pair<VertRef, VertRef>> &ends, /* the copies' ends, parallel to coedges */
                   FaceRef nf,
                   std::vector<uint32_t> &ls,
                   std::vector<uint32_t> &cs)
{
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> at; /* the copies' (start, end) -> new coedge */
  k.for_each_loop(nf, [&](LoopRef l) {
    k.for_each_coedge(l, [&](CoedgeRef c) { at.emplace(std::pair(k.start_vert(c).i, k.end_vert(c).i), c.i); });
  });
  uint32_t j = 0;
  for (size_t li = 0; li < o.loops.size(); li++) {
    uint32_t loop = topo::NONE;
    for (uint32_t n = 0; n < o.loop_sizes[li]; n++, j++) {
      const auto it = at.find(std::pair(ends[j].first.i, ends[j].second.i));
      cs.push_back(it == at.end() ? topo::NONE : it->second);
      if (it != at.end() && loop == topo::NONE) {
        loop = k.loop_of(CoedgeRef(it->second)).i;
      }
    }
    ls.push_back(loop);
  }
}

} // namespace

template <geom::CoordType C>
EditCode extrude(topo::Editor<C> &ed,
                 std::span<const FaceRef> faces,
                 const litestl::math::double3 &offset,
                 PersistentId root,
                 ExtrudeResult &out)
{
  using Point = typename topo::Editor<C>::Point;
  const topo::Complex<C> &k = ed.complex();
  out = ExtrudeResult{};
  const auto refuse = [&](EditCode c, ElemKind kind, PersistentId id, const char *detail) {
    out.issue = OpIssue{c, kind, id, detail};
    return c;
  };

  /* ---- the inputs ---- */
  if (faces.empty()) {
    return refuse(EditCode::BadArgument, ElemKind::Face, ident::kNoId, "no faces");
  }
  if (!std::isfinite(offset[0]) || !std::isfinite(offset[1]) || !std::isfinite(offset[2])) {
    return refuse(EditCode::BadArgument, ElemKind::Face, ident::kNoId, "the offset isn't finite");
  }
  if (offset[0] == 0 && offset[1] == 0 && offset[2] == 0) {
    return refuse(EditCode::BadArgument, ElemKind::Face, ident::kNoId, "a zero offset");
  }
  std::vector<uint32_t> region;
  for (const FaceRef f : faces) {
    if (f.i >= k.faces.capacity() || !k.faces.live(f.i)) {
      return refuse(EditCode::DeadElement, ElemKind::Face, ident::kNoId, "a face isn't live");
    }
    const PersistentId id = k.face_id(f);
    if (!k.faces.template get<".f.surface">()[f.i].none()) {
      return refuse(EditCode::BadArgument, ElemKind::Face, id, "extrude moves flat faces only, not surfaced ones");
    }
    if (k.face_flags(f) & (topo::face_flags::Virtual | topo::face_flags::Aperture)) {
      return refuse(EditCode::BadArgument, ElemKind::Face, id, "a face that fills a hole, or a virtual one");
    }
    region.push_back(f.i);
  }
  std::sort(region.begin(), region.end());
  for (size_t i = 1; i < region.size(); i++) {
    if (region[i] == region[i - 1]) {
      return refuse(EditCode::BadArgument, ElemKind::Face, k.face_id(FaceRef(region[i])), "a face is given twice");
    }
  }
  const auto in_region = [&](FaceRef f) { return std::binary_search(region.begin(), region.end(), f.i); };

  /* ---- the walk: the faces, their vertices and edges, in input order ---- */
  std::vector<OldFace> olds;
  std::vector<std::vector<std::pair<VertRef, VertRef>>> old_ends; /* each face's coedges' (start, end) */
  std::vector<VertRef> verts;
  std::vector<Point> vert_pos;
  std::vector<uint32_t> vert_face; /* the input face that first met each vertex */
  std::map<uint32_t, uint32_t> vert_at;
  std::vector<EdgeRef> edges;
  std::map<uint32_t, uint32_t> edge_uses; /* region coedges on each edge */
  for (uint32_t fi = 0; fi < faces.size(); fi++) {
    const FaceRef f = faces[fi];
    OldFace o;
    std::vector<std::pair<VertRef, VertRef>> ends;
    o.f = f;
    o.id = k.face_id(f);
    o.flags = topo::with_proj_axis(k.face_flags(f), -1);
    o.hint[0] = k.side_hint(f, 0);
    o.hint[1] = k.side_hint(f, 1);
    k.for_each_loop(f, [&](LoopRef l) {
      uint32_t n = 0;
      k.for_each_coedge(l, [&](CoedgeRef c) {
        const VertRef v = k.start_vert(c);
        o.verts.push_back(v);
        o.coedges.push_back(c);
        ends.emplace_back(v, k.end_vert(c));
        if (vert_at.emplace(v.i, uint32_t(verts.size())).second) {
          verts.push_back(v);
          vert_pos.push_back(k.pos(v));
          vert_face.push_back(fi);
        }
        const EdgeRef e = k.edge_of(c);
        if (edge_uses[e.i]++ == 0) {
          edges.push_back(e);
        }
        n++;
      });
      o.loop_sizes.push_back(n);
      o.loops.push_back(l);
    });
    olds.push_back(std::move(o));
    old_ends.push_back(std::move(ends));
  }

  /* ---- the edges: boundary (one region coedge) or inside the region ---- */
  std::vector<std::pair<VertRef, VertRef>> edge_ends;
  for (const EdgeRef e : edges) {
    const auto vs = k.edge_verts(e);
    edge_ends.emplace_back(vs[0], vs[1]);
  }
  std::vector<uint8_t> boundary(edges.size(), 0);
  std::vector<EdgeRef> inner;
  std::map<uint32_t, uint32_t> edge_at;
  for (uint32_t i = 0; i < edges.size(); i++) {
    const EdgeRef e = edges[i];
    edge_at[e.i] = i;
    if (!k.edges.template get<".e.curve">()[e.i].none()) {
      return refuse(EditCode::BadArgument, ElemKind::Edge, k.edge_id(e), "extrude moves straight edges only");
    }
    bool outside = false;
    k.for_each_radial(e, [&](CoedgeRef c) { outside = outside || !in_region(k.face_of(c)); });
    if (edge_uses[e.i] == 1) {
      boundary[i] = 1;
    }
    else if (!outside) {
      inner.push_back(e);
    }
    else {
      return refuse(EditCode::BadArgument, ElemKind::Edge, k.edge_id(e),
                    "two coedges of the region and a face outside it share the edge");
    }
  }
  /* the boundary coedges, in the walk's order */
  std::vector<std::pair<uint32_t, uint32_t>> sides; /* (old face index, corner) */
  for (uint32_t fi = 0; fi < olds.size(); fi++) {
    for (uint32_t j = 0; j < olds[fi].coedges.size(); j++) {
      if (boundary[edge_at[k.edge_of(olds[fi].coedges[j]).i]]) {
        sides.emplace_back(fi, j);
      }
    }
  }
  for (const auto &[fi, j] : sides) {
    const CoedgeRef c = olds[fi].coedges[j];
    const Point a = k.pos(old_ends[fi][j].first), b = k.pos(old_ends[fi][j].second);
    const double d[3] = {double(b[0]) - double(a[0]), double(b[1]) - double(a[1]), double(b[2]) - double(a[2])};
    const double x = d[1] * offset[2] - d[2] * offset[1], y = d[2] * offset[0] - d[0] * offset[2],
                 z = d[0] * offset[1] - d[1] * offset[0];
    if (x == 0 && y == 0 && z == 0) {
      return refuse(EditCode::BadArgument, ElemKind::Edge, k.edge_id(k.edge_of(c)),
                    "the offset is parallel to the edge, so its side would have no area");
    }
  }

  /* ---- the moved positions: an offset can take a vertex out of range ---- */
  for (uint32_t i = 0; i < verts.size(); i++) {
    Point &p = vert_pos[i];
    for (int a = 0; a < 3; a++) {
      p[a] = p[a] + offset[a];
    }
    if (!geom::to_input<C>(p)) {
      return refuse(EditCode::BadCoordinate, ElemKind::Vertex, k.vert_id(verts[i]),
                    "the offset moves it too far to compute with exactly");
    }
  }

  /* ---- the new ids, checked unused ---- */
  for (uint32_t i = 0; i < verts.size(); i++) {
    const PersistentId v = k.vert_id(verts[i]);
    out.vert_sources.append(v);
    out.vert_ids.append(ident::derive_generator(root, "v", v.hi, v.lo));
    if (ed.find_id(Grp::Verts, out.vert_ids[i]).count != 0) {
      return refuse(EditCode::DuplicateId, ElemKind::Face, olds[vert_face[i]].id,
                    "a new vertex's id is taken: extrude it with another seed");
    }
  }
  for (const auto &[fi, j] : sides) {
    const PersistentId e = k.edge_id(k.edge_of(olds[fi].coedges[j]));
    out.side_edges.append(e);
    out.side_ids.append(ident::derive_generator(root, "side", e.hi, e.lo));
    if (ed.find_id(Grp::Faces, out.side_ids[out.side_ids.size() - 1]).count != 0) {
      return refuse(EditCode::DuplicateId, ElemKind::Face, olds[fi].id,
                    "a new side's id is taken: extrude it with another seed");
    }
  }

  /* ---- the attribute values the moved elements keep ---- */
  std::vector<uint32_t> v_rows, e_rows, f_rows, s_rows, l_rows, c_rows;
  for (const VertRef v : verts) {
    v_rows.push_back(v.i);
  }
  for (const EdgeRef e : edges) {
    e_rows.push_back(e.i);
  }
  for (const OldFace &o : olds) {
    f_rows.push_back(o.f.i);
    s_rows.push_back(topo::face_side_index(o.f, 0));
    s_rows.push_back(topo::face_side_index(o.f, 1));
    for (const LoopRef l : o.loops) {
      l_rows.push_back(l.i);
    }
    for (const CoedgeRef c : o.coedges) {
      c_rows.push_back(c.i);
    }
  }
  ValueCopy<C> copy[6] = {{k, Grp::Verts, v_rows}, {k, Grp::Edges, e_rows},   {k, Grp::Faces, f_rows},
                          {k, Grp::Sides, s_rows}, {k, Grp::Loops, l_rows}, {k, Grp::Coedges, c_rows}};

  /* ---- the edit ---- */
  OnCommitScope<C> mode(ed);
  if (const EditCode c = ed.begin("extrude"); c != EditCode::Ok) {
    return c;
  }
  /* named after the rollback, so a row the edit made and freed again names nothing */
  const auto fail = [&](EditCode c) {
    const topo::EditReport rep = ed.report();
    ed.rollback();
    out.issue = issue_of(k, c, rep);
    return c;
  };
  const auto failed_at = [&](EditCode c, ElemKind kind, PersistentId id) {
    const char *detail = ed.report().detail;
    const double off = ed.report().off;
    ed.rollback();
    out.issue = OpIssue{c, kind, id, detail, off};
    return c;
  };
  for (const OldFace &o : olds) {
    if (const EditCode c = ed.kill_face(o.f); c != EditCode::Ok) {
      return fail(c);
    }
  }
  for (const EdgeRef e : inner) {
    if (const EditCode c = ed.kill_edge(e); c != EditCode::Ok) {
      return fail(c);
    }
  }
  for (const VertRef v : verts) {
    if (!k.vert_edge(v)) {
      if (const EditCode c = ed.kill_vertex(v); c != EditCode::Ok) {
        return fail(c);
      }
    }
  }
  std::map<uint32_t, VertRef> moved; /* old vertex row -> its copy */
  for (uint32_t i = 0; i < verts.size(); i++) {
    VertRef v;
    if (const EditCode c = ed.make_vertex(vert_pos[i], out.vert_ids[i], &v); c != EditCode::Ok) {
      return fail(c);
    }
    moved[verts[i].i] = v;
  }
  /* the vertex rows are known now: killed ones are gone, but their values were read */
  std::vector<uint32_t> to;
  for (const VertRef v : verts) {
    to.push_back(moved[v.i].i);
  }
  copy[0].to = to;
  /* edges between the copies, and up from each boundary vertex */
  to.clear();
  for (const auto &[a, b] : edge_ends) {
    EdgeRef ne;
    if (const EditCode c = ed.make_edge(moved[a.i], moved[b.i], ident::kNoId, &ne); c != EditCode::Ok) {
      return fail(c);
    }
    to.push_back(ne.i);
  }
  copy[1].to = to;
  std::map<uint32_t, int> rising;
  for (const auto &[fi, j] : sides) {
    for (const VertRef v : {old_ends[fi][j].first, old_ends[fi][j].second}) {
      if (rising.emplace(v.i, 0).second) {
        if (const EditCode c = ed.make_edge(v, moved[v.i]); c != EditCode::Ok) {
          return fail(c);
        }
      }
    }
  }
  /* the faces again, over the copies */
  std::vector<uint32_t> fs, ss, ls, cs;
  for (size_t fi = 0; fi < olds.size(); fi++) {
    const OldFace &o = olds[fi];
    std::vector<VertRef> nv;
    for (const VertRef v : o.verts) {
      nv.push_back(moved[v.i]);
    }
    FaceRef nf;
    const EditCode c = ed.make_face(std::span<const VertRef>(nv.data(), nv.size()),
                                    std::span<const uint32_t>(o.loop_sizes.data(), o.loop_sizes.size()), o.id,
                                    o.flags, o.hint[0], o.hint[1], &nf);
    if (c != EditCode::Ok) {
      return failed_at(c, ElemKind::Face, o.id);
    }
    fs.push_back(nf.i);
    ss.push_back(topo::face_side_index(nf, 0));
    ss.push_back(topo::face_side_index(nf, 1));
    std::vector<std::pair<VertRef, VertRef>> ends;
    for (const auto &[a, b] : old_ends[fi]) {
      ends.emplace_back(moved[a.i], moved[b.i]);
    }
    match_corners(k, o, ends, nf, ls, cs);
  }
  copy[2].to = fs;
  copy[3].to = ss;
  copy[4].to = ls;
  copy[5].to = cs;
  for (uint32_t s = 0; s < sides.size(); s++) {
    const auto [a, b] = old_ends[sides[s].first][sides[s].second];
    const VertRef quad[4] = {a, b, moved[b.i], moved[a.i]};
    const uint32_t four = 4;
    const uint8_t mark = olds[sides[s].first].flags & topo::face_flags::MayCross;
    const EditCode code = ed.make_face(std::span<const VertRef>(quad, 4), std::span<const uint32_t>(&four, 1),
                                       out.side_ids[s], mark);
    if (code != EditCode::Ok) {
      return failed_at(code, ElemKind::Edge, out.side_edges[s]);
    }
  }
  for (ValueCopy<C> &v : copy) {
    if (const EditCode c = v.write(ed); c != EditCode::Ok) {
      return fail(c);
    }
  }
  if (const EditCode c = ed.commit(); c != EditCode::Ok) {
    /* the validation's, at the outermost commit, which rolled back */
    out.issue = issue_of(k, c, ed.report());
    if (out.issue.id == ident::kNoId) {
      out.issue.kind = ElemKind::Face, out.issue.id = olds[0].id;
    }
    return c;
  }
  return EditCode::Ok;
}

template EditCode extrude<double>(topo::Editor<double> &,
                                  std::span<const FaceRef>,
                                  const litestl::math::double3 &,
                                  PersistentId,
                                  ExtrudeResult &);

} // namespace ubertopo::ops
