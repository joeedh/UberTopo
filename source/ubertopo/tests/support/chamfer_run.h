#pragma once

/* Runs ops::chamfer on a body and checks the result against the body as it was, without using how the operator works. */

#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../ut_test.h"
#include "chamfer_sides.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/validate.h"

namespace chamfer_test {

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
    UT_CHECK(names_what_exists(r));
    return r;
  }

  bool exists(ident::ElemKind kind, PersistentId id) const
  {
    const topo::Grp g = kind == ident::ElemKind::Vertex ? topo::Grp::Verts :
                        kind == ident::ElemKind::Edge   ? topo::Grp::Edges :
                                                          topo::Grp::Faces;
    return std::as_const(*ed).find_id(g, id).count == 1;
  }
  /* Whether a refusal names only elements that the body has, and says something that isn't just a code. */
  bool names_what_exists(const ops::ChamferResult &r) const
  {
    const bool good = (r.issue.id == ident::kNoId || exists(r.issue.kind, r.issue.id)) &&
                      (r.other == ident::kNoId || exists(r.other_kind, r.other)) &&
                      (r.message.empty() || r.message.find(' ') != std::string::npos);
    if (!good) {
      fprintf(stderr, "  %s: an element that isn't there, or no sentence: %s\n", ops::chamfer_refusal_name(r.refusal),
              r.message.c_str());
    }
    return good;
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
  return slack<C>() * std::max(8.0, 5 * far_off / width);
}

