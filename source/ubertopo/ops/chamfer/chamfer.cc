#include "ubertopo/ops/chamfer/chamfer.h"

#include <map>
#include <type_traits>
#include <vector>

#include "ubertopo/ops/chamfer/chamfer_plan.h"
#include "ubertopo/ops/chamfer/chamfer_values.h"
#include "ubertopo/ops/op_support.h"

namespace ubertopo::ops {

using ident::ElemKind;
using ident::PersistentId;
using topo::EditCode;
using topo::Grp;

PersistentId chamfer_root(std::string_view seed)
{
  return ident::derive(ident::tag::GeneratorEmit, std::string_view("ubertopo.complex.chamfer"), seed);
}

const char *chamfer_refusal_name(ChamferRefusal r)
{
  switch (r) {
#define UT_NAME(x)                                                                                                        \
  case ChamferRefusal::x:                                                                                                 \
    return #x;
    UT_NAME(None)
    UT_NAME(NoEdges)
    UT_NAME(DeadEdge)
    UT_NAME(EdgeTwice)
    UT_NAME(BadDistance)
    UT_NAME(NotASide)
    UT_NAME(BadChoice)
    UT_NAME(NoColumn)
    UT_NAME(ColumnGroup)
    UT_NAME(BadColumn)
    UT_NAME(ValueSize)
    UT_NAME(CustomWithoutColumn)
    UT_NAME(BadOverride)
    UT_NAME(CurvedEdge)
    UT_NAME(SurfacedFace)
    UT_NAME(BentFace)
    UT_NAME(WireEdge)
    UT_NAME(ManyFaces)
    UT_NAME(VirtualFace)
    UT_NAME(FlatEdge)
    UT_NAME(FoldedFaces)
    UT_NAME(FacesCross)
    UT_NAME(OpenEdge)
    UT_NAME(EdgesInLine)
    UT_NAME(NoWay)
    UT_NAME(TooManyPlanes)
    UT_NAME(BadCorner)
    UT_NAME(TooLong)
    UT_NAME(IdTaken)
    UT_NAME(Edit)
#undef UT_NAME
  }
  return "?";
}

namespace chamfer_detail {

namespace {

/** What a refusal of the editor means here. The sentence goes with an element of @p kind. */
struct Said {
  const char *text;
  /** A name to add, where the sentence doesn't say what is wrong. */
  const char *code = nullptr;
};

Said no_outline(ElemKind kind)
{
  return {kind == ElemKind::Edge   ? "the chamfer of this edge would cross or touch itself, or have no area" :
          kind == ElemKind::Vertex ? "a small face at this corner would cross or touch itself, or have no area" :
                                     "a chamfer doesn't fit on this face"};
}

Said not_flat(ElemKind kind)
{
  return {kind == ElemKind::Edge   ? "the chamfer of this edge wouldn't be flat after rounding" :
          kind == ElemKind::Vertex ? "a small face at this corner wouldn't be flat after rounding" :
                                     "this face wouldn't be flat after rounding"};
}

constexpr const char *kFacesCoincide = "two faces would lie on each other";

Said said(EditCode c, const topo::EditReport &rep, ElemKind kind)
{
  switch (c) {
    case EditCode::BadLoop:
    case EditCode::DegenerateLoop:
    case EditCode::HoleOrientation:
    case EditCode::NotProjectable:
      return no_outline(kind);
    case EditCode::NonPlanarFace:
      return not_flat(kind);
    case EditCode::RadialTie:
      return {kFacesCoincide};
    case EditCode::FaceHasInclusions:
      return {"a face at a corner of the chamfer has points or wires in it"};
    case EditCode::HintInUse:
      return {"this face is the last that names a region with points or wires in it"};
    default:
      return rep.detail ? Said{rep.detail} : Said{"the editor refused the chamfers", topo::edit_code_name(c)};
  }
}

Said said(topo::ValidateCode c, ElemKind kind)
{
  using topo::ValidateCode;
  switch (c) {
    case ValidateCode::FaceIntersection:
      return {"a chamfer would make two faces cross or touch"};
    case ValidateCode::WireCrossesFace:
      return {"a chamfer would make a wire cross or touch a face"};
    case ValidateCode::LoopIntersection:
    case ValidateCode::HoleOutside:
    case ValidateCode::HoleWinding:
    case ValidateCode::NotProjectable:
      return no_outline(kind);
    case ValidateCode::NonPlanarFace:
      return not_flat(kind);
    case ValidateCode::RadialOrder:
      return {kFacesCoincide};
    default:
      return {"the body wouldn't be valid after the chamfers", topo::validate_code_name(c)};
  }
}

/** Makes the edit that a plan describes. Every function returns the editor's code; run() rolls back. */
template <geom::CoordType C> class Edit {
public:
  Edit(topo::Editor<C> &ed, const Plan<C> &plan, ChamferResult &out) : ed_(ed), k_(ed.complex()), p_(plan), out_(out)
  {
  }

  EditCode run()
  {
    /* what the old elements carry, read before they are gone */
    std::vector<uint32_t> verts, edges, faces, sides, loops, corners;
    for (const NewVert<C> &v : p_.verts) {
      if (!v.is_old) {
        verts.push_back(p_.corners[v.corner].vert.i);
      }
    }
    for (const PlanEdge &e : p_.edges) {
      edges.push_back(e.edge.i);
    }
    for (const PlanNewEdge &e : p_.new_edges) {
      if (e.like) {
        edges.push_back(e.like.i);
      }
    }
    const auto add_face = [&](const PlanFace &f, size_t loop_count) {
      faces.push_back(f.face.i);
      sides.push_back(topo::face_side_index(f.face, 0));
      sides.push_back(topo::face_side_index(f.face, 1));
      for (size_t i = 0; i < loop_count; i++) {
        loops.push_back(f.loops[i].i);
      }
    };
    std::vector<std::pair<size_t, std::span<const uint8_t>>> custom; /* values that replace those of the followed face */
    for (const PlanFace &f : p_.faces) {
      add_face(f, f.loops.size());
    }
    for (const PlanChamfer &e : p_.chamfers) {
      custom.emplace_back(faces.size(), e.value);
      add_face(p_.faces[e.face[e.follow]], 1);
    }
    for (const PlanEnd &e : p_.ends) {
      custom.emplace_back(faces.size(), e.value);
      add_face(p_.faces[e.like], 1);
    }
    std::vector<CornerMix> mixes;
    if (corners_have_values(k_)) {
      mixes = corner_mixes(ed_, p_);
    }
    for (const CornerMix &m : mixes) {
      corners.push_back(m.nearest.i);
    }
    ValueCopy<C> copy[6] = {{k_, Grp::Verts, verts}, {k_, Grp::Edges, edges}, {k_, Grp::Faces, faces},
                            {k_, Grp::Sides, sides}, {k_, Grp::Loops, loops}, {k_, Grp::Coedges, corners}};
    for (size_t i = 0; i < copy[2].cols.size(); i++) {
      for (const auto &[face, value] : custom) {
        if (copy[2].cols[i] == p_.material && !value.empty()) {
          std::copy(value.begin(), value.end(), copy[2].bytes[i].begin() + face * value.size());
        }
      }
    }
    if (!mix_corners(ed_, mixes, copy[5])) {
      return refuse(out_, ChamferRefusal::Edit, EditCode::PropagationFailed, ElemKind::Edge, ident::kNoId,
                    "a rule for a column of corners failed");
    }

    OnCommitScope<C> mode(ed_);
    if (const EditCode c = ed_.begin("chamfer"); c != EditCode::Ok) {
      return refuse_as(said(c, ed_.report(), ElemKind::Edge), c, {ElemKind::Edge, ident::kNoId});
    }
    for (const auto step : {&Edit::remove, &Edit::make_verts, &Edit::make_edges, &Edit::make_faces}) {
      if (const EditCode c = (this->*step)(); c != EditCode::Ok) {
        return failed(c);
      }
    }
    for (int i = 0; i < 6; i++) {
      copy[i].to = to_[i];
      if (const EditCode c = copy[i].write(ed_); c != EditCode::Ok) {
        return failed(c);
      }
    }
    if (const EditCode c = ed_.commit(); c != EditCode::Ok) {
      name_report(c, ed_.report()); /* the outermost commit has rolled back */
      return c;
    }
    return EditCode::Ok;
  }

private:
  topo::Editor<C> &ed_;
  const topo::Complex<C> &k_;
  const Plan<C> &p_;
  ChamferResult &out_;
  std::vector<VertRef> verts_;                                   /* parallel to Plan::verts */
  std::vector<uint32_t> to_[6];                                  /* the rows that the copied values go to */
  /* The rows that this edit made, and what a refusal names instead: an element that the body had before. */
  std::map<uint32_t, topo::ReportElement> made_verts_, made_edges_, made_faces_;
  topo::ReportElement about_; /* what a primitive that failed was about */

  VertRef vert(PlanVert v) const
  {
    return v.made ? verts_[v.i] : VertRef(v.i);
  }

  EditCode about(ElemKind kind, PersistentId id, EditCode c)
  {
    if (c != EditCode::Ok) {
      about_ = {kind, id};
    }
    return c;
  }

  EditCode refuse_as(const Said &what, EditCode c, const topo::ReportElement &e)
  {
    refuse(out_, ChamferRefusal::Edit, c, e.kind, e.id, what.text);
    if (what.code) {
      out_.message += std::string(" (") + what.code + ")";
    }
    return c;
  }

  EditCode failed(EditCode c)
  {
    const Said what = said(c, ed_.report(), about_.kind);
    const double off = ed_.report().off;
    ed_.rollback();
    refuse_as(what, c, about_);
    out_.issue.off = off;
    return c;
  }

  /* The element of the body before the edit that stands for a row of the refused state. That row may be another element's now,
   * or nobody's. Without an id if there is none. */
  topo::ReportElement old_of(ElemKind kind, uint32_t row) const
  {
    const auto *made = kind == ElemKind::Vertex ? &made_verts_ :
                       kind == ElemKind::Edge   ? &made_edges_ :
                       kind == ElemKind::Face   ? &made_faces_ :
                                                  nullptr;
    if (made) {
      if (const auto it = made->find(row); it != made->end()) {
        return it->second;
      }
    }
    return topo::live_element(k_, kind, row);
  }

  /* Names what the commit refused. If faces cross, that is what the refusal is about, whatever else is wrong. */
  void name_report(EditCode c, const topo::EditReport &rep)
  {
    using topo::ValidateCode;
    const topo::ValidationIssue *issue = nullptr;
    topo::ReportElement e;
    for (const topo::ValidationIssue &v : rep.validation.issues) {
      if (issue && v.code != ValidateCode::FaceIntersection) {
        continue;
      }
      if (const topo::ReportElement named = old_of(v.kind, v.index); named.id != ident::kNoId) {
        issue = &v;
        e = named;
        if (v.code == ValidateCode::FaceIntersection) {
          break;
        }
      }
    }
    if (!issue) {
      e = old_of(rep.kind, rep.index);
      issue = rep.validation.issues.size() ? &rep.validation.issues[0] : nullptr;
    }
    if (e.id == ident::kNoId) {
      e = {ElemKind::Edge, p_.chamfers[0].edge_id};
    }
    refuse_as(issue ? said(issue->code, e.kind) : said(c, rep, e.kind), c, e);
    if (issue && issue->other_face != NONE) {
      const topo::ReportElement other = old_of(ElemKind::Face, issue->other_face);
      if (other.id != e.id) {
        out_.other = other.id;
        out_.other_kind = other.kind;
      }
    }
  }

  EditCode remove()
  {
    for (const PlanFace &f : p_.faces) {
      if (const EditCode c = about(ElemKind::Face, f.id, ed_.kill_face(f.face)); c != EditCode::Ok) {
        return c;
      }
    }
    for (const PlanChamfer &e : p_.chamfers) {
      if (const EditCode c = about(ElemKind::Edge, e.edge_id, ed_.kill_edge(e.edge)); c != EditCode::Ok) {
        return c;
      }
    }
    for (const PlanEdge &e : p_.edges) {
      if (const EditCode c = about(ElemKind::Edge, e.id, ed_.kill_edge(e.edge)); c != EditCode::Ok) {
        return c;
      }
    }
    VertRef last;
    for (const PlanCornerRing &r : p_.corners) {
      if (r.stays || r.vert == last) {
        continue; /* the other fans at a vertex are next to each other */
      }
      last = r.vert;
      if (const EditCode c = about(ElemKind::Vertex, r.id, ed_.kill_vertex(r.vert)); c != EditCode::Ok) {
        return c;
      }
    }
    return EditCode::Ok;
  }

  EditCode make_verts()
  {
    for (const NewVert<C> &v : p_.verts) {
      if (v.is_old) {
        verts_.push_back(p_.corners[v.corner].vert);
        continue;
      }
      VertRef made;
      const EditCode c = ed_.make_vertex(v.pos, v.id, &made);
      if (c != EditCode::Ok) {
        return about(ElemKind::Vertex, p_.corners[v.corner].id, c);
      }
      verts_.push_back(made);
      made_verts_[made.i] = {ElemKind::Vertex, p_.corners[v.corner].id};
      to_[0].push_back(made.i);
    }
    return EditCode::Ok;
  }

  EditCode make_edges()
  {
    for (const PlanEdge &e : p_.edges) {
      EdgeRef made;
      EditCode c = ed_.make_edge(vert(e.now[0]), vert(e.now[1]), e.id, &made);
      if (c == EditCode::Ok && e.tol != 0) {
        c = ed_.set_edge_tol(made, e.tol);
      }
      if (c != EditCode::Ok) {
        return about(ElemKind::Edge, e.id, c);
      }
      made_edges_[made.i] = {ElemKind::Edge, e.id};
      to_[1].push_back(made.i);
    }
    for (const PlanNewEdge &e : p_.new_edges) {
      EdgeRef made;
      if (const EditCode c = ed_.make_edge(vert(e.ends[0]), vert(e.ends[1]), ident::kNoId, &made); c != EditCode::Ok) {
        return about(e.old_kind, e.old_id, c);
      }
      made_edges_[made.i] = {e.old_kind, e.old_id};
      if (e.like) {
        to_[1].push_back(made.i);
      }
    }
    return EditCode::Ok;
  }

  EditCode make_face(std::span<const VertRef> verts,
                     std::span<const uint32_t> sizes,
                     PersistentId id,
                     const PlanFace &like,
                     const topo::ReportElement &old,
                     FaceRef &made)
  {
    const EditCode c = ed_.make_face(verts, sizes, id, like.flags, like.hint[0], like.hint[1], &made);
    if (c == EditCode::Ok) {
      made_faces_[made.i] = old;
    }
    return about(old.kind, old.id, c);
  }

  EditCode make_faces()
  {
    std::vector<VertRef> vs;
    for (const PlanFace &f : p_.faces) {
      vs.clear();
      for (const PlanCorner &c : f.outline) {
        vs.push_back(vert(c.vert));
      }
      FaceRef made;
      EditCode c = make_face(vs, f.loop_sizes, f.id, f, {ElemKind::Face, f.id}, made);
      if (c == EditCode::Ok && (f.regions[0] != NONE || f.regions[1] != NONE)) {
        c = ed_.set_side_regions(made, f.regions);
      }
      if (c != EditCode::Ok) {
        return about(ElemKind::Face, f.id, c);
      }
      match(vs, f.loop_sizes, made);
    }
    for (const PlanChamfer &e : p_.chamfers) {
      if (const EditCode c = make_new_face(e.outline, e.face_id, e.face[e.follow], {ElemKind::Edge, e.edge_id});
          c != EditCode::Ok)
      {
        return c;
      }
    }
    for (const PlanEnd &e : p_.ends) {
      if (const EditCode c = make_new_face(e.outline, e.id, e.like, {ElemKind::Vertex, p_.corners[e.corner].id});
          c != EditCode::Ok)
      {
        return c;
      }
    }
    return EditCode::Ok;
  }

  EditCode make_new_face(const std::vector<PlanVert> &outline,
                         PersistentId id,
                         uint32_t like,
                         const topo::ReportElement &old)
  {
    std::vector<VertRef> vs;
    for (const PlanVert v : outline) {
      vs.push_back(vert(v));
    }
    const uint32_t size = uint32_t(vs.size());
    FaceRef made;
    const EditCode c = make_face(vs, {&size, 1}, id, p_.faces[like], old, made);
    if (c == EditCode::Ok) {
      match(vs, {&size, 1}, made);
    }
    return c;
  }

  /* Notes the new rows of a face, its sides, loops and corners, in the order of the plan. A face has a vertex only once. */
  void match(const std::vector<VertRef> &vs, std::span<const uint32_t> sizes, FaceRef made)
  {
    to_[2].push_back(made.i);
    to_[3].push_back(topo::face_side_index(made, 0));
    to_[3].push_back(topo::face_side_index(made, 1));
    std::map<uint32_t, CoedgeRef> starts;
    k_.for_each_loop(made, [&](LoopRef l) {
      k_.for_each_coedge(l, [&](CoedgeRef c) { starts.emplace(k_.start_vert(c).i, c); });
    });
    uint32_t at = 0;
    for (const uint32_t size : sizes) {
      to_[4].push_back(k_.loop_of(starts.at(vs[at].i)).i);
      for (uint32_t i = 0; i < size; i++) {
        to_[5].push_back(starts.at(vs[at++].i).i);
      }
    }
  }
};

/* Plans and makes the chamfers. @p flat makes Automatic use Flat at all corners. */
template <geom::CoordType C>
EditCode plan_and_edit(topo::Editor<C> &ed, const ChamferInput &input, bool flat, Plan<C> &plan, ChamferResult &out)
{
  if (const EditCode c = make_plan(ed, input, plan, out, flat); c != EditCode::Ok) {
    return c;
  }
  EditCode code = Edit<C>(ed, plan, out).run();
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    /* Where many planes meet nearly in one point, the new points are so close together that rounding can change their
     * order. The outlines then run back along themselves, or faces cross. So such points become one, but only if it
     * doesn't work without that. */
    for (const double merge : {2.0, 4.0, 8.0, 16.0}) {
      if (code == EditCode::Ok || code == EditCode::NonPlanarFace || code == EditCode::FaceHasInclusions ||
          code == EditCode::HintInUse)
      {
        break;
      }
      Plan<C> other;
      ChamferResult result;
      if (make_plan(ed, input, other, result, flat, merge, &plan) == EditCode::Ok &&
          Edit<C>(ed, other, result).run() == EditCode::Ok)
      {
        code = EditCode::Ok;
        plan = std::move(other);
        out = std::move(result);
      }
    }
  }
  return code;
}

/* True if Automatic has made a corner of several chamfers without a patch, and Flat wasn't tried there. In the middle of a
 * straight edge there is never a patch. */
bool could_be_flat(const PlanCornerRing &r)
{
  return r.automatic && !r.straight && r.style == ChamferCornerStyle::Point && r.why == CornerMisfit::None &&
         std::count_if(r.chamfer.begin(), r.chamfer.end(), [](int c) { return c >= 0; }) > 1;
}

} // namespace
} // namespace chamfer_detail

