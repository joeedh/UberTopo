#include "ubertopo/ops/chamfer/chamfer_planner.h"
#include "ubertopo/ops/chamfer/corner_join.h"
#include "ubertopo/topo/face_geom.h"

namespace ubertopo::ops::chamfer_detail {

namespace {

/** False if @p p isn't finite or is out of range. */
template <geom::CoordType C> bool round_to(const double3 &p, geom::Point<C> &out)
{
  for (int i = 0; i < 3; i++) {
    if constexpr (std::is_same_v<C, geom::Lattice>) {
      if (!(std::fabs(p[i]) < 1e15)) {
        return false;
      }
      out[i] = geom::Lattice(int64_t(std::llround(p[i])));
    }
    else {
      out[i] = C(p[i]);
    }
  }
  return geom::to_input<C>(out);
}

} // namespace

/* How far a place is from the planes of the point's chamfers. @p x is measured from the vertex. */
template <geom::CoordType C>
double Planner<C>::from_chamfers(const PlanCornerRing &r, const CornerWay::Point &point, const double3 &x) const
{
  double most = 0;
  for (const int i : r.chamfer) {
    if (i >= 0 && is_on(point, p_.chamfers[i].edge_id, CornerPlaneKind::Chamfer)) {
      const PlanChamfer &c = p_.chamfers[i];
      most = std::max(most, std::fabs(dot(c.normal, sub(x, c.off[0]))));
    }
  }
  return most;
}

/* True if a new vertex is where it should be, but for rounding. Joining points of a corner can take one out of its planes, or
 * away from an old edge that ends there. @p x is measured from the vertex. */
template <geom::CoordType C>
bool Planner<C>::in_place(const PlanCornerRing &r, const CornerWay &way, uint32_t point, const double3 &x) const
{
  double most = from_chamfers(r, way.points[point], x);
  for (size_t i = 0; i < r.faces.size(); i++) {
    if (int(i) != r.open && is_on(way.points[point], p_.faces[r.faces[i]].id, CornerPlaneKind::Face)) {
      most = std::max(most, std::fabs(dot(p_.faces[r.faces[i]].normal, x)));
    }
    if (r.chamfer[i] < 0 && last_of(way.faces[i]) == point) {
      most = std::max(most, length(cross(x, unit(sub(at(other_end(r.edges[i], r.vert)), at(r.vert))))));
    }
  }
  return most <= 2 * close_to(r);
}

/* Where a point is on the old edge that ends there, as a part of @p along, which goes from the vertex to the edge's far end.
 *
 * The solver has the line where the planes of the edge's faces meet. If they are nearly one plane, rounding turns that line,
 * and the place on the edge that is closest to the solver's point isn't in the chamfer. So then it is the place where the edge
 * goes through the chamfer. */
template <geom::CoordType C>
double Planner<C>::along_edge(const PlanCornerRing &r, const CornerWay::Point &point, const double3 &along) const
{
  const double t = dot(double3(point.at[0], point.at[1], point.at[2]), along) / dot(along, along);
  if (from_chamfers(r, point, scaled(along, t)) <= close_to(r)) {
    return t;
  }
  double sum = 0, squares = 0;
  for (const int i : r.chamfer) {
    if (i >= 0 && is_on(point, p_.chamfers[i].edge_id, CornerPlaneKind::Chamfer)) {
      const PlanChamfer &c = p_.chamfers[i];
      const double rate = dot(c.normal, along);
      sum += rate * dot(c.normal, c.off[0]);
      squares += rate * rate;
    }
  }
  return squares > 0 ? sum / squares : t;
}

/* The new vertices. A coordinate that all points of a line or a face share is computed in one way for all of them, so
 * that they still share it after rounding. */
template <geom::CoordType C>
EditCode Planner<C>::place_points(PlanCornerRing &r, std::vector<geom::Point<C>> &places)
{
  CornerWay &way = r.solution.ways[r.solution.chosen];
  const double3 p = at(r.vert);
  const size_t n = r.faces.size();
  places.assign(way.points.size(), {});
  for (uint32_t pi = 0; pi < way.points.size(); pi++) {
    const CornerWay::Point &point = way.points[pi];
    double3 q(p[0] + point.at[0], p[1] + point.at[1], p[2] + point.at[2]);
    const auto on = [&](PersistentId id, CornerPlaneKind kind) { return is_on(point, id, kind); };
    bool kept[3] = {false, false, false}; /* an old edge through the point doesn't change this coordinate */
    for (size_t i = 0; i < n; i++) {
      if (r.chamfer[i] < 0 && last_of(way.faces[i]) == pi) {
        const double3 far = at(other_end(r.edges[i], r.vert)), along = sub(far, p);
        const double t = along_edge(r, point, along);
        for (int x = 0; x < 3; x++) {
          q[x] = p[x] + t * along[x];
          kept[x] = kept[x] || along[x] == 0;
        }
      }
    }
    for (size_t i = 0; i < n; i++) {
      if (r.chamfer[i] < 0) {
        continue;
      }
      const PlanChamfer &c = p_.chamfers[r.chamfer[i]];
      for (int s = 0; s < 2; s++) {
        if (on(c.edge_id, CornerPlaneKind::Chamfer) && on(p_.faces[c.face[s]].id, CornerPlaneKind::Face)) {
          for (int x = 0; x < 3; x++) {
            q[x] = c.level[x] && !kept[x] ? p[x] + c.off[s][x] : q[x];
          }
        }
      }
    }
    for (const uint32_t f : r.faces) {
      for (int x = 0; x < 3 && f != NONE; x++) {
        if (p_.faces[f].level[x] && on(p_.faces[f].id, CornerPlaneKind::Face)) {
          q[x] = p[x];
        }
      }
    }
    if (!round_to<C>(q, places[pi])) {
      return no(ChamferRefusal::Edit, ElemKind::Vertex, r.id, "a new vertex is too far away to compute with exactly",
                EditCode::BadCoordinate);
    }
    if (!in_place(r, way, pi, sub(geom::to_double3<C>(places[pi]), p))) {
      return no(ChamferRefusal::BadCorner, ElemKind::Vertex, r.id,
                "the coordinates aren't exact enough to join the chamfers at a corner");
    }
  }
  if (!join_points(way, places)) {
    return no(ChamferRefusal::BadCorner, ElemKind::Vertex, r.id,
              "the chamfers are too small at a corner: after rounding, its points don't have a sensible order");
  }
  return EditCode::Ok;
}

/* True if the complex takes every face of the patch. */
template <geom::CoordType C>
bool Planner<C>::patch_is_flat(const CornerWay &way, const std::vector<geom::Point<C>> &places) const
{
  for (const CornerWay::PatchFace &f : way.patch) {
    std::vector<geom::Point<C>> pts;
    for (const uint32_t i : f.outline) {
      pts.push_back(places[i]);
    }
    const uint32_t off[2] = {0, uint32_t(pts.size())};
    const geom::PolyView<C> view{pts, off};
    if (pts.size() > 3 && !topo::face_points_planar<C>(view) && !topo::face_flat_enough<C>(view, view)) {
      return false;
    }
  }
  return true;
}

/* place_points(), and if rounding has bent a face of the patch, the same with triangles. Those can't be bent. If no triangles
 * fit, the editor refuses the face. */
template <geom::CoordType C>
EditCode Planner<C>::place_corner(PlanCornerRing &r, std::vector<geom::Point<C>> &places)
{
  if (const EditCode c = place_points(r, places); c != EditCode::Ok) {
    return c;
  }
  if (!k_.allows_projectable() && !patch_is_flat(r.way(), places)) {
    CornerStyleSolution s = solve_corner_style(corner_of(r), patch_style(r.style), true);
    if (s.fits()) {
      r.solution.ways[0] = std::move(s.way);
      return place_points(r, places);
    }
  }
  return EditCode::Ok;
}

template <geom::CoordType C> EditCode Planner<C>::make_verts()
{
  for (uint32_t ri = 0; ri < p_.corners.size(); ri++) {
    PlanCornerRing &r = p_.corners[ri];
    std::vector<geom::Point<C>> places;
    if (const EditCode c = place_corner(r, places); c != EditCode::Ok) {
      return c;
    }
    const CornerWay &way = r.way();
    r.first_vert = uint32_t(p_.verts.size());
    for (uint32_t pi = 0; pi < way.points.size(); pi++) {
      const CornerWay::Point &point = way.points[pi];
      NewVert<C> v;
      v.corner = ri;
      v.pos = places[pi];
      if (r.several && v.pos == k_.pos(r.vert)) {
        /* another fan may have a point here too, or need the vertex */
        v.is_old = true;
        v.id = r.id;
        p_.verts.push_back(v);
        const RingsAt at = corners_at_.at(r.vert.i);
        for (uint32_t i = 0; i < at.count; i++) {
          p_.corners[at.first + i].stays = true;
        }
        continue;
      }
      ident::Hasher128 h(ident::tag::GeneratorEmit);
      const auto put = [&](const CornerPlane &plane) {
        ident::detail::put(h, plane.id);
        h.u32(uint32_t(plane.kind));
      };
      if (r.style == ChamferCornerStyle::Point) {
        for (const CornerPlane &plane : point.planes) {
          put(plane);
        }
        v.id = ident::derive_generator(root_, "vert", r.id.hi, r.id.lo, h.finish());
      }
      else {
        /* two points can have the same planes, but a ray ends at one point only */
        h.u32(uint32_t(r.style));
        for (const CornerPlanePair &ray : point.rays) {
          put(ray.a);
          put(ray.b);
        }
        v.id = ident::derive_generator(root_, "patch vert", r.id.hi, r.id.lo, h.finish());
      }
      p_.verts.push_back(v);
    }
  }
  return EditCode::Ok;
}

template <geom::CoordType C> EditCode Planner<C>::make_outlines()
{
  for (uint32_t fi = 0; fi < p_.faces.size(); fi++) {
    PlanFace &f = p_.faces[fi];
    k_.for_each_loop(f.face, [&](LoopRef l) {
      const size_t before = f.outline.size();
      k_.for_each_coedge(l, [&](CoedgeRef c) {
        const VertRef v = k_.start_vert(c);
        const PlanCornerRing *ring = ring_at(v, k_.edge_of(c));
        if (!ring) {
          f.outline.push_back({{false, v.i}, c});
          return;
        }
        const PlanCornerRing &r = *ring;
        const size_t i = size_t(std::find(r.faces.begin(), r.faces.end(), fi) - r.faces.begin());
        each_point(r, r.way().faces[i], r.turned[i], [&](PlanVert p) { f.outline.push_back({p, c}); });
      });
      f.loops.push_back(l);
      f.loop_sizes.push_back(uint32_t(f.outline.size() - before));
    });
  }
  for (PlanChamfer &c : p_.chamfers) {
    PlanVert first[2][2]; /* by end and side: the ends of the contact lines */
    for (int end = 0; end < 2; end++) {
      const PlanCornerRing &r = *ring_at(c.ends[end], c.edge);
      const size_t i = slot(r, c.edge), before = (i + r.faces.size() - 1) % r.faces.size();
      const auto &list = r.way().chamfers[i];
      const bool turned = r.turned[r.faces[i] == c.face[c.follow] ? i : before];
      each_point(r, list, turned, [&](PlanVert p) { c.outline.push_back(p); });
      const int s = c.face[0] == r.faces[i] ? 0 : 1;
      first[end][s] = {true, r.first_vert + list[0]};
      first[end][1 - s] = {true, r.first_vert + last_of(list)};
    }
    for (uint32_t s = 0; s < 2; s++) {
      /* on the side that the chamfer follows, both faces beside the edge follow the same face */
      p_.new_edges.push_back({{first[0][s], first[1][s]}, s == c.follow ? EdgeRef() : c.edge, ElemKind::Edge, c.edge_id});
    }
  }
  for (PlanEdge &e : p_.edges) {
    for (int end = 0; end < 2; end++) {
      if (const PlanCornerRing *r = ring_at(e.ends[end], e.edge)) {
        e.now[end] = {true, r->first_vert + last_of(r->way().faces[slot(*r, e.edge)])};
      }
    }
  }
  for (uint32_t ri = 0; ri < p_.corners.size(); ri++) {
    const PlanCornerRing &r = p_.corners[ri];
    const CornerWay &way = r.way();
    if (way.patch.size() != 0) {
      make_patch(ri);
    }
    if (way.end.size() == 0) {
      continue;
    }
    PlanEnd e;
    e.corner = ri;
    e.id = ident::derive_generator(root_, "end", r.id.hi, r.id.lo, way.end_plane.id.hi, way.end_plane.id.lo,
                                   uint32_t(way.end_plane.kind));
    std::vector<uint32_t> beside; /* the chamfers next to it */
    for (const CornerWay::Edge &x : way.new_edges) {
      if (x.left == way.end_plane || x.right == way.end_plane) {
        const CornerPlane other = x.left == way.end_plane ? x.right : x.left;
        for (const int c : r.chamfer) {
          if (c >= 0 && other.is_chamfer() && p_.chamfers[c].edge_id == other.id) {
            beside.push_back(uint32_t(c));
          }
        }
      }
    }
    follow_.set(e, p_, std::move(beside));
    const size_t i = size_t(std::find(r.faces.begin(), r.faces.end(), e.like) - r.faces.begin());
    each_point(r, way.end, r.turned[i], [&](PlanVert p) { e.outline.push_back(p); });
    p_.ends.push_back(std::move(e));
  }
  for (const PlanCornerRing &r : p_.corners) {
    for (const CornerWay::Edge &e : r.way().new_edges) {
      p_.new_edges.push_back({{{true, r.first_vert + e.a}, {true, r.first_vert + e.b}},
                              between(r, followed(r, e.left), followed(r, e.right)), ElemKind::Vertex, r.id});
    }
  }
  return EditCode::Ok;
}

/* The faces of a patch. All of them follow the same face, since one in the middle may have no chamfer beside it. */
template <geom::CoordType C> void Planner<C>::make_patch(uint32_t ri)
{
  const PlanCornerRing &r = p_.corners[ri];
  PlanEnd like;
  like.corner = ri;
  like.patch = true;
  follow_.set(like, p_, {});
  const bool turned = r.turned[size_t(std::find(r.faces.begin(), r.faces.end(), like.like) - r.faces.begin())];
  for (const CornerWay::PatchFace &f : r.way().patch) {
    PlanEnd e = like;
    std::vector<PersistentId> ids;
    each_point(r, f.outline, turned, [&](PlanVert p) {
      e.outline.push_back(p);
      ids.push_back(p_.verts[p.i].id);
    });
    std::sort(ids.begin(), ids.end());
    ident::Hasher128 h(ident::tag::GeneratorEmit);
    h.u32(uint32_t(r.style));
    for (const PersistentId id : ids) {
      ident::detail::put(h, id);
    }
    e.id = ident::derive_generator(root_, "patch", r.id.hi, r.id.lo, h.finish());
    p_.ends.push_back(std::move(e));
  }
}

/* The old face that a face at a corner is or follows. NONE for the gap at a rim. */
template <geom::CoordType C> uint32_t Planner<C>::followed(const PlanCornerRing &r, const CornerPlane &plane) const
{
  for (const uint32_t f : r.faces) {
    if (f != NONE && plane == CornerPlane{p_.faces[f].id, CornerPlaneKind::Face}) {
      return f;
    }
  }
  if (plane.is_patch() || (r.way().end.size() != 0 && plane == r.way().end_plane)) {
    for (const PlanEnd &e : p_.ends) {
      if (&p_.corners[e.corner] == &r) {
        return e.like;
      }
    }
  }
  for (const int i : r.chamfer) {
    if (i >= 0 && plane == CornerPlane{p_.chamfers[i].edge_id, CornerPlaneKind::Chamfer}) {
      return p_.chamfers[i].face[p_.chamfers[i].follow];
    }
  }
  return NONE;
}

/* The old edge at a corner between two faces, the one with the smallest id if there are several. With NONE for one of them it
 * is the rim edge of the other one. */
template <geom::CoordType C> EdgeRef Planner<C>::between(const PlanCornerRing &r, uint32_t a, uint32_t b) const
{
  EdgeRef out;
  for (size_t i = 0; i < r.edges.size(); i++) {
    const uint32_t x = r.faces[i], y = r.faces[(i + r.faces.size() - 1) % r.faces.size()];
    if (a != b && ((x == a && y == b) || (x == b && y == a)) &&
        (!out || k_.edge_id(r.edges[i]) < k_.edge_id(out)))
    {
      out = r.edges[i];
    }
  }
  return out;
}

template <geom::CoordType C> EditCode Planner<C>::check_ids()
{
  const char *text = "an id of the chamfer is used already: chamfer it with another seed";
  for (const PlanChamfer &c : p_.chamfers) {
    if (ed_.find_id(topo::Grp::Faces, c.face_id).count != 0) {
      return no(ChamferRefusal::IdTaken, ElemKind::Edge, c.edge_id, text, EditCode::DuplicateId);
    }
  }
  for (const PlanEnd &e : p_.ends) {
    if (ed_.find_id(topo::Grp::Faces, e.id).count != 0) {
      return no(ChamferRefusal::IdTaken, ElemKind::Vertex, p_.corners[e.corner].id, text, EditCode::DuplicateId);
    }
  }
  for (const NewVert<C> &v : p_.verts) {
    if (!v.is_old && ed_.find_id(topo::Grp::Verts, v.id).count != 0) {
      return no(ChamferRefusal::IdTaken, ElemKind::Vertex, p_.corners[v.corner].id, text, EditCode::DuplicateId);
    }
  }
  return EditCode::Ok;
}

EditCode refuse(ChamferResult &out, ChamferRefusal r, EditCode code, ElemKind kind, PersistentId id, const char *text)
{
  out.refusal = r;
  out.issue = OpIssue{code, kind, id, text};
  out.message = text ? text : "";
  return code;
}

template <geom::CoordType C>
EditCode make_plan(const topo::Editor<C> &ed, const ChamferInput &input, Plan<C> &plan, ChamferResult &out, bool flat,
                   double merge, const Plan<C> *first)
{
  return Planner<C>(ed, input, plan, out, flat, merge, first).run();
}

template EditCode make_plan<double>(const topo::Editor<double> &, const ChamferInput &, Plan<double> &, ChamferResult &, bool,
                                    double, const Plan<double> *);
template EditCode make_plan<float>(const topo::Editor<float> &, const ChamferInput &, Plan<float> &, ChamferResult &, bool,
                                   double, const Plan<float> *);
template EditCode make_plan<geom::Lattice>(const topo::Editor<geom::Lattice> &, const ChamferInput &, Plan<geom::Lattice> &,
                                           ChamferResult &, bool, double, const Plan<geom::Lattice> *);

/* chamfer_corners.cc calls these. */
template EditCode Planner<double>::place_corner(PlanCornerRing &, std::vector<geom::Point<double>> &);
template EditCode Planner<float>::place_corner(PlanCornerRing &, std::vector<geom::Point<float>> &);
template EditCode Planner<geom::Lattice>::place_corner(PlanCornerRing &, std::vector<geom::Point<geom::Lattice>> &);
template EditCode Planner<double>::make_verts();
template EditCode Planner<float>::make_verts();
template EditCode Planner<geom::Lattice>::make_verts();
template EditCode Planner<double>::make_outlines();
template EditCode Planner<float>::make_outlines();
template EditCode Planner<geom::Lattice>::make_outlines();

} // namespace ubertopo::ops::chamfer_detail
