#pragma once

/* Runs ops::chamfer on a body and checks the result against the body as it was, without using how the operator works. */

#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../ut_test.h"
#include "chamfer_bodies.h"
#include "ubertopo/ops/chamfer/chamfer.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/validate.h"

namespace chamfer_test {

using ops::ChamferEdge;
using ops::ChamferRefusal;
using topo::EdgeRef;
using topo::EditCode;
using topo::FaceRef;
using topo::VertRef;

/* A face as places, for comparing before and after. */
struct FaceShape {
  std::vector<std::vector<D3>> loops;
  D3 normal{0, 0, 0}; /* its length is twice the area */
  D3 point{0, 0, 0};
};
struct EdgeShape {
  PersistentId ends[2]; /* the smaller one first */
  D3 at[2];
  std::vector<PersistentId> faces;
};
/* What a complex holds, by id. */
struct Picture {
  std::map<PersistentId, FaceShape> faces;
  std::map<PersistentId, EdgeShape> edges;
  std::map<PersistentId, D3> verts;

  double volume() const
  {
    double six = 0;
    for (const auto &[id, f] : faces) {
      six += dot(f.normal, f.point);
    }
    return six / 6;
  }
};

template <geom::CoordType C> FaceShape shape_of(const topo::Complex<C> &k, FaceRef f)
{
  FaceShape s;
  k.for_each_loop(f, [&](topo::LoopRef l) {
    s.loops.emplace_back();
    k.for_each_coedge(l, [&](topo::CoedgeRef c) { s.loops.back().push_back(place<C>(k, k.start_vert(c))); });
  });
  s.point = s.loops[0][0];
  for (const auto &loop : s.loops) {
    for (size_t i = 0; i < loop.size(); i++) {
      s.normal = plus(s.normal, cross(sub(loop[i], s.point), sub(loop[(i + 1) % loop.size()], s.point)));
    }
  }
  return s;
}

template <geom::CoordType C> Picture picture(const topo::Complex<C> &k)
{
  Picture p;
  k.faces.for_each_live([&](uint32_t f) { p.faces[k.face_id(FaceRef(f))] = shape_of<C>(k, FaceRef(f)); });
  k.verts.for_each_live([&](uint32_t v) { p.verts[k.vert_id(VertRef(v))] = place<C>(k, VertRef(v)); });
  k.edges.for_each_live([&](uint32_t e) {
    EdgeShape s;
    const auto vs = k.edge_verts(EdgeRef(e));
    const bool swap = k.vert_id(vs[1]) < k.vert_id(vs[0]);
    for (size_t i = 0; i < 2; i++) {
      s.ends[i] = k.vert_id(vs[swap ? 1 - i : i]);
      s.at[i] = place<C>(k, vs[swap ? 1 - i : i]);
    }
    k.for_each_radial(EdgeRef(e), [&](topo::CoedgeRef c) { s.faces.push_back(k.face_id(k.face_of(c))); });
    p.edges[k.edge_id(EdgeRef(e))] = s;
  });
  return p;
}

/* How far points can be from where they should be, in units: rounding, and what the solver's own numbers are off. */
template <geom::CoordType C> constexpr double slack()
{
  return std::is_same_v<C, geom::Lattice> ? 1.01 / kLatticeUnit : std::is_same_v<C, float> ? 3e-6 : 1e-9;
}

/* A narrow face's normal is as far off as its points are, over its width. */
inline bool faces_to(const FaceShape &f, const D3 &n, double off)
{
  double around = 0;
  for (const auto &loop : f.loops) {
    for (size_t i = 0; i < loop.size(); i++) {
      around += len(sub(loop[(i + 1) % loop.size()], loop[i]));
    }
  }
  const double along = dot(n, f.normal);
  return along > 0 && len(plus(f.normal, n, -along)) <= 1e-6 * along + 4 * off * around;
}

template <geom::CoordType C> struct Body {
  topo::Complex<C> k;
  topo::Journal<C> j;
  std::unique_ptr<topo::Editor<C>> ed;
  bool built = false;
  ops::ChamferCornerStyle style = ops::ChamferCornerStyle::Automatic; /* for run() */

  /* @p prepare can add columns and values, before there is an editor. */
  explicit Body(const Shape &s, BuildHow how = {}, bool solid = true,
                const std::function<void(topo::Complex<C> &)> &prepare = {})
  {
    built = build<C>(s, k, how);
    if (built && solid) {
      k.regions.for_each_live([&](uint32_t r) {
        if (r != 0) {
          topo::set_occupancy(k, topo::RegionRef(r), topo::Occupancy::Solid);
        }
      });
    }
    if (prepare) {
      prepare(k);
    }
    topo::EditorOptions o;
    o.validate = topo::ValidateMode::OnCommit;
    o.verify_redo = true;
    ed = std::make_unique<topo::Editor<C>>(k, &j, nullptr, o);
  }

  /* The edge between two places. */
  EdgeRef edge(const D3 &a, const D3 &b) const
  {
    EdgeRef out;
    k.edges.for_each_live([&](uint32_t e) {
      const auto vs = k.edge_verts(EdgeRef(e));
      const D3 p = place<C>(k, vs[0]), q = place<C>(k, vs[1]);
      const double off = 4 * slack<C>();
      if ((len(sub(p, a)) < off && len(sub(q, b)) < off) || (len(sub(p, b)) < off && len(sub(q, a)) < off)) {
        out = EdgeRef(e);
      }
    });
    return out;
  }
  VertRef vert(const D3 &a) const
  {
    VertRef out;
    k.verts.for_each_live([&](uint32_t v) {
      if (len(sub(place<C>(k, VertRef(v)), a)) < 4 * slack<C>()) {
        out = VertRef(v);
      }
    });
    return out;
  }
  FaceRef face(PersistentId id) const
  {
    const topo::IdLookup l = std::as_const(*ed).find_id(topo::Grp::Faces, id);
    return l.count == 1 ? FaceRef(l.row) : FaceRef();
  }
  std::vector<EdgeRef> all_edges() const
  {
    std::vector<EdgeRef> out;
    k.edges.for_each_live([&](uint32_t e) { out.push_back(EdgeRef(e)); });
    return out;
  }
  std::vector<EdgeRef> edges_at(VertRef v) const
  {
    std::vector<EdgeRef> out;
    k.for_each_edge_at(v, [&](EdgeRef e) { out.push_back(e); });
    return out;
  }

  /* Distances in units. */
  std::vector<ChamferEdge> input(const std::vector<EdgeRef> &edges, double a, double b = 0) const
  {
    std::vector<ChamferEdge> out;
    for (const EdgeRef e : edges) {
      out.push_back({e, {a * unit_of<C>(), (b > 0 ? b : a) * unit_of<C>()}, {}});
    }
    return out;
  }
  ops::ChamferResult run(const std::vector<ChamferEdge> &edges, std::string_view seed = {},
                         const std::vector<ops::ChamferCornerChoice> &choices = {},
                         const std::vector<ops::ChamferCornerMaterial> &corners = {})
  {
    ops::ChamferInput in;
    in.edges = edges;
    in.corner_materials = corners;
    in.corner_style = style;
    in.choices = choices;
    in.seed = seed;
    ops::ChamferResult r;
    const EditCode c = ops::chamfer<C>(*ed, in, r);
    UT_CHECK((c == EditCode::Ok) == (r.refusal == ChamferRefusal::None) && c == r.issue.code);
    UT_CHECK(c == EditCode::Ok ? r.message.empty() : (!r.message.empty() && r.chamfers.size() == 0));
    return r;
  }

  /* Makes a triangle with this id, far from the body. */
  void take_face_id(PersistentId id)
  {
    VertRef v[3];
    for (uint32_t i = 0; i < 3; i++) {
      UT_CHECK(ed->make_vertex(to_point<C>({20.0 + (i == 1), 20.0 + (i == 2), 20}), vert_name(500 + i), &v[i]) == EditCode::Ok);
    }
    for (uint32_t i = 0; i < 3; i++) {
      UT_CHECK(ed->make_edge(v[i], v[(i + 1) % 3]) == EditCode::Ok);
    }
    const uint32_t three = 3;
    UT_CHECK(ed->make_face(v, {&three, 1}, id, 0, {}, {}, nullptr) == EditCode::Ok);
  }

  bool valid()
  {
    if (k.regions_dirty && ed->rebuild_regions() != EditCode::Ok) {
      fprintf(stderr, "  rebuild_regions: %s\n", topo::edit_code_name(ed->report().code));
      return false;
    }
    const topo::ValidationReport r = topo::validate(k, topo::ValidateLevel::Global);
    if (!r.ok()) {
      r.print(stderr);
    }
    return r.ok();
  }
  uint32_t solids() const
  {
    uint32_t n = 0;
    k.regions.for_each_live(
        [&](uint32_t r) { n += topo::occupancy(k, topo::RegionRef(r)) == topo::Occupancy::Solid; });
    return n;
  }
};

/* How far the plane of an end face can miss the old vertex. Rounding moves the face's points by a step, and that tilts its
 * plane: more if the face is narrow, and it counts for more if the vertex is far away. */
template <geom::CoordType C> double end_face_misses_by(const FaceShape &f, const D3 &vertex)
{
  double far_off = 0, longest = 0;
  for (const D3 &p : f.loops[0]) {
    far_off = std::max(far_off, len(sub(p, vertex)));
    for (const D3 &q : f.loops[0]) {
      longest = std::max(longest, len(sub(p, q)));
    }
  }
  const double width = len(f.normal) / longest; /* at its narrowest: the normal's length is twice the area */
  return slack<C>() * std::max(8.0, 4 * far_off / width);
}

/* What is wrong with the corners in place of an old vertex, or null, beyond what is true of all vertices. */
template <geom::CoordType C>
const char *wrong_corner(const Picture &before, const Picture &now, const ops::ChamferResult &r,
                         const ops::ChamferResult::Corner &c)
{
  using Kind = ops::ChamferResult::Closing::Kind;
  std::map<PersistentId, const EdgeShape *> chamfers; /* those at the vertex, by their new face */
  std::set<PersistentId> faces;                       /* the old ones at the vertex */
  for (const auto &[id, e] : before.edges) {
    if (e.ends[0] == c.vertex || e.ends[1] == c.vertex) {
      faces.insert(e.faces.begin(), e.faces.end());
      for (const auto &x : r.chamfers) {
        if (x.edge == id) {
          chamfers[x.face] = &e;
        }
      }
    }
  }
  for (const auto &x : c.closing) {
    if (!now.faces.count(x.face) || !faces.count(x.follows)) {
      return "a small face is missing, or follows a face that isn't at the corner";
    }
  }
  if (c.style == ops::ChamferCornerStyle::Automatic || (c.style == ops::ChamferCornerStyle::Point) != (c.ways.size() != 0)) {
    return "a corner's style";
  }
  if (c.why != ops::CornerMisfit::None && (c.style != ops::ChamferCornerStyle::Point || !c.fell_back)) {
    return "a style that doesn't fit was used";
  }
  if (c.style == ops::ChamferCornerStyle::Point) {
    if (c.closing.size() > 1) {
      return "a corner has several end faces";
    }
    for (const auto &x : c.closing) {
      const FaceShape &f = now.faces.at(x.face);
      const D3 &vertex = before.verts.at(c.vertex);
      if (x.kind != Kind::EndFace ||
          std::fabs(dot(unit(f.normal), sub(vertex, f.point))) > end_face_misses_by<C>(f, vertex)) {
        return "an end face's plane misses the vertex";
      }
    }
    return nullptr;
  }

  if (chamfers.size() < 2) {
    return "a patch style with one chamfer";
  }
  const std::set<PersistentId> own(c.verts.begin(), c.verts.end());
  std::set<PersistentId> patch, on_line, in_patch;
  for (const auto &x : c.closing) {
    if (x.kind != Kind::Patch || !patch.insert(x.face).second || !(x.follows == c.closing[0].follows)) {
      return "the faces of a patch";
    }
  }
  /* If a face is divided in its plane, a contact line can cross the dividing edge and end beside the other half. On a
   * lattice, rounding tilts a narrow half by a little over 0.001. */
  const auto one_plane = [&](PersistentId f, PersistentId g) {
    const auto a = before.faces.find(f), b = before.faces.find(g);
    if (a == before.faces.end() || b == before.faces.end()) {
      return false;
    }
    const D3 n = unit(a->second.normal);
    return f == g || (len(cross(n, unit(b->second.normal))) < 3e-3 && faces.count(g) &&
                      std::fabs(dot(n, sub(b->second.point, a->second.point))) < 8 * slack<C>());
  };
  int sides = 0;
  for (const auto &[id, e] : now.edges) {
    const bool here[2] = {own.count(e.ends[0]) > 0, own.count(e.ends[1]) > 0};
    if (!here[0] && !here[1]) {
      continue;
    }
    /* A trimmed edge is on its old line, and a chamfer and a face are in their planes. So what they share is a contact
     * line. */
    bool line = before.edges.count(id) > 0;
    size_t of_patch = 0;
    for (size_t i = 0; i < e.faces.size(); i++) {
      const auto it = chamfers.find(e.faces[i]);
      const PersistentId other = e.faces[e.faces.size() - 1 - i];
      if (it != chamfers.end()) {
        line = line || std::any_of(it->second->faces.begin(), it->second->faces.end(),
                                   [&](const PersistentId &f) { return one_plane(f, other); });
      }
      of_patch += patch.count(e.faces[i]);
      if (patch.count(e.faces[i]) && !patch.count(other) && !chamfers.count(other) && !faces.count(other)) {
        return "a patch's border has something else beside it than the ends of chamfers and faces";
      }
    }
    for (size_t i = 0; i < 2; i++) {
      if (line && here[i]) {
        on_line.insert(e.ends[i]);
      }
      if (of_patch) {
        in_patch.insert(e.ends[i]);
      }
    }
    if (of_patch && (!here[0] || !here[1])) {
      return "a patch reaches another corner";
    }
    sides += of_patch > 0;
  }
  if (on_line != own) {
    return "a new vertex is neither on a contact line nor on an old edge";
  }
  if (!patch.empty() && int(in_patch.size()) - sides + int(patch.size()) != 1) {
    return "a patch isn't in one piece, or has a hole";
  }
  return nullptr;
}

/* What is wrong with a chamfered body, or null. @p before is the body as it was. */
template <geom::CoordType C>
const char *wrong_result(const Picture &before, const Picture &now, const std::vector<ChamferEdge> &edges,
                         const std::vector<PersistentId> &edge_ids, const std::vector<PersistentId> &side_a,
                         const ops::ChamferResult &r)
{
  const double off = slack<C>();
  std::set<PersistentId> gone, corners;
  for (size_t i = 0; i < edges.size(); i++) {
    const EdgeShape &e = before.edges.at(edge_ids[i]);
    if (!(r.chamfers[i].edge == edge_ids[i])) {
      return "the chamfers aren't in the input's order";
    }
    if (now.edges.count(edge_ids[i])) {
      return "a chamfered edge is still there";
    }
    gone.insert(edge_ids[i]);
    corners.insert(e.ends[0]);
    corners.insert(e.ends[1]);
    const auto made = now.faces.find(r.chamfers[i].face);
    if (made == now.faces.end()) {
      return "a chamfer has no face";
    }
    /* the plane through the contact lines on both faces, and the points in it */
    const D3 dir = unit(sub(e.at[1], e.at[0]));
    D3 foot[2], normal[2];
    bool a_found = false, lefts[2];
    if (e.faces.size() != 2) {
      return "a chamfered edge had no two faces";
    }
    for (size_t f = 0; f < 2; f++) {
      const FaceShape &s = before.faces.at(e.faces[f]);
      normal[f] = unit(s.normal);
      /* into the face, found from its outline */
      D3 in{0, 0, 0};
      bool left = false;
      for (const auto &loop : s.loops) {
        for (size_t c = 0; c < loop.size(); c++) {
          const D3 &p = loop[c], &q = loop[(c + 1) % loop.size()];
          if ((p == e.at[0] && q == e.at[1]) || (p == e.at[1] && q == e.at[0])) {
            in = unit(cross(normal[f], sub(q, p)));
            left = p == e.at[0];
          }
        }
      }
      /* a body whose faces look inwards has to name side A */
      const bool a = side_a[i] == ident::kNoId ? left : side_a[i] == e.faces[f];
      a_found = a_found || a;
      lefts[f] = left;
      foot[f] = plus(e.at[0], in, edges[i].distance[a ? 0 : 1] / unit_of<C>());
    }
    if (!a_found) {
      return "an edge has no side A";
    }
    const D3 n = unit(cross(dir, sub(foot[1], foot[0])));
    const D3 out = unit(made->second.normal);
    for (const auto &loop : made->second.loops) {
      for (const D3 &p : loop) {
        if (std::fabs(dot(n, sub(p, foot[0]))) > 4 * off) {
          return "a chamfer isn't in its plane";
        }
      }
    }
    /* Between the normals of both faces, once they look to the same side. A coedge that starts at the smaller end is on
     * the left of one of two such faces only. */
    const size_t like = r.chamfers[i].follows == e.faces[0] ? 0 : 1;
    const D3 middle = plus(normal[like], normal[1 - like], lefts[0] == lefts[1] ? -1 : 1);
    if (!(r.chamfers[i].follows == e.faces[like]) || dot(out, middle) <= 0) {
      return "a chamfer looks the other way than the face it follows";
    }
    if (!faces_to(made->second, dot(out, n) < 0 ? D3{-n[0], -n[1], -n[2]} : n, off)) {
      return "a chamfer's normal is off";
    }
  }
  if (r.corners.size() != corners.size()) {
    return "the number of corners";
  }
  size_t new_verts = 0, new_faces = r.chamfers.size();
  for (const auto &c : r.corners) {
    if (!corners.count(c.vertex) || now.verts.count(c.vertex)) {
      return "an old corner is still there";
    }
    for (const PersistentId v : c.verts) {
      new_verts += now.verts.count(v);
    }
    new_faces += c.closing.size();
    if (const char *why = wrong_corner<C>(before, now, r, c)) {
      return why;
    }
  }
  if (now.faces.size() != before.faces.size() + new_faces ||
      now.verts.size() != before.verts.size() - corners.size() + new_verts)
  {
    return "there are other new faces or vertices";
  }
  /* if all fronts looked outwards they still do, also those of end faces: then the areas cancel out */
  const auto sum = [](const Picture &p, double *around = nullptr) {
    D3 out{0, 0, 0};
    for (const auto &[id, f] : p.faces) {
      out = plus(out, f.normal);
      for (const auto &loop : f.loops) {
        for (size_t i = 0; around && i < loop.size(); i++) {
          *around += len(sub(loop[(i + 1) % loop.size()], loop[i]));
        }
      }
    }
    return len(out);
  };
  double around = 0;
  if (sum(before) < 1e-3 && sum(now, &around) > off * around + 1e-9) {
    return "a new face looks to the wrong side";
  }
  for (const auto &[id, f] : before.faces) {
    const auto it = now.faces.find(id);
    if (it == now.faces.end()) {
      return "an old face is gone";
    }
    const D3 n = unit(f.normal);
    if (!faces_to(it->second, n, off) || it->second.loops.size() != f.loops.size()) {
      return "an old face is turned, or has other holes";
    }
    for (const auto &loop : it->second.loops) {
      for (const D3 &p : loop) {
        if (std::fabs(dot(n, sub(p, f.point))) > 4 * off) {
          return "an old face has left its plane";
        }
      }
    }
  }
  for (const auto &[id, e] : before.edges) {
    if (gone.count(id)) {
      continue;
    }
    const auto it = now.edges.find(id);
    if (it == now.edges.end()) {
      return "an edge that isn't chamfered is gone";
    }
    const D3 dir = unit(sub(e.at[1], e.at[0]));
    for (const D3 &p : it->second.at) {
      if (len(cross(dir, sub(p, e.at[0]))) > 4 * off) {
        return "a trimmed edge has left its line";
      }
    }
    if (!corners.count(e.ends[0]) && !corners.count(e.ends[1]) && it->second.at[0] != e.at[0]) {
      return "an edge far from the chamfers has changed";
    }
    if (std::multiset<PersistentId>(e.faces.begin(), e.faces.end()) !=
        std::multiset<PersistentId>(it->second.faces.begin(), it->second.faces.end()))
    {
      return "an edge has other faces than before";
    }
  }
  return nullptr;
}

/* The end face at a corner. Its ids are empty if there is none. */
inline ops::ChamferResult::Closing end_face(const ops::ChamferResult::Corner &c)
{
  for (const auto &f : c.closing) {
    if (f.kind == ops::ChamferResult::Closing::Kind::EndFace) {
      return f;
    }
  }
  return {};
}

/* Chamfers, checks the result, undoes it and does it again. For a refusal, the body has to be as it was. */
template <geom::CoordType C>
ops::ChamferResult checked(Body<C> &b, const std::vector<ChamferEdge> &edges, const char *what, std::string_view seed = {},
                           const std::vector<ops::ChamferCornerChoice> &choices = {},
                           const std::vector<ops::ChamferCornerMaterial> &corners = {})
{
  const PersistentId h0 = content_hash(b.k);
  const uint32_t undo = b.j.undo_count(), solids = b.solids(), regions = b.k.regions.live_count();
  const Picture before = picture<C>(b.k);
  std::vector<PersistentId> ids, side_a;
  for (const ChamferEdge &e : edges) {
    side_a.push_back(e.side_a ? b.k.face_id(e.side_a) : ident::kNoId);
    ids.push_back(b.k.edges.live(e.edge.i) ? b.k.edge_id(e.edge) : ident::kNoId);
  }
  const ops::ChamferResult r = b.run(edges, seed, choices, corners);
  if (r.refusal != ChamferRefusal::None) {
    UT_CHECK(content_hash(b.k) == h0 && b.j.undo_count() == undo);
    return r;
  }
  const PersistentId h1 = content_hash(b.k);
  const char *why = wrong_result<C>(before, picture<C>(b.k), edges, ids, side_a, r);
  why = why ? why : !b.valid() ? "the body isn't valid" : nullptr;
  why = why ? why : b.solids() != solids || b.k.regions.live_count() != regions ? "a solid was lost" : nullptr;
  if (why) {
    fprintf(stderr, "  %s, %d edges: %s\n", what, int(edges.size()), why);
    UT_CHECK(false);
    return r;
  }
  const PersistentId h2 = content_hash(b.k);
  UT_CHECK(b.j.undo_count() == undo + 2);
  UT_CHECK(b.ed->undo() == EditCode::Ok && content_hash(b.k) == h1);
  UT_CHECK(b.ed->undo() == EditCode::Ok && content_hash(b.k) == h0);
  UT_CHECK(b.ed->redo() == EditCode::Ok && content_hash(b.k) == h1);
  UT_CHECK(b.ed->redo() == EditCode::Ok && content_hash(b.k) == h2);
  return r;
}

} // namespace chamfer_test
