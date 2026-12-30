#include "ubertopo/ops/chamfer/chamfer_plan.h"

#include <limits>
#include <set>
#include <type_traits>

#include "ubertopo/ops/chamfer/chamfer_follow.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/flat_enough.h"
#include "ubertopo/topo/occupancy.h"

namespace ubertopo::ops::chamfer_detail {

using ident::ElemKind;
using topo::EditCode;

namespace {

double largest_of(const double3 &p)
{
  return std::max({std::fabs(p[0]), std::fabs(p[1]), std::fabs(p[2])});
}

uint32_t last_of(const litestl::util::Vector<uint32_t> &list)
{
  return list[list.size() - 1];
}

/** The distance between neighbouring coordinates near @p size. */
template <geom::CoordType C> double step_at(double size)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return 1;
  }
  else {
    const C s = C(size);
    return double(std::nextafter(s, std::numeric_limits<C>::infinity()) - s);
  }
}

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

/** Makes one point of those that @p at puts in the same place. The solver keeps points apart that are close together, for
 * example where two equal chamfers meet on an upright edge, but the exact coordinates of make_verts() can move them to one
 * place. False if two such points aren't joined by edges of no length: then the corner has no sensible shape. */
template <typename Pos> bool join_points(CornerWay &way, std::vector<Pos> &at)
{
  const uint32_t n = uint32_t(at.size());
  std::vector<uint32_t> to(n);
  for (uint32_t i = 0; i < n; i++) {
    to[i] = i;
  }
  const auto root = [&](uint32_t i) {
    while (to[i] != i) {
      i = to[i];
    }
    return i;
  };
  bool any = false;
  for (const CornerWay::Edge &e : way.new_edges) {
    const uint32_t a = root(e.a), b = root(e.b);
    if (a != b && at[a] == at[b]) {
      to[std::max(a, b)] = std::min(a, b);
      any = true;
    }
  }
  for (uint32_t i = 0; i < n; i++) {
    for (uint32_t j = 0; j < i; j++) {
      if (at[i] == at[j] && root(i) != root(j)) {
        return false;
      }
    }
  }
  if (!any) {
    return true;
  }

  CornerWay out = way;
  std::vector<uint32_t> now(n);
  std::vector<Pos> places;
  std::vector<std::vector<CornerPlane>> planes;
  for (uint32_t i = 0; i < n; i++) {
    if (root(i) == i) {
      now[i] = uint32_t(places.size());
      places.push_back(at[i]);
      planes.emplace_back();
    }
    now[i] = now[root(i)]; /* the root has the smallest index */
    planes[now[i]].insert(planes[now[i]].end(), way.points[i].planes.begin(), way.points[i].planes.end());
  }
  out.points.clear();
  for (uint32_t i = 0; i < n; i++) {
    if (root(i) == i) {
      std::vector<CornerPlane> &all = planes[now[i]];
      std::sort(all.begin(), all.end());
      all.erase(std::unique(all.begin(), all.end()), all.end());
      CornerWay::Point p = way.points[i];
      p.planes.clear();
      for (const CornerPlane &plane : all) {
        p.planes.append(plane);
      }
      out.points.append(std::move(p));
    }
  }
  /* false if the outline comes back to a point */
  const auto renumber = [&](litestl::util::Vector<uint32_t> &list, bool closed) {
    std::vector<uint32_t> kept;
    for (const uint32_t i : list) {
      if (kept.empty() || kept.back() != now[i]) {
        kept.push_back(now[i]);
      }
    }
    while (closed && kept.size() > 1 && kept.front() == kept.back()) {
      kept.pop_back();
    }
    list.clear();
    for (const uint32_t i : kept) {
      list.append(i);
    }
    std::sort(kept.begin(), kept.end());
    return std::unique(kept.begin(), kept.end()) == kept.end();
  };
  for (auto &list : out.faces) {
    if (!renumber(list, false)) {
      return false;
    }
  }
  for (auto &list : out.chamfers) {
    if (!renumber(list, false)) {
      return false;
    }
  }
  if (!renumber(out.end, true)) {
    return false;
  }
  const bool end_gone = way.end.size() != 0 && out.end.size() < 3;
  if (end_gone) {
    out.end.clear();
  }
  out.new_edges.clear();
  for (CornerWay::Edge e : way.new_edges) {
    e.a = now[e.a], e.b = now[e.b];
    bool twice = false;
    for (const CornerWay::Edge &x : out.new_edges) {
      twice = twice || (x.a == e.a && x.b == e.b) || (x.a == e.b && x.b == e.a);
    }
    if (twice && !end_gone) {
      return false;
    }
    if (e.a != e.b && !twice) {
      out.new_edges.append(e);
    }
  }
  way = std::move(out);
  at = std::move(places);
  return true;
}

