#include <map>

#include "ubertopo/ops/chamfer/chamfer_planner.h"
#include "ubertopo/ops/chamfer/corner_join.h"
#include "ubertopo/ops/chamfer/corner_log.h"
#include "ubertopo/topo/face_geom.h"

namespace ubertopo::ops::chamfer_detail {

namespace {

uint32_t last_of(const litestl::util::Vector<uint32_t> &list)
{
  return list[list.size() - 1];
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

/** The style that is tried at a corner. Automatic becomes Flat if both convex and concave edges are chamfered. */
ChamferCornerStyle known_style(const ChamferCorner &c, ChamferCornerStyle wanted)
{
  const uint32_t n = uint32_t(c.faces.size());
  int selected = 0;
  bool convex = false, concave = false;
  for (uint32_t i = 0; i < n; i++) {
    if (!c.edges[i].selected) {
      continue;
    }
    selected++;
    const auto vec = [](const double (&a)[3]) { return double3(a[0], a[1], a[2]); };
    const double turn = dot(cross(vec(c.faces[(i + n - 1) % n].normal), vec(c.faces[i].normal)), vec(c.edges[i].direction));
    convex = convex || turn > 0;
    concave = concave || turn < 0;
  }
  if (selected < 2) {
    return ChamferCornerStyle::Point;
  }
  return wanted != ChamferCornerStyle::Automatic ? wanted :
         convex && concave                       ? ChamferCornerStyle::Flat :
                                                   ChamferCornerStyle::Point;
}

CornerPatchStyle patch_style(ChamferCornerStyle style)
{
  return style == ChamferCornerStyle::Square ? CornerPatchStyle::Square : CornerPatchStyle::Flat;
}

} // namespace

template <geom::CoordType C> double3 Planner<C>::normal_in(const PlanCornerRing &r, size_t i) const
{
  return scaled(p_.faces[r.faces[i]].normal, r.turned[i] ? -1 : 1);
}

/* The direction of an edge for the solver, which wants it to lie in the planes of both faces. With coordinates on a
 * lattice, a short edge can be off by more than it takes. */
template <geom::CoordType C> double3 Planner<C>::edge_direction(const PlanCornerRing &r, size_t i) const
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

/* The corner as the solver wants it. */
template <geom::CoordType C> ChamferCorner Planner<C>::corner_of(const PlanCornerRing &r) const
{
  ChamferCorner out;
  out.vertex = r.id;
  double most = 0, unsure = 0;
  for (size_t i = 0; i < r.faces.size(); i++) {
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
    out.faces.append(face);
    out.edges.append(edge);
  }
  out.material = material(r.faces, r.turned);
  const double step = step_at<C>(largest_of(at(r.vert)) + most);
  /* The solver joins points closer than 16 of its steps. */
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    out.grid = step;
    out.step = merge_ / 16 * step;
  }
  else {
    out.step = step / 2; /* 8 steps: farther, and joining takes a point visibly out of its planes */
  }
  out.flat = std::clamp(2 * unsure, 1e-9, 0.01);
  return out;
}

/* Which style is wanted at each corner, and which way. */
template <geom::CoordType C> EditCode Planner<C>::read_choices()
{
  for (PlanCornerRing &r : p_.corners) {
    r.style = in_.corner_style;
  }
  for (const ChamferCornerChoice &c : in_.choices) {
    const auto it = corner_at_.find(c.vertex.i);
    if (it == corner_at_.end()) {
      const bool live = c.vertex.i < k_.verts.capacity() && k_.verts.live(c.vertex.i);
      return no(ChamferRefusal::BadChoice, ElemKind::Vertex, live ? k_.vert_id(c.vertex) : ident::kNoId,
                "there is a choice for a vertex where no chamfer ends");
    }
    if (!choices_.emplace(it->second, &c).second) {
      return no(ChamferRefusal::BadChoice, ElemKind::Vertex, k_.vert_id(c.vertex), "there are two choices for a corner");
    }
    if (c.way && c.style.value_or(ChamferCornerStyle::Point) != ChamferCornerStyle::Point) {
      return no(ChamferRefusal::BadChoice, ElemKind::Vertex, k_.vert_id(c.vertex),
                "a way can only be chosen for a corner of the style Point");
    }
    PlanCornerRing &r = p_.corners[it->second];
    r.style = c.style ? *c.style : c.way ? ChamferCornerStyle::Point : r.style;
  }
  for (PlanCornerRing &r : p_.corners) {
    r.automatic = r.style == ChamferCornerStyle::Automatic;
    r.style = r.automatic && flat_ ? ChamferCornerStyle::Flat : r.style;
  }
  return EditCode::Ok;
}

template <geom::CoordType C> EditCode Planner<C>::solve()
{
  if (const EditCode c = read_choices(); c != EditCode::Ok) {
    return c;
  }
  for (uint32_t ri = 0; ri < p_.corners.size(); ri++) {
    PlanCornerRing &r = p_.corners[ri];
    const ChamferCorner in = corner_of(r);
    /* solve_corner() has an answer, but the rules for side A and for the material don't know such corners yet */
    if (StraightEdge line; in_straight_edge(in, line)) {
      r.solution.code = CornerCode::EdgesInLine;
      r.solution.message = "the vertex is in the middle of a straight edge";
      return refuse_corner(r);
    }
    bool fell_back = false;
    if (first_) {
      r.style = first_->corners[ri].style;
      r.why = first_->corners[ri].why;
      fell_back = r.why != CornerMisfit::None;
    }
    else {
      r.style = known_style(in, r.style);
    }
    if (r.style != ChamferCornerStyle::Point) {
      const CornerPatchStyle style = patch_style(r.style);
      CornerStyleSolution s = solve_corner_style(in, style);
      if (s.fits()) {
        r.solution.ways.append(std::move(s.way));
        continue;
      }
      if (!s.ok()) {
        r.solution.code = s.code;
        r.solution.id = s.id;
        r.solution.message = std::move(s.message);
        return refuse_corner(r);
      }
      if (first_) {
        return no(ChamferRefusal::BadCorner, ElemKind::Vertex, r.id, "the style doesn't fit when close points are one");
      }
      log_corner(in, style, s.misfit);
      r.style = ChamferCornerStyle::Point;
      r.why = s.misfit;
      fell_back = true;
    }
    const auto choice = choices_.find(ri);
    const bool way = choice != choices_.end() && choice->second->way;
    r.solution = solve_corner(in, way ? &*choice->second->way : nullptr);
    if (!r.solution.ok()) {
      return refuse_corner(r);
    }
    r.solution.fell_back = r.solution.fell_back || fell_back;
  }
  return EditCode::Ok;
}

template <geom::CoordType C> EditCode Planner<C>::refuse_corner(const PlanCornerRing &r)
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

template <geom::CoordType C> EditCode Planner<C>::check_lengths()
{
  double scale = std::numeric_limits<double>::infinity();
  PersistentId worst;
  bool patch = false; /* at an end of the worst edge */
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
      patch = false;
      for (const VertRef v : {a, b}) {
        const auto it = corner_at_.find(v.i);
        patch = patch || (it != corner_at_.end() && p_.corners[it->second].style != ChamferCornerStyle::Point);
      }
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
    return no(ChamferRefusal::TooLong, ElemKind::Edge, worst,
              patch ? "an edge isn't long enough for the chamfers at its ends; the corner style Point may fit" :
                      "an edge isn't long enough for the chamfers at its ends");
  }
  return EditCode::Ok;
}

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
    if (is_on(way.points[point], p_.faces[r.faces[i]].id, CornerPlaneKind::Face)) {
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

template <geom::CoordType C> EditCode Planner<C>::make_verts()
{
  for (uint32_t ri = 0; ri < p_.corners.size(); ri++) {
    PlanCornerRing &r = p_.corners[ri];
    std::vector<geom::Point<C>> places;
    if (const EditCode c = place_points(r, places); c != EditCode::Ok) {
      return c;
    }
    if (!k_.allows_projectable() && !patch_is_flat(r.way(), places)) {
      /* Rounding has bent a face of the patch, and only a triangle can't be bent. If there are no triangles that fit, the
       * editor refuses the face. */
      CornerStyleSolution s = solve_corner_style(corner_of(r), patch_style(r.style), true);
      if (s.fits()) {
        r.solution.ways[0] = std::move(s.way);
        if (const EditCode c = place_points(r, places); c != EditCode::Ok) {
          return c;
        }
      }
    }
    const CornerWay &way = r.way();
    r.first_vert = uint32_t(p_.verts.size());
    for (uint32_t pi = 0; pi < way.points.size(); pi++) {
      const CornerWay::Point &point = way.points[pi];
      NewVert<C> v;
      v.corner = ri;
      v.pos = places[pi];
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
                              between(r, followed(r, e.left), followed(r, e.right))});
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

/* The old face that a face at a corner is or follows. */
template <geom::CoordType C> uint32_t Planner<C>::followed(const PlanCornerRing &r, const CornerPlane &plane) const
{
  for (const uint32_t f : r.faces) {
    if (plane == CornerPlane{p_.faces[f].id, CornerPlaneKind::Face}) {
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

/* The old edge at a corner between two faces, the one with the smallest id if there are several. */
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
    if (ed_.find_id(topo::Grp::Verts, v.id).count != 0) {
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
EditCode make_plan(topo::Editor<C> &ed, const ChamferInput &input, Plan<C> &plan, ChamferResult &out, bool flat,
                   double merge, const Plan<C> *first)
{
  return Planner<C>(ed, input, plan, out, flat, merge, first).run();
}

template EditCode make_plan<double>(topo::Editor<double> &, const ChamferInput &, Plan<double> &, ChamferResult &, bool,
                                    double, const Plan<double> *);
template EditCode make_plan<float>(topo::Editor<float> &, const ChamferInput &, Plan<float> &, ChamferResult &, bool,
                                   double, const Plan<float> *);
template EditCode make_plan<geom::Lattice>(topo::Editor<geom::Lattice> &, const ChamferInput &, Plan<geom::Lattice> &,
                                           ChamferResult &, bool, double, const Plan<geom::Lattice> *);

} // namespace ubertopo::ops::chamfer_detail