template <geom::CoordType C> EditCode chamfer(topo::Editor<C> &ed, const ChamferInput &input, ChamferResult &out)
{
  using namespace chamfer_detail;
  out = ChamferResult{};
  Plan<C> plan;
  EditCode code = plan_and_edit(ed, input, false, plan, out);
  if (code == EditCode::NonPlanarFace && !ed.complex().allows_projectable() &&
      std::any_of(plan.corners.begin(), plan.corners.end(), could_be_flat))
  {
    /* The planes of uneven chamfers meet in points that can't be rounded so that the faces stay exactly flat. With Flat, a
     * chamfer only has its four corners at the ends of two parallel lines, and a patch can consist of triangles. */
    Plan<C> other;
    ChamferResult result;
    if (plan_and_edit(ed, input, true, other, result) == EditCode::Ok) {
      code = EditCode::Ok;
      plan = std::move(other);
      out = std::move(result);
      out.flat_for_rounding = true;
    }
  }
  if (code != EditCode::Ok) {
    return code;
  }
  out.chamfers.resize(plan.chamfers.size());
  for (const PlanChamfer &c : plan.chamfers) {
    out.chamfers[c.input] = {c.edge_id, c.face_id, plan.faces[c.face[c.follow]].id};
  }
  for (const PlanCornerRing &r : plan.corners) {
    ChamferResult::Corner corner;
    corner.vertex = r.id;
    corner.vertex_stays = r.stays;
    for (uint32_t i = 0; i < r.way().points.size(); i++) {
      corner.verts.append(plan.verts[r.first_vert + i].id);
    }
    corner.style = r.style;
    if (r.style == ChamferCornerStyle::Point) {
      for (const CornerWay &way : r.solution.ways) {
        corner.ways.append(way.name);
      }
      corner.used = r.solution.chosen;
    }
    corner.fell_back = r.solution.fell_back;
    corner.why = r.why;
    out.corners.append(std::move(corner));
  }
  for (const PlanEnd &e : plan.ends) {
    using Kind = ChamferResult::Closing::Kind;
    out.corners[e.corner].closing.append({e.id, plan.faces[e.like].id, e.patch ? Kind::Patch : Kind::EndFace});
  }
  return EditCode::Ok;
}

template EditCode chamfer<double>(topo::Editor<double> &, const ChamferInput &, ChamferResult &);
template EditCode chamfer<float>(topo::Editor<float> &, const ChamferInput &, ChamferResult &);
template EditCode chamfer<geom::Lattice>(topo::Editor<geom::Lattice> &, const ChamferInput &, ChamferResult &);

} // namespace ubertopo::ops