template <geom::CoordType C> class Planner {
public:
  Planner(topo::Editor<C> &ed, const ChamferInput &input, Plan<C> &plan, ChamferResult &out, double merge)
      : ed_(ed), k_(ed.complex()), in_(input), p_(plan), out_(out), merge_(merge), root_(chamfer_root(input.seed)),
        follow_(k_, input)
  {
  }

  EditCode run()
  {
    for (const auto step : {&Planner::read_edges, &Planner::check_material, &Planner::read_faces, &Planner::finish_chamfers,
                            &Planner::read_rings, &Planner::solve, &Planner::check_lengths, &Planner::make_verts,
                            &Planner::make_outlines, &Planner::check_ids})
    {
      if (const EditCode c = (this->*step)(); c != EditCode::Ok) {
        return c;
      }
    }
    return EditCode::Ok;
  }

private:
  topo::Editor<C> &ed_;
  const topo::Complex<C> &k_;
  const ChamferInput &in_;
  Plan<C> &p_;
  ChamferResult &out_;
  double merge_;
  PersistentId root_;
  Follow<C> follow_;
  std::map<uint32_t, uint32_t> face_at_, corner_at_, chamfer_at_; /* row -> index in the plan */

  double3 at(VertRef v) const
  {
    return geom::to_double3<C>(k_.pos(v));
  }
  VertRef other_end(EdgeRef e, VertRef v) const
  {
    const auto vs = k_.edge_verts(e);
    return vs[0] == v ? vs[1] : vs[0];
  }
  EditCode no(ChamferRefusal r, ElemKind kind, PersistentId id, const char *text, EditCode code = EditCode::BadArgument)
  {
    return refuse(out_, r, code, kind, id, text);
  }
  EditCode no_edge(ChamferRefusal r, EdgeRef e, const char *text, EditCode code = EditCode::BadArgument)
  {
    return no(r, ElemKind::Edge, k_.edge_id(e), text, code);
  }

  /* An edge at a corner has to be straight and have two faces. */
  EditCode check_edge(EdgeRef e)
  {
    if (!k_.edges.template get<".e.curve">()[e.i].none()) {
      return no_edge(ChamferRefusal::CurvedEdge, e, "an edge at a corner of the chamfer is curved", EditCode::CurvedEdge);
    }
    int n = 0;
    k_.for_each_radial(e, [&](CoedgeRef) { n++; });
    switch (n) {
      case 0:
        return no_edge(ChamferRefusal::WireEdge, e, "an edge at a corner of the chamfer has no faces");
      case 1:
        return no_edge(ChamferRefusal::OpenEdge, e, "an edge at a corner of the chamfer has a face on one side only");
      case 2:
        return EditCode::Ok;
      default:
        return no_edge(ChamferRefusal::ManyFaces, e, "an edge at a corner of the chamfer has more than two faces");
    }
  }

  EditCode read_edges()
  {
    if (in_.edges.empty()) {
      return no(ChamferRefusal::NoEdges, ElemKind::Edge, ident::kNoId, "no edges to chamfer");
    }
    for (uint32_t i = 0; i < in_.edges.size(); i++) {
      const ChamferEdge &e = in_.edges[i];
      if (e.edge.i >= k_.edges.capacity() || !k_.edges.live(e.edge.i)) {
        return no(ChamferRefusal::DeadEdge, ElemKind::Edge, ident::kNoId, "an edge doesn't exist",
                  EditCode::DeadElement);
      }
      if (!chamfer_at_.emplace(e.edge.i, i).second) {
        return no_edge(ChamferRefusal::EdgeTwice, e.edge, "an edge is given twice");
      }
      for (const double d : e.distance) {
        if (!(d > 0) || !std::isfinite(d)) {
          return no_edge(ChamferRefusal::BadDistance, e.edge, "a distance has to be larger than 0");
        }
      }
      if (const EditCode c = check_edge(e.edge); c != EditCode::Ok) {
        return c;
      }
    }
    std::vector<std::pair<PersistentId, uint32_t>> order;
    for (uint32_t i = 0; i < in_.edges.size(); i++) {
      order.emplace_back(k_.edge_id(in_.edges[i].edge), i);
    }
    std::sort(order.begin(), order.end());
    std::vector<std::pair<PersistentId, uint32_t>> verts;
    for (const auto &[id, i] : order) {
      PlanChamfer c;
      c.input = i;
      c.edge = in_.edges[i].edge;
      c.edge_id = id;
      c.face_id = ident::derive_generator(root_, "chamfer", id.hi, id.lo);
      const auto vs = k_.edge_verts(c.edge);
      const bool swap = k_.vert_id(vs[1]) < k_.vert_id(vs[0]);
      c.ends[0] = vs[swap];
      c.ends[1] = vs[!swap];
      const double3 a = at(c.ends[0]), b = at(c.ends[1]);
      c.length = length(sub(b, a));
      c.dir = unit(sub(b, a));
      for (int x = 0; x < 3; x++) {
        c.level[x] = a[x] == b[x];
      }
      for (const VertRef v : c.ends) {
        verts.emplace_back(k_.vert_id(v), v.i);
      }
      chamfer_at_[c.edge.i] = uint32_t(p_.chamfers.size());
      p_.chamfers.push_back(c);
    }
    std::sort(verts.begin(), verts.end());
    verts.erase(std::unique(verts.begin(), verts.end()), verts.end());
    for (const auto &[id, v] : verts) {
      corner_at_[v] = uint32_t(p_.corners.size());
      PlanCornerRing r;
      r.vert = VertRef(v);
      r.id = id;
      p_.corners.push_back(std::move(r));
    }
    return EditCode::Ok;
  }

  EditCode check_material()
  {
    const EditCode c = follow_.check(corner_at_, out_);
    p_.material = follow_.column();
    return c;
  }

  /* All faces and edges at the corners. */
  EditCode read_faces()
  {
    std::set<std::pair<PersistentId, uint32_t>> faces, edges;
    for (const PlanCornerRing &r : p_.corners) {
      EditCode bad = EditCode::Ok;
      k_.for_each_edge_at(r.vert, [&](EdgeRef e) {
        if (bad != EditCode::Ok || (bad = check_edge(e)) != EditCode::Ok) {
          return;
        }
        k_.for_each_radial(e, [&](CoedgeRef c) { faces.emplace(k_.face_id(k_.face_of(c)), k_.face_of(c).i); });
        if (!chamfer_at_.count(e.i)) {
          edges.emplace(k_.edge_id(e), e.i);
        }
      });
      if (bad != EditCode::Ok) {
        return bad;
      }
    }
    for (const auto &[id, e] : edges) {
      const auto vs = k_.edge_verts(EdgeRef(e));
      PlanEdge pe;
      pe.edge = EdgeRef(e);
      pe.id = id;
      pe.tol = k_.edges.template get<".e.tol">()[e];
      for (int s = 0; s < 2; s++) {
        pe.ends[s] = vs[s];
        pe.now[s] = {false, vs[s].i};
      }
      p_.edges.push_back(pe);
    }
    topo::Skeleton<C> skeleton(k_); /* a face can have curved edges elsewhere */
    for (const auto &[id, f] : faces) {
      PlanFace pf;
      pf.face = FaceRef(f);
      pf.id = id;
      if (const EditCode c = read_face(skeleton, pf); c != EditCode::Ok) {
        return c;
      }
      face_at_[f] = uint32_t(p_.faces.size());
      p_.faces.push_back(std::move(pf));
    }
    return EditCode::Ok;
  }

  EditCode read_face(topo::Skeleton<C> &skeleton, PlanFace &pf)
  {
    const FaceRef f = pf.face;
    const uint8_t flags = k_.face_flags(f);
    if (!k_.faces.template get<".f.surface">()[f.i].none()) {
      return no(ChamferRefusal::SurfacedFace, ElemKind::Face, pf.id, "a face at a corner of the chamfer is curved",
                EditCode::SurfacedFace);
    }
    if (flags & (topo::face_flags::Virtual | topo::face_flags::Aperture)) {
      return no(ChamferRefusal::VirtualFace, ElemKind::Face, pf.id,
                "a face at a corner of the chamfer is virtual or fills an opening");
    }
    pf.flags = topo::with_proj_axis(flags, -1);
    pf.regions = k_.faces.template get<".f.region">()[f.i];
    for (uint32_t s = 0; s < 2; s++) {
      pf.hint[s] = k_.side_hint(f, s);
    }
    topo::FacePoints<C> points;
    points.gather(k_, f, skeleton);
    const geom::PolyView<C> view = points.view();
    const topo::FaceFlatness flat = topo::face_flatness<C>(view);
    pf.normal = flat.normal;
    double largest = 0, twice_area = 0;
    double3 lo = geom::to_double3<C>(view.pts[0]), hi = lo;
    for (uint32_t l = 0; l < view.loop_count(); l++) {
      const auto pts = view.loop(l);
      for (size_t i = 0; i < pts.size(); i++) {
        const double3 a = geom::to_double3<C>(pts[i]), b = geom::to_double3<C>(pts[i + 1 < pts.size() ? i + 1 : 0]);
        twice_area += dot(cross(sub(a, flat.origin), sub(b, flat.origin)), flat.normal);
        largest = std::max(largest, largest_of(a));
        for (int x = 0; x < 3; x++) {
          lo[x] = std::min(lo[x], a[x]);
          hi[x] = std::max(hi[x], a[x]);
        }
      }
    }
    pf.area = twice_area / 2;
    for (int x = 0; x < 3; x++) {
      pf.level[x] = lo[x] == hi[x];
    }
    if (k_.face_proj_axis(f) >= 0) {
      const double step = step_at<C>(largest);
      /* A corner that was rounded to a lattice is less than a step from the plane it should be in. */
      if (!flat.known || (topo::kFlatTolerance<C> ? !flat.flat() : flat.off() > 2 * step)) {
        const EditCode c = no(ChamferRefusal::BentFace, ElemKind::Face, pf.id,
                              "a face at a corner of the chamfer isn't flat", EditCode::NonPlanarFace);
        out_.issue.off = flat.off();
        return c;
      }
      pf.unsure = 2 * std::max(flat.off(), step) * length(sub(hi, lo)) / pf.area;
    }
    return EditCode::Ok;
  }

  /* Whether the solid is behind the front of a face or in front of it, as far as it is known. */
  CornerMaterial material(std::span<const uint32_t> faces, const std::vector<bool> &turned) const
  {
    const auto *column = topo::occupancy_column(k_);
    bool solid[2] = {false, false}, both_sides = false;
    for (size_t i = 0; i < faces.size(); i++) {
      const PlanFace &f = p_.faces[faces[i]];
      both_sides = both_sides || (f.regions[0] == f.regions[1] && f.regions[0] != NONE);
      for (int s = 0; s < 2 && column; s++) {
        const uint32_t r = f.regions[s];
        if (r != NONE && r != 0 && r < column->size() && topo::occupancy_value((*column)[r]) == topo::Occupancy::Solid) {
          solid[turned[i] ? 1 - s : s] = true;
        }
      }
    }
    if (solid[0] != solid[1]) {
      return solid[0] ? CornerMaterial::InFront : CornerMaterial::Behind;
    }
    return solid[0] || both_sides ? CornerMaterial::None : CornerMaterial::Behind;
  }

  /* Which face is side A, the distances, and the contact lines. */
  EditCode finish_chamfers()
  {
    for (PlanChamfer &c : p_.chamfers) {
      std::vector<CoedgeRef> cs;
      k_.for_each_radial(c.edge, [&](CoedgeRef x) { cs.push_back(x); });
      if (k_.face_id(k_.face_of(cs[1])) < k_.face_id(k_.face_of(cs[0]))) {
        std::swap(cs[0], cs[1]);
      }
      const uint32_t faces[2] = {face_at_.at(k_.face_of(cs[0]).i), face_at_.at(k_.face_of(cs[1]).i)};
      /* seen from the front of cs[0]'s face, that face is on the left of its coedge */
      bool first_is_a = k_.start_vert(cs[0]) == c.ends[0];
      const std::vector<bool> turned = {false, k_.sense(cs[0]) == k_.sense(cs[1])};
      if (material(faces, turned) == CornerMaterial::InFront) {
        first_is_a = !first_is_a;
      }
      const ChamferEdge &e = in_.edges[c.input];
      if (e.side_a) {
        if (!(e.side_a == k_.face_of(cs[0])) && !(e.side_a == k_.face_of(cs[1]))) {
          return no_edge(ChamferRefusal::NotASide, c.edge, "side A isn't one of the edge's two faces");
        }
        first_is_a = e.side_a == k_.face_of(cs[0]);
      }
      for (int s = 0; s < 2; s++) {
        const CoedgeRef x = cs[(s == 0) == first_is_a ? 0 : 1];
        const PlanFace &f = p_.faces[c.face[s] = face_at_.at(k_.face_of(x).i)];
        c.distance[s] = e.distance[s];
        const double3 along = scaled(c.dir, k_.start_vert(x) == c.ends[0] ? 1 : -1);
        c.off[s] = scaled(unit(cross(f.normal, along)), c.distance[s]);
      }
      follow_.set(c, p_.faces);
    }
    return EditCode::Ok;
  }

  /* The faces around each corner, counter-clockwise seen from the front of the one with the smallest id. */
  EditCode read_rings()
  {
    for (PlanCornerRing &r : p_.corners) {
      CoedgeRef start; /* leaves the vertex */
      size_t edges = 0;
      k_.for_each_edge_at(r.vert, [&](EdgeRef e) {
        edges++;
        k_.for_each_radial(e, [&](CoedgeRef c) {
          if (k_.start_vert(c) == r.vert &&
              (!start || k_.face_id(k_.face_of(c)) < k_.face_id(k_.face_of(start))))
          {
            start = c;
          }
        });
      });
      CoedgeRef c = start;
      bool turned = false; /* c is then the coedge that comes to the vertex */
      while (r.faces.size() <= edges) {
        r.faces.push_back(face_at_.at(k_.face_of(c).i));
        r.turned.push_back(turned);
        const EdgeRef e = k_.edge_of(c);
        r.edges.push_back(e);
        const auto it = chamfer_at_.find(e.i);
        r.chamfer.push_back(it == chamfer_at_.end() ? -1 : int(it->second));
        /* the face's other edge at the vertex, and the next face across it */
        const CoedgeRef far = turned ? k_.next(c) : k_.prev(c);
        c = k_.radial_next(far);
        turned = k_.start_vert(c) != r.vert;
        if (k_.edge_of(c) == r.edges[0]) {
          break;
        }
      }
      if (r.faces.size() != edges) {
        return no(ChamferRefusal::SeveralFans, ElemKind::Vertex, r.id,
                  "several groups of faces touch only in a corner of the chamfer");
      }
    }
    return EditCode::Ok;
  }

  double3 normal_in(const PlanCornerRing &r, size_t i) const
  {
    return scaled(p_.faces[r.faces[i]].normal, r.turned[i] ? -1 : 1);
  }

  /* The direction of an edge for the solver, which wants it to lie in the planes of both faces. With coordinates on a
   * lattice, a short edge can be off by more than it takes. */
  double3 edge_direction(const PlanCornerRing &r, size_t i) const
  {
    const double3 p = at(r.vert), d = unit(sub(at(other_end(r.edges[i], r.vert)), p));
    const double3 a = normal_in(r, (i + r.faces.size() - 1) % r.faces.size()), b = normal_in(r, i);
    if (std::fabs(dot(d, a)) <= 1e-6 && std::fabs(dot(d, b)) <= 1e-6) {
      return d;
    }
    double3 u = unit(cross(a, b));
    u = scaled(u, dot(u, d) < 0 ? -1 : 1);
    if (length(sub(u, d)) <= 0.02) {
      return u;
    }
    const double3 m = unit(double3(a[0] + b[0], a[1] + b[1], a[2] + b[2]));
    return sub(d, scaled(m, dot(m, d)));
  }

  EditCode solve()
  {
    std::map<uint32_t, const CornerWayName *> chosen;
    for (const ChamferCornerChoice &c : in_.choices) {
      if (!corner_at_.count(c.vertex.i)) {
        const bool live = c.vertex.i < k_.verts.capacity() && k_.verts.live(c.vertex.i);
        return no(ChamferRefusal::BadChoice, ElemKind::Vertex, live ? k_.vert_id(c.vertex) : ident::kNoId,
                  "a way is chosen for a vertex where no chamfer ends");
      }
      if (!chosen.emplace(c.vertex.i, &c.way).second) {
        return no(ChamferRefusal::BadChoice, ElemKind::Vertex, k_.vert_id(c.vertex), "two ways are chosen for a corner");
      }
    }
    for (PlanCornerRing &r : p_.corners) {
      ChamferCorner in;
      in.vertex = r.id;
      double most = 0, unsure = 0;
      const size_t n = r.faces.size();
      for (size_t i = 0; i < n; i++) {
        const PlanFace &f = p_.faces[r.faces[i]];
        ChamferCorner::Face face;
        face.id = f.id;
        ChamferCorner::Edge edge;
        edge.id = k_.edge_id(r.edges[i]);
        const double3 normal = normal_in(r, i), dir = edge_direction(r, i);
        for (int x = 0; x < 3; x++) {
          face.normal[x] = normal[x];
          edge.direction[x] = dir[x];
        }
        if (r.chamfer[i] >= 0) {
          const PlanChamfer &c = p_.chamfers[r.chamfer[i]];
          const int s = c.face[0] == r.faces[i] ? 1 : 0; /* the side of the face before the edge */
          edge.selected = true;
          edge.distance[0] = c.distance[s];
          edge.distance[1] = c.distance[1 - s];
          most = std::max({most, c.distance[0], c.distance[1]});
        }
        unsure = std::max(unsure, f.unsure);
        in.faces.append(face);
        in.edges.append(edge);
      }
      in.material = material(r.faces, r.turned);
      const double step = step_at<C>(largest_of(at(r.vert)) + most);
      if constexpr (std::is_same_v<C, geom::Lattice>) {
        in.grid = step;
        in.step = merge_ / 16 * step; /* the solver joins points closer than 16 of these */
      }
      else {
        in.step = step;
      }
      in.flat = std::clamp(2 * unsure, 1e-9, 0.01);
      const auto way = chosen.find(r.vert.i);
      r.solution = solve_corner(in, way == chosen.end() ? nullptr : way->second);
      if (!r.solution.ok()) {
        return refuse_corner(r);
      }
    }
    return EditCode::Ok;
  }

  EditCode refuse_corner(const PlanCornerRing &r)
  {
    const CornerSolution &s = r.solution;
    ElemKind kind = ElemKind::Vertex;
    PersistentId id = r.id;
    for (size_t i = 0; i < r.faces.size(); i++) {
      if (s.id == ident::kNoId) {
        break;
      }
      if (p_.faces[r.faces[i]].id == s.id) {
        kind = ElemKind::Face, id = s.id;
      }
      if (k_.edge_id(r.edges[i]) == s.id) {
        kind = ElemKind::Edge, id = s.id;
      }
    }
    ChamferRefusal why = ChamferRefusal::BadCorner;
    const char *text = "the chamfers can't be computed at a corner";
    switch (s.code) {
      case CornerCode::FlatEdge:
        why = ChamferRefusal::FlatEdge;
        text = "an edge lies between two faces in one plane";
        break;
      case CornerCode::FoldedFaces:
        why = ChamferRefusal::FoldedFaces;
        text = "two faces at a corner of the chamfer lie on each other";
        break;
      case CornerCode::EdgesInLine:
        why = ChamferRefusal::EdgesInLine;
        text = "a corner of the chamfer is in the middle of a straight edge";
        break;
      case CornerCode::FacesCross:
        why = ChamferRefusal::FacesCross;
        text = "the faces at a corner of the chamfer cross or touch each other";
        break;
      case CornerCode::NoWay:
        why = ChamferRefusal::NoWay;
        text = "the chamfers can't be joined at a corner";
        break;
      case CornerCode::TooManyPlanes:
        why = ChamferRefusal::TooManyPlanes;
        text = "too many faces and chamfers meet at a corner";
        break;
      default:
        break;
    }
    const EditCode c = no(why, kind, id, text);
    if (!s.message.empty()) {
      out_.message = s.message;
    }
    return c;
  }

  /* How far the end of an edge or of a contact line moves towards the other end. */
  static double moved(const PlanCornerRing &r, uint32_t point, const double3 &dir)
  {
    const double *p = r.way().points[point].at;
    return dot(double3(p[0], p[1], p[2]), dir);
  }

  EditCode check_lengths()
  {
    double scale = std::numeric_limits<double>::infinity();
    PersistentId worst;
    const auto check = [&](PersistentId id, VertRef a, VertRef b, double loss) {
      if (!(loss > 0)) {
        return;
      }
      const double3 p = at(a), q = at(b);
      const double step = step_at<C>(std::max(largest_of(p), largest_of(q)));
      const double keep = (std::is_same_v<C, geom::Lattice> ? 2 : 4) * step; /* what rounding can take */
      const double most = std::max(0.0, length(sub(q, p)) - keep) / loss;
      if (most < scale) {
        scale = most;
        worst = id;
      }
    };
    for (const PlanChamfer &c : p_.chamfers) {
      double loss[2] = {0, 0}; /* of the contact line on each side */
      for (int end = 0; end < 2; end++) {
        const PlanCornerRing &r = p_.corners[corner_at_.at(c.ends[end].i)];
        const size_t i = slot(r, c.edge);
        const auto &line = r.way().chamfers[i];
        const double3 dir = scaled(c.dir, end == 0 ? 1 : -1);
        const int s = c.face[0] == r.faces[i] ? 0 : 1; /* the side of the face after the edge */
        loss[s] += moved(r, line[0], dir);
        loss[1 - s] += moved(r, last_of(line), dir);
      }
      check(c.edge_id, c.ends[0], c.ends[1], std::max(loss[0], loss[1]));
    }
    for (const PlanEdge &e : p_.edges) {
      double loss = 0;
      for (int end = 0; end < 2; end++) {
        const auto it = corner_at_.find(e.ends[end].i);
        if (it != corner_at_.end()) {
          const PlanCornerRing &r = p_.corners[it->second];
          const double3 dir = unit(sub(at(e.ends[1 - end]), at(e.ends[end])));
          loss += moved(r, last_of(r.way().faces[slot(r, e.edge)]), dir);
        }
      }
      check(e.id, e.ends[0], e.ends[1], loss);
    }
    if (scale < 1) {
      out_.scale = scale;
      return no(ChamferRefusal::TooLong, ElemKind::Edge, worst, "an edge isn't long enough for the chamfers at its ends");
    }
    return EditCode::Ok;
  }

  static size_t slot(const PlanCornerRing &r, EdgeRef e)
  {
    return size_t(std::find(r.edges.begin(), r.edges.end(), e) - r.edges.begin());
  }

  /* The new vertices. A coordinate that all points of a line or a face share is computed in one way for all of them, so
   * that they still share it after rounding. */
  EditCode make_verts()
  {
    for (uint32_t ri = 0; ri < p_.corners.size(); ri++) {
      PlanCornerRing &r = p_.corners[ri];
      r.first_vert = uint32_t(p_.verts.size());
      CornerWay &way = r.solution.ways[r.solution.chosen];
      const double3 p = at(r.vert);
      const size_t n = r.faces.size();
      std::vector<geom::Point<C>> places(way.points.size());
      for (uint32_t pi = 0; pi < way.points.size(); pi++) {
        const CornerWay::Point &point = way.points[pi];
        double3 q(p[0] + point.at[0], p[1] + point.at[1], p[2] + point.at[2]);
        const auto on = [&](PersistentId id, CornerPlaneKind kind) {
          return std::find(point.planes.begin(), point.planes.end(), CornerPlane{id, kind}) != point.planes.end();
        };
        bool kept[3] = {false, false, false}; /* an old edge through the point doesn't change this coordinate */
        for (size_t i = 0; i < n; i++) {
          if (r.chamfer[i] < 0 && last_of(way.faces[i]) == pi) {
            const double3 far = at(other_end(r.edges[i], r.vert)), along = sub(far, p);
            const double t = dot(double3(point.at[0], point.at[1], point.at[2]), along) / dot(along, along);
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
          for (int x = 0; x < 3; x++) {
            if (p_.faces[f].level[x] && on(p_.faces[f].id, CornerPlaneKind::Face)) {
              q[x] = p[x];
            }
          }
        }
        if (!round_to<C>(q, places[pi])) {
          return no(ChamferRefusal::Edit, ElemKind::Vertex, r.id, "a new vertex is too far away to compute with exactly",
                    EditCode::BadCoordinate);
        }
      }
      if (!join_points(way, places)) {
        return no(ChamferRefusal::BadCorner, ElemKind::Vertex, r.id,
                  "the chamfers are too small at a corner: after rounding, its points don't have a sensible order");
      }
      for (uint32_t pi = 0; pi < way.points.size(); pi++) {
        const CornerWay::Point &point = way.points[pi];
        NewVert<C> v;
        v.corner = ri;
        v.pos = places[pi];
        ident::Hasher128 h(ident::tag::GeneratorEmit);
        for (const CornerPlane &plane : point.planes) {
          ident::detail::put(h, plane.id);
          h.u32(uint32_t(plane.kind));
        }
        v.id = ident::derive_generator(root_, "vert", r.id.hi, r.id.lo, h.finish());
        p_.verts.push_back(v);
      }
    }
    return EditCode::Ok;
  }

  /* The points of @p list, in the order that is seen from the back of the ring if @p turned. */
  template <typename Fn> static void each_point(const PlanCornerRing &r, const auto &list, bool turned, const Fn &fn)
  {
    for (int i = 0; i < int(list.size()); i++) {
      fn(PlanVert{true, r.first_vert + list[turned ? int(list.size()) - 1 - i : i]});
    }
  }

  EditCode make_outlines()
  {
    for (uint32_t fi = 0; fi < p_.faces.size(); fi++) {
      PlanFace &f = p_.faces[fi];
      k_.for_each_loop(f.face, [&](LoopRef l) {
        const size_t before = f.outline.size();
        k_.for_each_coedge(l, [&](CoedgeRef c) {
          const VertRef v = k_.start_vert(c);
          const auto it = corner_at_.find(v.i);
          if (it == corner_at_.end()) {
            f.outline.push_back({{false, v.i}, c});
            return;
          }
          const PlanCornerRing &r = p_.corners[it->second];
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
        const PlanCornerRing &r = p_.corners[corner_at_.at(c.ends[end].i)];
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
        p_.new_edges.push_back({{first[0][s], first[1][s]}, s == c.follow ? EdgeRef() : c.edge});
      }
    }
    for (PlanEdge &e : p_.edges) {
      for (int end = 0; end < 2; end++) {
        const auto it = corner_at_.find(e.ends[end].i);
        if (it != corner_at_.end()) {
          const PlanCornerRing &r = p_.corners[it->second];
          e.now[end] = {true, r.first_vert + last_of(r.way().faces[slot(r, e.edge)])};
        }
      }
    }
    for (uint32_t ri = 0; ri < p_.corners.size(); ri++) {
      const PlanCornerRing &r = p_.corners[ri];
      const CornerWay &way = r.way();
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
                                between(r, followed(r, e.left), followed(r, e.right))});
      }
    }
    return EditCode::Ok;
  }

  /* The old face that a face at a corner is or follows. */
  uint32_t followed(const PlanCornerRing &r, const CornerPlane &plane) const
  {
    for (const uint32_t f : r.faces) {
      if (plane == CornerPlane{p_.faces[f].id, CornerPlaneKind::Face}) {
        return f;
      }
    }
    if (r.way().end.size() != 0 && plane == r.way().end_plane) {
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

  /* The old edge at a corner between two faces, the one with the smallest id if there are several. */
  EdgeRef between(const PlanCornerRing &r, uint32_t a, uint32_t b) const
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

  EditCode check_ids()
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
      if (ed_.find_id(topo::Grp::Verts, v.id).count != 0) {
        return no(ChamferRefusal::IdTaken, ElemKind::Vertex, p_.corners[v.corner].id, text, EditCode::DuplicateId);
      }
    }
    return EditCode::Ok;
  }
};

} // namespace

EditCode refuse(ChamferResult &out, ChamferRefusal r, EditCode code, ElemKind kind, PersistentId id, const char *text)
{
  out.refusal = r;
  out.issue = OpIssue{code, kind, id, text};
  out.message = text ? text : "";
  return code;
}

template <geom::CoordType C>
EditCode make_plan(topo::Editor<C> &ed, const ChamferInput &input, Plan<C> &plan, ChamferResult &out, double merge)
{
  return Planner<C>(ed, input, plan, out, merge).run();
}

template EditCode make_plan<double>(topo::Editor<double> &, const ChamferInput &, Plan<double> &, ChamferResult &, double);
template EditCode make_plan<float>(topo::Editor<float> &, const ChamferInput &, Plan<float> &, ChamferResult &, double);
template EditCode make_plan<geom::Lattice>(topo::Editor<geom::Lattice> &, const ChamferInput &,
                                           Plan<geom::Lattice> &, ChamferResult &, double);

} // namespace ubertopo::ops::chamfer_detail
