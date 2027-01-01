#include "ubertopo/ops/chamfer/chamfer_planner.h"

namespace ubertopo::ops::chamfer_detail {

/** Edges that go on in a straight line, one after the other, between the same two sides. It can be a single edge. Both sides
 * can be divided into several faces in one plane. The edges that aren't chamfered belong to it too, so that side A and the
 * material of a chamfer don't depend on which other edges are chamfered. */
template <geom::CoordType C> struct Planner<C>::Line {
  struct Part {
    EdgeRef edge;
    /** Beside the edge on each side, as indices for face_of(). A rim edge has NONE on one side. */
    uint32_t face[2] = {NONE, NONE};

    bool is_rim() const
    {
      return face[0] == NONE || face[1] == NONE;
    }
  };
  std::vector<Part> parts;
  /** All faces on each side that have an edge or a vertex in the line, sorted by id. */
  std::map<PersistentId, uint32_t> side[2];

  void add(const Planner &planner, int s, uint32_t face)
  {
    if (face != NONE) {
      side[s].emplace(planner.face_of(face).id, face);
    }
  }
};

/* Side A of an edge that is alone: see ChamferEdge::side_a. */
template <geom::CoordType C> FaceRef Planner<C>::usual_side_a(EdgeRef e) const
{
  std::vector<CoedgeRef> cs;
  k_.for_each_radial(e, [&](CoedgeRef x) { cs.push_back(x); });
  if (k_.face_id(k_.face_of(cs[1])) < k_.face_id(k_.face_of(cs[0]))) {
    std::swap(cs[0], cs[1]);
  }
  const auto vs = k_.edge_verts(e);
  const VertRef start = k_.vert_id(vs[1]) < k_.vert_id(vs[0]) ? vs[1] : vs[0];
  /* seen from the front of cs[0]'s face, that face is on the left of its coedge */
  const bool first = k_.start_vert(cs[0]) == start;
  const uint32_t faces[2] = {face_index(k_.face_of(cs[0])), face_index(k_.face_of(cs[1]))};
  const bool in_front = material(faces, {false, k_.sense(cs[0]) == k_.sense(cs[1])}) == CornerMaterial::InFront;
  return k_.face_of(cs[first == in_front ? 1 : 0]);
}

/* The index of any face for face_of(), or NONE if a line can't pass a vertex of this face. */
template <geom::CoordType C> uint32_t Planner<C>::other_face(FaceRef f)
{
  if (const auto it = face_at_.find(f.i); it != face_at_.end()) {
    return it->second;
  }
  const auto [it, is_new] = other_at_.emplace(f.i, NONE);
  if (is_new) {
    PlanFace pf;
    pf.face = f;
    pf.id = k_.face_id(f);
    double off = 0;
    if (read_face(pf, off) == ChamferRefusal::None) {
      it->second = uint32_t(p_.faces.size() + others_.size());
      others_.push_back(std::move(pf));
    }
  }
  return it->second;
}

/* Reads the ring of a vertex where no chamfer ends. @p any is one of its edges. False if there can't be a corner of chamfers
 * either, or if there are several fans: a line goes on there only if a chamfer ends in its fan. That way, chamfers that don't
 * touch such a vertex don't depend on what lies behind it. */
template <geom::CoordType C> bool Planner<C>::read_other_ring(PlanCornerRing &r, EdgeRef any)
{
  size_t edges = 0;
  k_.for_each_edge_at(r.vert, [&](EdgeRef) { edges++; });
  const std::vector<EdgeRef> fan = fan_of(r.vert, any);
  bool good = fan.size() == edges;
  for (const EdgeRef e : fan) {
    int n = 0;
    k_.for_each_radial(e, [&](CoedgeRef c) {
      n++;
      good = good && other_face(k_.face_of(c)) != NONE;
    });
    good = good && (n == 1 || n == 2) && k_.edges.template get<".e.curve">()[e.i].none();
  }
  if (good) {
    read_ring(r, any);
  }
  return good;
}

/* Goes on from the line's first edge through its end @p v, as far as it is straight. */
template <geom::CoordType C>
void Planner<C>::follow_line(Line &line, VertRef v, double distance, std::set<uint32_t> &passed)
{
  typename Line::Part at = line.parts[0];
  while (true) {
    PlanCornerRing r;
    r.vert = v;
    if (const PlanCornerRing *known = ring_at(v, at.edge)) {
      r = *known;
    }
    else if (!read_other_ring(r, at.edge)) {
      return;
    }
    StraightEdge s;
    if (!in_straight_edge(corner_of(r, distance), s, distance)) {
      return;
    }
    const int own = r.edges[s.edges[0]] == at.edge ? 0 : 1; /* side `own` starts at this edge, and the other one ends there */
    if (!(r.edges[s.edges[own]] == at.edge)) {
      return; /* here, the edge lies between two faces that count as one plane */
    }
    const EdgeRef next = r.edges[s.edges[1 - own]];
    if (!passed.insert(next.i).second) {
      return;
    }
    const auto face = [&](int side, size_t i) { return r.faces[s.faces[side][i]]; };
    const int first = face(own, 0) == at.face[0] ? 0 : 1; /* the line's side that is the vertex's side `own` */
    for (size_t i = 0; i < s.faces[own].size(); i++) {
      line.add(*this, first, face(own, i));
    }
    for (size_t i = 0; i < s.faces[1 - own].size(); i++) {
      line.add(*this, 1 - first, face(1 - own, i));
    }
    at.edge = next;
    at.face[first] = face(own, s.faces[own].size() - 1);
    at.face[1 - first] = face(1 - own, 0);
    line.parts.push_back(at);
    v = other_end(next, v);
  }
}

/* Distances on one side of a line that differ by no more than rounding become the same: the largest one of them. Otherwise two
 * chamfers that are meant to be equal could cross. */
template <geom::CoordType C> void Planner<C>::join_distances(std::vector<double *> &distances, double close)
{
  std::sort(distances.begin(), distances.end(), [](const double *a, const double *b) { return *a > *b; });
  double largest = 0;
  for (double *d : distances) {
    largest = largest - *d <= close && largest > 0 ? largest : *d;
    *d = largest;
  }
}

/* Side A and the areas of both sides, for all chamfers in a line. */
template <geom::CoordType C> void Planner<C>::use_line(const Line &line)
{
  struct Selected {
    PlanChamfer *chamfer;
    const typename Line::Part *part;
  };
  std::map<PersistentId, Selected> selected;
  const typename Line::Part *smallest = &line.parts[0];
  for (const typename Line::Part &part : line.parts) {
    if (!part.is_rim() && k_.edge_id(part.edge) < k_.edge_id(smallest->edge)) {
      smallest = &part;
    }
    if (const auto it = chamfer_at_.find(part.edge.i); it != chamfer_at_.end()) {
      selected.emplace(k_.edge_id(part.edge), Selected{&p_.chamfers[it->second], &part});
    }
  }
  const auto side_of = [&](const typename Line::Part &part, FaceRef f) { return face_of(part.face[0]).face == f ? 0 : 1; };
  int side_a = side_of(*smallest, usual_side_a(smallest->edge));
  for (const auto &[id, x] : selected) {
    if (const FaceRef f = in_.edges[x.chamfer->input].side_a) {
      side_a = side_of(*x.part, f);
      break;
    }
  }
  double area[2] = {0, 0};
  for (int s = 0; s < 2; s++) {
    for (const auto &[id, f] : line.side[s]) {
      area[s] += face_of(f).area;
    }
  }
  std::vector<double *> distances[2];
  double most = 0, size = 0;
  for (const auto &[id, x] : selected) {
    const FaceRef given = in_.edges[x.chamfer->input].side_a;
    const int a = given ? side_of(*x.part, given) : side_a;
    for (int s = 0; s < 2; s++) {
      const int from = s == 0 ? a : 1 - a;
      x.chamfer->face[s] = x.part->face[from];
      x.chamfer->side_area[s] = area[from];
      x.chamfer->side_id[s] = line.side[from].begin()->first;
      distances[from].push_back(&x.chamfer->distance[s]);
      most = std::max(most, x.chamfer->distance[s]);
      size = std::max(size, largest_of(at(x.chamfer->ends[s])));
    }
  }
  const double step = step_at<C>(size + most);
  for (std::vector<double *> &side : distances) {
    join_distances(side, std::is_same_v<C, geom::Lattice> ? step : std::max(4 * step, 1e-9 * most));
  }
}

template <geom::CoordType C> EditCode Planner<C>::read_lines()
{
  if (first_) {
    /* Joining more points can only change which faces count as one plane. The rules for lines keep to the first plan. */
    for (size_t i = 0; i < p_.chamfers.size(); i++) {
      PlanChamfer &c = p_.chamfers[i];
      const PlanChamfer &was = first_->chamfers[i];
      std::copy(was.face, was.face + 2, c.face);
      std::copy(was.side_area, was.side_area + 2, c.side_area);
      std::copy(was.side_id, was.side_id + 2, c.side_id);
      std::copy(was.distance, was.distance + 2, c.distance);
    }
    for (size_t i = 0; i < p_.corners.size(); i++) {
      p_.corners[i].straight = first_->corners[i].straight;
      p_.corners[i].square = first_->corners[i].square;
    }
    return EditCode::Ok;
  }
  for (PlanCornerRing &r : p_.corners) {
    StraightEdge s;
    if (in_straight_edge(corner_of(r), s)) {
      r.straight = std::move(s);
    }
  }
  /* What counts as one plane depends a little on the distances. So a line starts from its chamfer with the largest one, and
   * finds the same edges whatever the order of the input is. */
  const auto largest = [](const PlanChamfer &c) { return std::max(c.distance[0], c.distance[1]); };
  std::vector<const PlanChamfer *> order;
  for (const PlanChamfer &c : p_.chamfers) {
    order.push_back(&c);
  }
  std::stable_sort(order.begin(), order.end(),
                   [&](const PlanChamfer *a, const PlanChamfer *b) { return largest(*a) > largest(*b); });
  std::set<uint32_t> passed;
  for (const PlanChamfer *c : order) {
    if (!passed.insert(c->edge.i).second) {
      continue;
    }
    Line line;
    typename Line::Part part;
    part.edge = c->edge;
    int s = 0;
    k_.for_each_radial(c->edge, [&](CoedgeRef x) {
      part.face[s] = face_at_.at(k_.face_of(x).i);
      line.add(*this, s, part.face[s]);
      s++;
    });
    line.parts.push_back(part);
    for (const VertRef v : c->ends) {
      follow_line(line, v, largest(*c), passed);
    }
    use_line(line);
  }
  return EditCode::Ok;
}

/* In the middle of a straight edge: whether each part's chamfer is wider than the other one's on one of the two sides. The
 * ends of the two chamfers then can't be closed with one face. */
template <geom::CoordType C> bool Planner<C>::distances_cross(const PlanCornerRing &r) const
{
  if (!r.straight) {
    return false;
  }
  const ChamferCorner in = corner_of(r);
  const ChamferCorner::Edge &a = in.edges[r.straight->edges[0]], &b = in.edges[r.straight->edges[1]];
  return a.selected && b.selected && (a.distance[1] - b.distance[0]) * (a.distance[0] - b.distance[1]) < 0;
}

template EditCode Planner<double>::read_lines();
template EditCode Planner<float>::read_lines();
template EditCode Planner<geom::Lattice>::read_lines();
template bool Planner<double>::distances_cross(const PlanCornerRing &) const;
template bool Planner<float>::distances_cross(const PlanCornerRing &) const;
template bool Planner<geom::Lattice>::distances_cross(const PlanCornerRing &) const;

} // namespace ubertopo::ops::chamfer_detail
