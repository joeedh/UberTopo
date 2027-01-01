#include "ubertopo/ops/chamfer/chamfer_planner.h"
#include "ubertopo/ops/chamfer/corner_log.h"

namespace ubertopo::ops::chamfer_detail {

/** The style that is tried at a corner. Automatic becomes Flat if both convex and concave edges are chamfered. */
static ChamferCornerStyle known_style(const ChamferCorner &c, ChamferCornerStyle wanted)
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

/* Of a face, as seen from the ring's front. */
template <geom::CoordType C> double3 Planner<C>::normal_in(const PlanCornerRing &r, size_t i) const
{
  return scaled(face_of(r.faces[i]).normal, r.turned[i] ? -1 : 1);
}

/* The direction of an edge for the solver, which wants it to lie in the planes of both faces. With coordinates on a
 * lattice, a short edge can be off by more than it takes. */
template <geom::CoordType C>
double3 Planner<C>::edge_direction(const PlanCornerRing &r, const std::vector<double3> &normals, size_t i) const
{
  const double3 p = at(r.vert), d = unit(sub(at(other_end(r.edges[i], r.vert)), p));
  const size_t before = (i + r.faces.size() - 1) % r.faces.size();
  if (int(before) == r.open || int(i) == r.open) {
    const double3 &n = normals[int(i) == r.open ? before : i];
    return unit(sub(d, scaled(n, dot(n, d))));
  }
  const double3 a = normals[before], b = normals[i];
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

/* Whether the two rim edges at a vertex are in one line, as far as rounding lets them. Then @p line is that line's direction, away
 * from the vertex along the edge before the gap. */
template <geom::CoordType C> bool Planner<C>::straight_rim(const PlanCornerRing &r, double3 &line) const
{
  const double3 p = at(r.vert);
  double3 far[2];
  double off = 0;
  for (int s = 0; s < 2; s++) {
    far[s] = at(other_end(r.edges[(size_t(r.open) + s) % r.edges.size()], r.vert));
    off += 2 * step_at<C>(std::max(largest_of(p), largest_of(far[s]))) / length(sub(far[s], p));
  }
  const double3 a = unit(sub(far[0], p)), b = unit(sub(far[1], p));
  line = unit(sub(far[0], far[1]));
  return dot(a, b) < 0 && length(cross(a, b)) <= std::max(off, 1e-9);
}

/* In the middle of a straight edge, all faces of a side get the plane of the largest one, whose normal is the most exact.
 * Rounding has tilted them a little against each other. The line where two such planes meet says nothing about the edge
 * between them, so that edge keeps its own direction in the common plane. */
template <geom::CoordType C>
void Planner<C>::make_straight(const PlanCornerRing &r, std::vector<double3> &normals, std::vector<double3> &directions) const
{
  double3 side[2];
  for (int s = 0; s < 2; s++) {
    const auto &faces = r.straight->faces[s];
    uint32_t largest = faces[0];
    for (const uint32_t i : faces) {
      if (int(i) == r.open) {
        continue;
      }
      if (int(largest) == r.open) {
        largest = i;
      }
      const PlanFace &f = face_of(r.faces[i]), &best = face_of(r.faces[largest]);
      if (f.area > best.area || (f.area == best.area && f.id < best.id)) {
        largest = i;
      }
    }
    side[s] = normals[largest];
    for (const uint32_t i : faces) {
      normals[i] = side[s];
      const double3 d = unit(sub(at(other_end(r.edges[i], r.vert)), at(r.vert)));
      directions[i] = sub(d, scaled(side[s], dot(side[s], d)));
    }
  }
  const double3 line = unit(cross(side[0], side[1]));
  for (const uint32_t i : r.straight->edges) {
    directions[i] = scaled(line, dot(line, directions[i]) < 0 ? -1 : 1);
  }
}

/* The corner as the solver wants it. If no edge there is chamfered, @p distance is used for the size of the rounding step. */
template <geom::CoordType C> ChamferCorner Planner<C>::corner_of(const PlanCornerRing &r, double distance) const
{
  ChamferCorner out;
  out.vertex = r.id;
  double most = 0, unsure = 0;
  std::vector<double3> normals, directions;
  for (size_t i = 0; i < r.faces.size(); i++) {
    normals.push_back(int(i) == r.open ? double3(0, 0, 0) : normal_in(r, i));
  }
  /* If the rim edges are in one line, the direction of the stand-in plane comes from the faces beside them, and rounding must
   * not have a say. So both faces get planes that contain exactly that line. */
  const size_t n = r.faces.size();
  double3 rim;
  const bool straight = r.open >= 0 && straight_rim(r, rim);
  if (straight) {
    const size_t before = (size_t(r.open) + n - 1) % n, after = (size_t(r.open) + 1) % n;
    for (const size_t i : {before, after}) {
      normals[i] = unit(sub(normals[i], scaled(rim, dot(rim, normals[i]))));
    }
    /* The solver can't tell a small bend from two rounded faces in one plane. */
    const double rounding = face_of(r.faces[before]).rounding + face_of(r.faces[after]).rounding;
    const double same = dot(normals[before], normals[after]) < 0 ? -1 : 1;
    if (length(sub(normals[after], scaled(normals[before], same))) <= rounding) {
      normals[after] = scaled(normals[before], same);
    }
  }
  for (size_t i = 0; i < n; i++) {
    directions.push_back(edge_direction(r, normals, i));
  }
  if (straight) {
    directions[r.open] = rim;
    directions[(size_t(r.open) + 1) % n] = scaled(rim, -1);
  }
  if (r.straight) {
    make_straight(r, normals, directions);
  }
  for (size_t i = 0; i < r.faces.size(); i++) {
    ChamferCorner::Face face;
    if (int(i) != r.open) {
      face.id = face_of(r.faces[i]).id;
      unsure = std::max(unsure, face_of(r.faces[i]).unsure);
    }
    ChamferCorner::Edge edge;
    edge.id = k_.edge_id(r.edges[i]);
    for (int x = 0; x < 3; x++) {
      face.normal[x] = normals[i][x];
      edge.direction[x] = directions[i][x];
    }
    if (r.chamfer[i] >= 0) {
      const PlanChamfer &c = p_.chamfers[r.chamfer[i]];
      const int s = c.face[0] == r.faces[i] ? 1 : 0; /* the side of the face before the edge */
      edge.selected = true;
      edge.distance[0] = c.distance[s];
      edge.distance[1] = c.distance[1 - s];
      most = std::max({most, c.distance[0], c.distance[1]});
    }
    out.faces.append(face);
    out.edges.append(edge);
  }
  out.material = material(r.faces, r.turned);
  out.square = r.square;
  out.open = r.open;
  most = most > 0 ? most : distance;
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

/* Whether a name of a way is about this corner: whether it has all faces, edges and vertices in the name. */
template <geom::CoordType C> bool Planner<C>::names_corner(const CornerWayName &name, const PlanCornerRing &r) const
{
  const auto has = [&](const CornerPlane &plane) {
    bool found = plane.kind == CornerPlaneKind::Rim && r.open >= 0 && plane.id == r.id;
    for (size_t i = 0; i < r.faces.size(); i++) {
      found = found || (int(i) != r.open && p_.faces[r.faces[i]].id == plane.id) || k_.edge_id(r.edges[i]) == plane.id;
    }
    return found;
  };
  return std::all_of(name.begin(), name.end(), [&](const CornerPlanePair &x) { return has(x.a) && has(x.b); });
}

/* Which style is wanted at each corner, and which way. */
template <geom::CoordType C> EditCode Planner<C>::read_choices()
{
  for (PlanCornerRing &r : p_.corners) {
    r.style = in_.corner_style;
  }
  std::set<uint32_t> seen;
  for (const ChamferCornerChoice &c : in_.choices) {
    const auto it = corners_at_.find(c.vertex.i);
    if (it == corners_at_.end()) {
      const bool live = c.vertex.i < k_.verts.capacity() && k_.verts.live(c.vertex.i);
      return no(ChamferRefusal::BadChoice, ElemKind::Vertex, live ? k_.vert_id(c.vertex) : ident::kNoId,
                "there is a choice for a vertex where no chamfer ends");
    }
    if (!seen.insert(c.vertex.i).second) {
      return no(ChamferRefusal::BadChoice, ElemKind::Vertex, k_.vert_id(c.vertex), "there are two choices for a corner");
    }
    if (c.way && c.style.value_or(ChamferCornerStyle::Point) != ChamferCornerStyle::Point) {
      return no(ChamferRefusal::BadChoice, ElemKind::Vertex, k_.vert_id(c.vertex),
                "a way can only be chosen for a corner of the style Point");
    }
    const std::span<PlanCornerRing> rings(&p_.corners[it->second.first], it->second.count);
    const auto named = [&](const PlanCornerRing &r) { return names_corner(*c.way, r); };
    const bool any = c.way && std::any_of(rings.begin(), rings.end(), named);
    for (PlanCornerRing &r : rings) {
      r.style = c.style ? *c.style : c.way ? ChamferCornerStyle::Point : r.style;
      if (c.way && (!any || named(r))) {
        chosen_.emplace(uint32_t(&r - p_.corners.data()), &*c.way);
      }
    }
  }
  for (PlanCornerRing &r : p_.corners) {
    r.automatic = r.style == ChamferCornerStyle::Automatic;
    r.style = r.straight ? ChamferCornerStyle::Point : r.automatic && flat_ ? ChamferCornerStyle::Flat : r.style;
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
    if (distances_cross(r)) {
      r.solution.code = CornerCode::EdgesInLine;
      return refuse_corner(r);
    }
    if (StraightEdge line; first_ && !r.straight && in_straight_edge(in, line)) {
      return no(ChamferRefusal::BadCorner, ElemKind::Vertex, r.id, "two faces lie in one plane when close points are one");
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
    if (const EditCode c = solve_point(ri); c != EditCode::Ok) {
      return c;
    }
    r.solution.fell_back = r.solution.fell_back || fell_back;
  }
  return EditCode::Ok;
}

/* A corner where the planes of the chamfers and faces meet each other. */
template <geom::CoordType C> EditCode Planner<C>::solve_point(uint32_t ri)
{
  PlanCornerRing &r = p_.corners[ri];
  const auto way = chosen_.find(ri);
  r.solution = solve_corner(corner_of(r), way != chosen_.end() ? way->second : nullptr);
  if (r.solution.ok()) {
    return EditCode::Ok;
  }
  if (r.solution.code == CornerCode::EdgesInLine) {
    /* The solver has this code for every such vertex without a way. If distances crossed, solve() would have found it. */
    r.solution.code = CornerCode::NoWay;
    r.solution.message.clear();
  }
  return refuse_corner(r);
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
    if (int(i) != r.open && p_.faces[r.faces[i]].id == s.id) {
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
      text = "two parts of a straight edge have distances that cross; give both parts the same distances";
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

template <geom::CoordType C> typename Planner<C>::Shortest Planner<C>::shortest() const
{
  Shortest out;
  const auto check = [&](PersistentId id, EdgeRef edge, const VertRef (&ends)[2], double loss, bool chamfered) {
    if (!(loss > 0)) {
      return;
    }
    const double3 p = at(ends[0]), q = at(ends[1]);
    const double step = step_at<C>(std::max(largest_of(p), largest_of(q)));
    const double keep = (std::is_same_v<C, geom::Lattice> ? 2 : 4) * step; /* what rounding can take */
    const double most = std::max(0.0, length(sub(q, p)) - keep) / loss;
    if (most < out.scale) {
      out = {most, id, edge, {ends[0], ends[1]}, chamfered};
    }
  };
  for (const PlanChamfer &c : p_.chamfers) {
    double loss[2] = {0, 0}; /* of the contact line on each side */
    for (int end = 0; end < 2; end++) {
      const PlanCornerRing &r = *ring_at(c.ends[end], c.edge);
      const size_t i = slot(r, c.edge);
      const auto &line = r.way().chamfers[i];
      const double3 dir = scaled(c.dir, end == 0 ? 1 : -1);
      const int s = c.face[0] == r.faces[i] ? 0 : 1; /* the side of the face after the edge */
      loss[s] += moved(r, line[0], dir);
      loss[1 - s] += moved(r, last_of(line), dir);
    }
    check(c.edge_id, c.edge, c.ends, std::max(loss[0], loss[1]), true);
  }
  for (const PlanEdge &e : p_.edges) {
    double loss = 0;
    for (int end = 0; end < 2; end++) {
      if (const PlanCornerRing *r = ring_at(e.ends[end], e.edge)) {
        const double3 dir = unit(sub(at(e.ends[1 - end]), at(e.ends[end])));
        loss += moved(*r, last_of(r->way().faces[slot(*r, e.edge)]), dir);
      }
    }
    check(e.id, e.edge, e.ends, loss, false);
  }
  return out;
}

/* In the middle of a straight edge, the edge across can end farther along a short part than the part is long, because it goes to
 * an edge that divides a face. This makes it square at the ends of the part. */
template <geom::CoordType C> EditCode Planner<C>::square_ends(const Shortest &s, bool &changed)
{
  changed = false;
  for (int end = 0; end < 2; end++) {
    PlanCornerRing *r = ring_at(s.ends[end], s.edge);
    if (s.chamfered && r && r->straight && !r->square) {
      r->square = changed = true;
      if (const EditCode c = solve_point(uint32_t(r - p_.corners.data())); c != EditCode::Ok) {
        return c;
      }
    }
  }
  return EditCode::Ok;
}

/* Whether all edges are long enough. */
template <geom::CoordType C> EditCode Planner<C>::check_lengths()
{
  double most = 0;
  while (true) {
    const Shortest s = shortest();
    if (s.scale >= 1) {
      return EditCode::Ok;
    }
    most = std::max(most, s.scale);
    bool changed = false;
    if (const EditCode c = square_ends(s, changed); c != EditCode::Ok) {
      return c;
    }
    if (!changed) {
      const auto has_patch = [&](VertRef v) {
        const PlanCornerRing *r = ring_at(v, s.edge);
        return r && r->style != ChamferCornerStyle::Point;
      };
      out_.scale = most;
      return no(ChamferRefusal::TooLong, ElemKind::Edge, s.id,
                has_patch(s.ends[0]) || has_patch(s.ends[1]) ?
                    "an edge isn't long enough for the chamfers at its ends; the corner style Point may fit" :
                    "an edge isn't long enough for the chamfers at its ends");
    }
  }
}

/* A chosen way with an empty name can be meant for any fan at the vertex. If one of them has it, the others have not fallen
 * back. */
template <geom::CoordType C> EditCode Planner<C>::settle_choices()
{
  for (const auto &[v, at] : corners_at_) {
    const std::span<PlanCornerRing> rings(&p_.corners[at.first], at.count);
    const auto found = [&](const PlanCornerRing &r) {
      return chosen_.count(uint32_t(&r - p_.corners.data())) && !r.solution.fell_back;
    };
    if (std::any_of(rings.begin(), rings.end(), found)) {
      for (PlanCornerRing &r : rings) {
        r.solution.fell_back = false;
      }
    }
  }
  return EditCode::Ok;
}

/* The other files call these. */
template ChamferCorner Planner<double>::corner_of(const PlanCornerRing &, double) const;
template ChamferCorner Planner<float>::corner_of(const PlanCornerRing &, double) const;
template ChamferCorner Planner<geom::Lattice>::corner_of(const PlanCornerRing &, double) const;
template EditCode Planner<double>::solve();
template EditCode Planner<float>::solve();
template EditCode Planner<geom::Lattice>::solve();
template EditCode Planner<double>::check_lengths();
template EditCode Planner<float>::check_lengths();
template EditCode Planner<geom::Lattice>::check_lengths();
template typename Planner<double>::Shortest Planner<double>::shortest() const;
template typename Planner<float>::Shortest Planner<float>::shortest() const;
template typename Planner<geom::Lattice>::Shortest Planner<geom::Lattice>::shortest() const;
template EditCode Planner<double>::square_ends(const Shortest &, bool &);
template EditCode Planner<float>::square_ends(const Shortest &, bool &);
template EditCode Planner<geom::Lattice>::square_ends(const Shortest &, bool &);
template EditCode Planner<double>::settle_choices();
template EditCode Planner<float>::settle_choices();
template EditCode Planner<geom::Lattice>::settle_choices();

} // namespace ubertopo::ops::chamfer_detail
