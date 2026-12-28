#include "ubertopo/ops/triangulate.h"

#include <algorithm>
#include <unordered_map>

#include "ubertopo/ops/diagonals.h"
#include "ubertopo/ops/face_cutter.h"
#include "ubertopo/ops/op_support.h"
#include "ubertopo/topo/edit/same_values.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/face_tess.h"

namespace ubertopo::ops {

using ident::ElemKind;
using ident::PersistentId;
using topo::CoedgeRef;
using topo::EditCode;
using topo::FaceRef;
using topo::LoopRef;
using topo::VertRef;

namespace {

/** Validation at the commit, pieces included (EditorOptions::flat_at_commit). */
template <geom::CoordType C> struct CutScope {
  OnCommitScope<C> mode;
  explicit CutScope(topo::Editor<C> &ed) : mode(ed)
  {
    ed.options().flat_at_commit = true;
  }
  ~CutScope()
  {
    mode.ed.options().flat_at_commit = false;
  }
};

/** Why a cut of a face was refused, in words. */
const char *cut_detail(EditCode c)
{
  switch (c) {
  case EditCode::InclusionOnChord:
    return "a point or a wire on the face is in the way of a cut";
  case EditCode::EdgeExists:
    return "two of its corners that a cut would join have an edge between them already";
  case EditCode::ChainNotSimple:
    return "no cut goes through its holes";
  default:
    return nullptr;
  }
}

template <geom::CoordType C> bool has_curved_edge(const topo::Complex<C> &k, FaceRef f)
{
  bool curved = false;
  k.for_each_loop(f, [&](LoopRef l) {
    k.for_each_coedge(
        l, [&](CoedgeRef c) { curved = curved || !k.edges.template get<".e.curve">()[k.edge_of(c).i].none(); });
  });
  return curved;
}

} // namespace

void name_sources(topo::EditReport &rep, const TriangulateResult &r)
{
  const auto named = [&](uint32_t &row) {
    const auto it = std::lower_bound(r.rows.begin(), r.rows.end(), std::pair<uint32_t, uint32_t>(row, 0));
    if (it != r.rows.end() && it->first == row) {
      row = it->second;
    }
  };
  if (rep.kind == ElemKind::Face) {
    named(rep.index);
  }
  for (topo::ValidationIssue &i : rep.validation.issues) {
    if (i.kind == ElemKind::Face) {
      named(i.index);
    }
    named(i.other_face);
  }
}

namespace {

/* triangulate for cut_sorting_once */
template <geom::CoordType C>
EditCode triangulate_once(topo::Editor<C> &ed, std::span<const FaceRef> faces, TriangulateResult &out, bool &again)
{
  const topo::Complex<C> &k = ed.complex();
  out = TriangulateResult{};
  const auto refuse = [&](EditCode c, PersistentId id, const char *detail) {
    out = TriangulateResult{};
    out.issue = OpIssue{c, ElemKind::Face, id, detail};
    return c;
  };
  std::vector<uint32_t> rows;
  for (const FaceRef f : faces) {
    if (f.i >= k.faces.capacity() || !k.faces.live(f.i)) {
      return refuse(EditCode::DeadElement, ident::kNoId, "a face isn't live");
    }
    rows.push_back(f.i);
  }
  std::sort(rows.begin(), rows.end());
  if (const auto it = std::adjacent_find(rows.begin(), rows.end()); it != rows.end()) {
    return refuse(EditCode::BadArgument, k.face_id(FaceRef(*it)), "a face is given twice");
  }

  CutScope<C> mode(ed);
  if (const EditCode c = ed.begin("triangulate"); c != EditCode::Ok) {
    return c;
  }
  topo::Skeleton<C> sk(k);
  topo::FaceTess<C> tess;
  std::vector<geom::Triangle> tris;
  std::vector<Tri> by_row;
  std::vector<FaceRef> kept; /* pieces of faces whose surface doesn't change */
  FaceCutter<C> cutter(ed);
  for (const FaceRef f : faces) {
    const PersistentId id = k.face_id(f);
    EditCode c = EditCode::Ok;
    const char *detail = nullptr;
    if (!k.faces.template get<".f.surface">()[f.i].none()) {
      c = EditCode::SurfacedFace, detail = "the face has a curved surface";
    }
    else if (has_curved_edge(k, f)) {
      c = EditCode::CurvedEdge, detail = "the face has a curved edge";
    }
    else if (const topo::TessStatus st = tess.build(k, f, sk); st != topo::TessStatus::Ok) {
      c = EditCode::NotProjectable, detail = topo::tess_status_name(st);
    }
    if (c == EditCode::Ok && tess.points().pts.size() > 3) {
      const bool bent = topo::face_is_bent<C>(k, f, sk), exact = k.face_proj_axis(f) < 0;
      tris.assign(tess.triangles().begin(), tess.triangles().end());
      if (!bent) {
        set_diagonals(tess, tris);
      }
      by_row.clear();
      for (const geom::Triangle &t : tris) {
        const geom::Triangle v = tess.ids(t);
        by_row.push_back({{v[0], v[1], v[2]}});
      }
      cutter.done.clear();
      c = cutter.cut(f, by_row);
      detail = cut_detail(c) ? cut_detail(c) : ed.report().detail;
      for (const FaceRef t : cutter.done) {
        out.face_ids.append(k.face_id(t));
        out.source_ids.append(id);
        out.rows.emplace_back(t.i, f.i);
        if (bent || exact) {
          kept.push_back(t);
        }
      }
    }
    if (c != EditCode::Ok) {
      again = ed.sort_cycles() != EditCode::Ok;
      ed.rollback();
      return refuse(c, id, detail);
    }
  }
  if (const EditCode c = ed.sort_cycles(); c != EditCode::Ok) {
    again = true;
    ed.rollback();
    return c;
  }
  std::sort(out.rows.begin(), out.rows.end());
  ed.surface_kept({kept.data(), kept.size()});
  if (const EditCode c = ed.commit(); c != EditCode::Ok) {
    /* the validation's, at the outermost commit, which rolled back */
    topo::EditReport rep = ed.report();
    name_sources(rep, out);
    out = TriangulateResult{};
    out.issue = issue_of(k, c, rep);
    return c;
  }
  return EditCode::Ok;
}

} // namespace

template <geom::CoordType C>
EditCode triangulate(topo::Editor<C> &ed, std::span<const FaceRef> faces, TriangulateResult &out)
{
  return cut_sorting_once(ed, [&](bool &again) { return triangulate_once(ed, faces, out, again); });
}

template <geom::CoordType C>
EditCode set_positions_split(topo::Editor<C> &ed, std::span<const VertRef> verts,
                             std::span<const typename topo::Editor<C>::Point> positions, TriangulateResult &out)
{
  using Point = typename topo::Editor<C>::Point;
  const topo::Complex<C> &k = ed.complex();
  out = TriangulateResult{};
  /* the faces that the move bends. What isn't valid here, set_positions refuses */
  std::unordered_map<uint32_t, Point> to;
  std::vector<uint32_t> near;
  for (size_t i = 0; i < verts.size() && i < positions.size(); i++) {
    Point p = positions[i];
    if (verts[i].i < k.verts.capacity() && k.verts.live(verts[i].i) && geom::to_input<C>(p)) {
      to[verts[i].i] = p;
      k.for_each_edge_at(verts[i], [&](topo::EdgeRef e) {
        k.for_each_radial(e, [&](CoedgeRef c) { near.push_back(k.face_of(c).i); });
      });
    }
  }
  std::sort(near.begin(), near.end());
  near.erase(std::unique(near.begin(), near.end()), near.end());
  std::vector<FaceRef> bent;
  topo::FacePoints<C> fp;
  for (const uint32_t f : near) {
    if (!fp.gather(k, FaceRef(f)) || fp.pts.size() <= 3 || !k.faces.template get<".f.surface">()[f].none()) {
      continue;
    }
    for (size_t i = 0; i < fp.pts.size(); i++) {
      if (const auto it = to.find(fp.ids[i]); it != to.end()) {
        fp.pts[i] = it->second;
      }
    }
    bool degenerate = false;
    if (!topo::face_points_planar<C>(fp.view(), &degenerate) && !degenerate &&
        !topo::face_flat_enough<C>(fp.view(), fp.view()))
    {
      bent.push_back(FaceRef(f));
    }
  }

  OnCommitScope<C> mode(ed);
  if (const EditCode c = ed.begin("set positions"); c != EditCode::Ok) {
    return c;
  }
  if (const EditCode c = triangulate<C>(ed, {bent.data(), bent.size()}, out); c != EditCode::Ok) {
    ed.rollback();
    return c;
  }
  /* a vertex listed twice is left to set_positions, which refuses it */
  const bool there = bent.empty() && to.size() == verts.size() && topo::same_positions(k, verts, positions);
  EditCode c = there ? EditCode::Ok : ed.set_positions(verts, positions);
  topo::EditReport rep = ed.report();
  if (c == EditCode::Ok) {
    c = ed.commit();
    rep = ed.report();
  }
  else {
    ed.rollback();
  }
  if (c != EditCode::Ok) {
    name_sources(rep, out);
    out = TriangulateResult{};
    out.issue = issue_of(k, c, rep);
  }
  return c;
}

template EditCode triangulate<double>(topo::Editor<double> &, std::span<const FaceRef>, TriangulateResult &);
template EditCode set_positions_split<double>(topo::Editor<double> &, std::span<const VertRef>,
                                              std::span<const topo::Editor<double>::Point>, TriangulateResult &);

} // namespace ubertopo::ops