/* What is wrong with the corners in place of an old vertex in the fan @p fan, or null, beyond what is true of all vertices. */
template <geom::CoordType C>
const char *wrong_corner(const Picture &before, const Picture &now, const ops::ChamferResult &r,
                         const ops::ChamferResult::Corner &c, const Fan &fan)
{
  using Kind = ops::ChamferResult::Closing::Kind;
  std::map<PersistentId, const EdgeShape *> chamfers; /* those of the fan, by their new face */
  const std::set<PersistentId> &faces = fan.faces;    /* the old ones */
  for (const auto &x : r.chamfers) {
    if (fan.edges.count(x.edge)) {
      chamfers[x.face] = &before.edges.at(x.edge);
    }
  }
  for (const auto &x : c.closing) {
    if (!now.faces.count(x.face) || !faces.count(x.follows)) {
      return "a small face is missing, or follows a face that isn't at the corner";
    }
  }
  const std::set<PersistentId> own(c.verts.begin(), c.verts.end());
  std::set<PersistentId> touched; /* the corners of the faces that the fan has now */
  const auto of_fan = [&](const EdgeShape &e) {
    return std::any_of(e.faces.begin(), e.faces.end(), [&](const PersistentId &f) {
      return faces.count(f) || chamfers.count(f) ||
             std::any_of(c.closing.begin(), c.closing.end(), [&](const auto &x) { return x.face == f; });
    });
  };
  for (const auto &[id, e] : now.edges) {
    if (of_fan(e)) {
      touched.insert(e.ends, e.ends + 2);
    }
  }
  if (own.size() != c.verts.size() || !std::includes(touched.begin(), touched.end(), own.begin(), own.end())) {
    return "a corner's vertices aren't in its fan";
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
    if ((!here[0] && !here[1]) || !of_fan(e)) {
      continue;
    }
    /* A trimmed edge is on its old line, and a chamfer and a face are in their planes. So what they share is a contact
     * line. */
    bool line = before.edges.count(id) > 0;
    /* The other half of a divided face can be missing at a rim. Then the contact line has no face beside it there. */
    if (const auto it = chamfers.find(e.faces[0]); it != chamfers.end() && e.faces.size() == 1) {
      for (const PersistentId &f : it->second->faces) {
        const D3 n = unit(before.faces.at(f).normal);
        line = line || std::all_of(e.at, e.at + 2, [&](const D3 &p) {
          return std::fabs(dot(n, sub(p, before.faces.at(f).point))) < 4 * slack<C>();
        });
      }
    }
    /* If the gap at a rim lies in the plane of a face that isn't beside it, an old edge can go on along its line on the other
     * side of the vertex. Only one of its faces is there, and the gap has taken the place of the other. */
    if (e.faces.size() == 1 && faces.count(e.faces[0])) {
      for (const PersistentId &x : fan.edges) {
        const EdgeShape &old = before.edges.at(x);
        const D3 dir = unit(sub(old.at[1], old.at[0]));
        line = line || (std::ranges::any_of(old.faces, [&](const PersistentId &f) { return f == e.faces[0]; }) &&
                        std::all_of(e.at, e.at + 2, [&](const D3 &p) {
                          return len(cross(dir, sub(p, old.at[0]))) < 8 * slack<C>();
                        }));
      }
    }
    size_t of_patch = 0;
    for (size_t i = 0; i < e.faces.size(); i++) {
      const auto it = chamfers.find(e.faces[i]);
      const PersistentId other = e.faces[e.faces.size() - 1 - i];
      if (it != chamfers.end()) {
        /* Halves of a small body can be tilted by more. But the contact line stays in the plane of the face it is on. */
        const auto in_plane_of = [&](const PersistentId &f) {
          const FaceShape &followed = before.faces.at(f);
          return faces.count(other) && std::all_of(e.at, e.at + 2, [&](const D3 &p) {
                   return std::fabs(dot(unit(followed.normal), sub(p, followed.point))) < 1.5 * slack<C>();
                 });
        };
        line = line || std::any_of(it->second->faces.begin(), it->second->faces.end(),
                                   [&](const PersistentId &f) { return one_plane(f, other) || in_plane_of(f); });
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

/* What is wrong with the face in place of the edge @p e, or null. */
template <geom::CoordType C>
const char *wrong_chamfer(const Picture &before, const FaceShape &now, const EdgeShape &e, const ChamferEdge &input,
                          const EdgeRules &rules, const ops::ChamferResult::Chamfer &made)
{
  const double off = slack<C>();
  if (!(made.follows == rules.follows)) {
    return "a chamfer follows the wrong face";
  }
  /* the plane through the contact lines on both faces, and the points in it */
  const D3 dir = unit(sub(e.at[1], e.at[0]));
  D3 foot[2], normal[2];
  bool lefts[2];
  if (e.faces.size() != 2) {
    return "a chamfered edge had no two faces";
  }
  for (size_t f = 0; f < 2; f++) {
    const FaceShape &s = before.faces.at(e.faces[f]);
    normal[f] = unit(s.normal);
    const Inwards in = into_face(s, e);
    lefts[f] = in.left;
    foot[f] = plus(e.at[0], in.dir, input.distance[rules.side_a == e.faces[f] ? 0 : 1] / unit_of<C>());
  }
  const D3 n = unit(cross(dir, sub(foot[1], foot[0])));
  const D3 out = unit(now.normal);
  for (const auto &loop : now.loops) {
    for (const D3 &p : loop) {
      if (std::fabs(dot(n, sub(p, foot[0]))) > 4 * off) {
        return "a chamfer isn't in its plane";
      }
    }
  }
  /* Between the normals of both faces, once they look to the same side. A coedge that starts at the smaller end is on
   * the left of one of two such faces only. */
  const size_t like = made.follows == e.faces[0] ? 0 : 1;
  const D3 middle = plus(normal[like], normal[1 - like], lefts[0] == lefts[1] ? -1 : 1);
  if (!(made.follows == e.faces[like]) || dot(out, middle) <= 0) {
    return "a chamfer looks the other way than the face it follows";
  }
  if (!faces_to(now, dot(out, n) < 0 ? D3{-n[0], -n[1], -n[2]} : n, off)) {
    return "a chamfer's normal is off";
  }
  return nullptr;
}

/* What is wrong with the list of corners and with which vertices exist, or null. The check expects each vertex to be
 * removed. A vertex with several fans stays if one fan still needs the vertex (a fan with no chamfered edge, or with a
 * point at the same place). */
template <geom::CoordType C>
const char *wrong_verts(const Picture &before, const Picture &now, const std::set<PersistentId> &corners, const Fans &fans,
                        const ops::ChamferResult &r)
{
  std::set<PersistentId> made;
  size_t at = 0, gone = 0;
  for (const PersistentId &v : corners) {
    const D3 &place = before.verts.at(v);
    size_t chamfered = 0;
    for (const Fan &f : fans.at(v)) {
      chamfered += std::any_of(r.chamfers.begin(), r.chamfers.end(), [&](const auto &x) { return f.edges.count(x.edge) > 0; });
    }
    bool needed = chamfered < fans.at(v).size();
    for (size_t i = at; i < at + chamfered && i < r.corners.size(); i++) {
      for (const PersistentId &x : r.corners[i].verts) {
        needed = needed || x == v;
        if (!now.verts.count(x) || (!(x == v) && (before.verts.count(x) || !made.insert(x).second))) {
          return "a corner's vertex is missing, or isn't new, or belongs to two corners";
        }
        if (!(x == v) && fans.at(v).size() > 1 && now.verts.at(x) == place) {
          return "there is a new vertex in the place of the old one";
        }
      }
    }
    if (needed && fans.at(v).size() < 2) {
      return "an old corner is still used";
    }
    const auto still = now.verts.find(v);
    if ((still != now.verts.end()) != needed || (needed && !(still->second == place))) {
      return needed ? "an old corner is gone or has moved" : "an old corner is still there";
    }
    gone += !needed;
    for (const size_t end = at + chamfered; at < end; at++) {
      if (at >= r.corners.size() || !(r.corners[at].vertex == v)) {
        return "the list of corners";
      }
      if (r.corners[at].vertex_stays != needed) {
        return "a corner is wrong about whether its vertex stays";
      }
    }
  }
  if (at != r.corners.size()) {
    return "the number of corners";
  }
  return now.verts.size() != before.verts.size() - gone + made.size() ? "there are other new vertices" : nullptr;
}

/* What is wrong with a chamfered body, or null. @p before is the body as it was. */
template <geom::CoordType C>
const char *wrong_result(const Picture &before, const Picture &now, const std::vector<ChamferEdge> &edges,
                         const std::vector<PersistentId> &edge_ids, const std::vector<PersistentId> &side_a,
                         const ops::ChamferResult &r)
{
  const double off = slack<C>();
  std::set<PersistentId> gone, corners;
  std::vector<Expected<C>> expected;
  for (const Doubt doubt : kDoubts) {
    expected.emplace_back(before, edges, edge_ids, side_a, doubt);
  }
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
    const char *why = nullptr; /* of the first assumption */
    const bool right = std::any_of(expected.begin(), expected.end(), [&](const Expected<C> &x) {
      const char *no = wrong_chamfer<C>(before, made->second, e, edges[i], x.of(edge_ids[i]), r.chamfers[i]);
      why = why ? why : no;
      return !no;
    });
    if (!right) {
      return why;
    }
  }
  const Fans fans(before);
  if (const char *why = wrong_verts<C>(before, now, corners, fans, r)) {
    return why;
  }
  size_t new_faces = r.chamfers.size();
  for (const auto &c : r.corners) {
    const Fan &fan = fans.of(r, c);
    new_faces += c.closing.size();
    if (std::all_of(expected.begin(), expected.end(), [&](const Expected<C> &x) { return x.in_straight_edge(c.vertex, fan); }) &&
        (c.style != ops::ChamferCornerStyle::Point || c.why != ops::CornerMisfit::None || c.ways.size() != 1))
    {
      return "a corner in the middle of a straight edge has a style, or several ways";
    }
    if (const char *why = wrong_corner<C>(before, now, r, c, fan)) {
      return why;
    }
  }
  if (now.faces.size() != before.faces.size() + new_faces) {
    return "there are other new faces";
  }
  /* If all fronts looked to the same side they still do, also those of end faces: then the areas cancel out. The rim of a sheet
   * counts as closed with triangles from one point. */
  const auto sum = [](const Picture &p, double *around = nullptr) {
    D3 out{0, 0, 0};
    for (const auto &[id, e] : p.edges) {
      if (e.faces.size() == 1) {
        const D3 rim = cross(e.at[1], e.at[0]);
        out = plus(out, rim, into_face(p.faces.at(e.faces[0]), e).left ? 1 : -1);
      }
    }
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
  const bool agree = std::all_of(before.edges.begin(), before.edges.end(), [&](const auto &x) {
    const EdgeShape &e = x.second;
    return e.faces.size() != 2 ||
           into_face(before.faces.at(e.faces[0]), e).left != into_face(before.faces.at(e.faces[1]), e).left;
  });
  double around = 0;
  if (agree && sum(before) < 1e-3 && sum(now, &around) > off * around + 1e-9) {
    return "a new face looks to the wrong side";
  }
  /* the fan at a vertex that has an edge, if a chamfer ends in it */
  const auto chamfered = [&](PersistentId vertex, PersistentId edge) -> const Fan * {
    if (!corners.count(vertex)) {
      return nullptr;
    }
    const Fan &f = fans.with(vertex, edge);
    return std::any_of(f.edges.begin(), f.edges.end(), [&](const PersistentId &e) { return gone.count(e) > 0; }) ? &f : nullptr;
  };
  std::set<PersistentId> changed; /* the faces of those fans */
  for (const auto &x : r.chamfers) {
    for (const PersistentId &v : before.edges.at(x.edge).ends) {
      const Fan &f = fans.with(v, x.edge);
      changed.insert(f.faces.begin(), f.faces.end());
    }
  }
  for (const auto &[id, f] : before.faces) {
    const auto it = now.faces.find(id);
    if (it == now.faces.end()) {
      return "an old face is gone";
    }
    if (!changed.count(id)) {
      if (it->second.loops != f.loops) {
        return "a face far from the chamfers has changed";
      }
      continue; /* it can be curved, or bent */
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
    bool touched = false;
    for (size_t i = 0; i < 2; i++) {
      const EdgeShape &x = it->second;
      const bool same = (x.ends[0] == e.ends[i] && x.at[0] == e.at[i]) || (x.ends[1] == e.ends[i] && x.at[1] == e.at[i]);
      if (chamfered(e.ends[i], id)) {
        touched = true;
      }
      else if (!same) {
        return "an edge's end far from the chamfers has changed";
      }
    }
    const D3 dir = unit(sub(e.at[1], e.at[0]));
    for (const D3 &p : it->second.at) {
      if (len(cross(dir, sub(p, e.at[0]))) > 4 * off) {
        return "a trimmed edge has left its line";
      }
    }
    if (!touched && it->second.at[0] != e.at[0]) {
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

/* Chamfers, checks the result, undoes it and does it again. A refused chamfer must leave the body unchanged. */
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
