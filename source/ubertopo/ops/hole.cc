#include "ubertopo/ops/hole.h"

#include <cmath>
#include <vector>

#include "ubertopo/ops/op_support.h"
#include "ubertopo/topo/face_tess.h"

namespace ubertopo::ops {

using ident::ElemKind;
using ident::PersistentId;
using topo::EdgeRef;
using topo::EditCode;
using topo::EmbedTarget;
using topo::FaceRef;
using topo::Grp;
using topo::LoopRef;
using topo::VertRef;

PersistentId hole_root(std::string_view seed, PersistentId face, uint32_t ordinal)
{
  return ident::derive(ident::tag::GeneratorEmit, std::string_view("ubertopo.complex.cutHole"), seed, face, ordinal);
}

template <geom::CoordType C>
EditCode cut_hole(topo::Editor<C> &ed,
                  FaceRef f,
                  std::span<const typename topo::Editor<C>::Point> polygon,
                  std::string_view seed,
                  HoleResult &out)
{
  using Point = typename topo::Editor<C>::Point;
  const topo::Complex<C> &k = ed.complex();
  out = HoleResult{};
  const auto refuse = [&](EditCode c, ElemKind kind, PersistentId id, const char *detail) {
    out.issue = OpIssue{c, kind, id, detail};
    return c;
  };
  if (f.i >= k.faces.capacity() || !k.faces.live(f.i)) {
    return refuse(EditCode::DeadElement, ElemKind::Face, ident::kNoId, "the face isn't live");
  }
  const PersistentId fid = k.face_id(f);
  if (polygon.size() < 3) {
    return refuse(EditCode::BadArgument, ElemKind::Face, fid, "a hole needs 3 corners or more");
  }
  for (const auto &p : polygon) {
    if (!std::isfinite(double(p[0])) || !std::isfinite(double(p[1])) || !std::isfinite(double(p[2]))) {
      return refuse(EditCode::BadArgument, ElemKind::Face, fid, "a corner isn't finite");
    }
    if (Point q = p; !geom::to_input<C>(q)) {
      return refuse(EditCode::BadCoordinate, ElemKind::Face, fid, "a corner is too far to compute with exactly");
    }
  }
  if (!k.faces.template get<".f.surface">()[f.i].none()) {
    return refuse(EditCode::BadArgument, ElemKind::Face, fid, "cutHole cuts flat faces only, not surfaced ones");
  }
  topo::Skeleton<C> sk(k);
  if (topo::face_is_bent<C>(k, f, sk)) {
    return refuse(EditCode::NonPlanarFace, ElemKind::Face, fid,
                  "the face is bent. Split it with ubertopo.complex.triangulate, then cut the hole in one of the triangles");
  }
  if constexpr (topo::kFlatTolerance<C>) {
    const topo::FaceFlatness flat = topo::face_flatness<C>(k, f, sk);
    for (uint32_t i = 0; i < polygon.size() && flat.known; i++) {
      if (!flat.takes(geom::to_double3<C>(polygon[i]))) {
        out.issue = OpIssue{EditCode::NonPlanarFace, ElemKind::Face, fid, "a corner of the hole isn't on the face",
                            std::fabs(flat.height(geom::to_double3<C>(polygon[i]))), i};
        return out.issue.code;
      }
    }
  }
  uint32_t loops = 0;
  k.for_each_loop(f, [&](LoopRef) { loops++; });
  const PersistentId root = hole_root(seed, fid, loops - 1);
  for (uint32_t i = 0; i < polygon.size(); i++) {
    out.vert_ids.append(ident::derive_generator(root, "hole", i));
    if (ed.find_id(Grp::Verts, out.vert_ids[i]).count != 0) {
      return refuse(EditCode::DuplicateId, ElemKind::Face, fid, "a corner's id is taken: cut it with another seed");
    }
  }

  OnCommitScope<C> mode(ed);
  if (const EditCode c = ed.begin("cut hole"); c != EditCode::Ok) {
    return c;
  }
  const auto fail = [&](EditCode c) {
    const topo::EditReport rep = ed.report();
    ed.rollback();
    out.issue = issue_of(k, c, rep);
    if (out.issue.id == ident::kNoId) {
      out.issue.kind = ElemKind::Face, out.issue.id = fid; /* the hole's own rows are gone */
    }
    return c;
  };
  std::vector<VertRef> vs;
  for (uint32_t i = 0; i < polygon.size(); i++) {
    VertRef v;
    if (const EditCode c = ed.make_vertex(polygon[i], out.vert_ids[i], &v); c != EditCode::Ok) {
      return fail(c);
    }
    if (const EditCode c = ed.embed_vertex(v, EmbedTarget::face(f)); c != EditCode::Ok) {
      return fail(c);
    }
    vs.push_back(v);
  }
  std::vector<EdgeRef> chain;
  for (size_t i = 0; i < vs.size(); i++) {
    EdgeRef e;
    const EditCode c = ed.make_edge(vs[i], vs[(i + 1) % vs.size()], ident::kNoId, &e, EmbedTarget::face(f));
    if (c != EditCode::Ok) {
      return fail(c);
    }
    chain.push_back(e);
  }
  if (const EditCode c = ed.add_hole(f, std::span<const EdgeRef>(chain.data(), chain.size())); c != EditCode::Ok) {
    return fail(c);
  }
  if (const EditCode c = ed.commit(); c != EditCode::Ok) {
    /* the validation's, at the outermost commit, which rolled back */
    out.issue = issue_of(k, c, ed.report());
    if (out.issue.id == ident::kNoId) {
      out.issue.kind = ElemKind::Face, out.issue.id = fid;
    }
    return c;
  }
  return EditCode::Ok;
}

template EditCode cut_hole<double>(topo::Editor<double> &,
                                   FaceRef,
                                   std::span<const topo::Editor<double>::Point>,
                                   std::string_view,
                                   HoleResult &);

} // namespace ubertopo::ops
