#include "ubertopo/ops/chamfer/corner_ring.h"

#include <algorithm>
#include <optional>

namespace ubertopo::ops::corner_detail {

namespace {

/** How far an edge may be from the planes of its faces, as an angle. */
constexpr double kEdgeOff = 1e-4;

bool unit(const double in[3], V3 &out)
{
  const double most = std::max({std::fabs(in[0]), std::fabs(in[1]), std::fabs(in[2])});
  if (!(most > 0) || !std::isfinite(most)) {
    return false;
  }
  const V3 v{in[0] / most, in[1] / most, in[2] / most};
  out = (1 / length(v)) * v;
  return true;
}

/** The faces and edges of a corner in the order of the ring, before there are planes. */
struct Reading {
  /** The input's index of the ring's first face. */
  int start = 0;
  /** The normals of the faces and the directions of the edges. */
  Vector<V3> normal, dir;
  /** The largest distance, or 0 if no edge is selected. */
  double most = 0;
  /** Points closer than this are one. */
  double merge = 1e-9;
  /** The faces by planes, counted as in the ring, and the edge that each group starts with. */
  Vector<Group> groups;
  Vector<int> edges;

  int input(int i) const
  {
    return (start + i) % int(normal.size());
  }
};

Refusal bad(std::string message, ident::PersistentId id = ident::kNoId)
{
  return Refusal{CornerCode::BadInput, id, std::move(message)};
}

/** The normal of the stand-in plane between the rim edges @p a and @p b. The face before @p a has the normal @p before, and
 * the face after @p b has the normal @p after. Normals that differ by less than @p same are one. */
Refusal rim_normal(V3 a, V3 b, V3 before, V3 after, double flat, double same, V3 &out)
{
  out = cross(a, b);
  const bool straight = length(out) <= 1e-9;
  if (straight) {
    if (dot(a, b) > 0) {
      return bad("the two rim edges lie on each other");
    }
    /* away from both faces; if they point in opposite directions, square to them */
    V3 away = -1.0 * (cross(a, before) + cross(after, b));
    if (length(away) <= 2 * std::max(flat, 1e-9)) {
      away = after;
    }
    out = cross(a, away);
  }
  out = (1 / length(out)) * out;
  /* a face in the same plane has its front on the same side */
  const auto lies_on = [&](V3 n) { return length(cross(out, n)) <= same && dot(out, n) < 0; };
  if (lies_on(before) || lies_on(after)) {
    out = -1.0 * out;
    if (lies_on(before) || lies_on(after)) {
      return {CornerCode::FoldedFaces, ident::kNoId, "the two faces at the ends of a rim lie on each other"};
    }
  }
  return {};
}

/** Checks the input and finds the groups. If no edge is selected, @p distance takes the place of the largest distance.
 * Without it, such a corner is refused, and edges have to be closer to the planes of their faces. */
Refusal read_input(const ChamferCorner &c, std::optional<double> distance, Reading &out)
{
  const int k = int(c.faces.size());
  if (k < 2 || c.edges.size() != c.faces.size()) {
    return bad("a corner needs at least two faces, and as many edges as faces");
  }
  if (!(c.step >= 0) || !(c.grid >= 0) || !(c.flat >= 0) || !(c.flat < 0.1) || !std::isfinite(c.step) ||
      !std::isfinite(c.grid))
  {
    return bad("the rounding step, the grid or the flat angle is out of range");
  }

  if (c.open < -1 || c.open >= k) {
    return bad("the gap at a rim is out of range");
  }

  /* the ring starts at the smallest face id */
  out.start = c.open == 0 ? 1 : 0;
  for (int i = 1; i < k; i++) {
    if (i != c.open && c.faces[i].id < c.faces[out.start].id) {
      out.start = i;
    }
  }
  const auto input = [&](int i) { return (out.start + i) % k; };
  const int gap = c.open < 0 ? -1 : (c.open + k - out.start) % k;

  for (int i = 0; i < k; i++) {
    const ChamferCorner::Face &f = c.faces[input(i)];
    const ChamferCorner::Edge &e = c.edges[input(i)];
    V3 n, d;
    if (i != gap && !unit(f.normal, n)) {
      return bad("a face has no normal", f.id);
    }
    if (!unit(e.direction, d)) {
      return bad("an edge has no direction", e.id);
    }
    out.normal.append(n);
    out.dir.append(d);
    if (e.selected) {
      if (gap >= 0 && (i == gap || i == (gap + 1) % k)) {
        return bad("a selected edge has a face on one side only", e.id);
      }
      for (const double x : e.distance) {
        if (!(x > 0) || !std::isfinite(x)) {
          return bad("a distance isn't positive", e.id);
        }
        out.most = std::max(out.most, x);
      }
    }
    for (int j = 0; j < i; j++) {
      if (i != gap && j != gap && c.faces[input(j)].id == f.id) {
        return {CornerCode::FaceTwice, f.id, "a face is at the vertex twice"};
      }
      if (c.edges[input(j)].id == e.id) {
        return bad("an edge is at the vertex twice", e.id);
      }
    }
  }
  if (out.most == 0 && !distance) {
    return {CornerCode::NothingSelected, ident::kNoId, "no edge is selected"};
  }
  const double size = out.most > 0 ? out.most : *distance;
  if (size > 0) {
    out.merge = std::max(1e-9, 16 * c.step / size);
    if (out.merge > (c.grid > 0 ? kMostMerge : 0.01) || c.grid / size > 0.5) {
      return bad("the distances are too small for the coordinates");
    }
  }

  if (gap >= 0) {
    const int next = (gap + 1) % k;
    const Refusal no = rim_normal(out.dir[gap], out.dir[next], out.normal[(gap + k - 1) % k], out.normal[next], c.flat,
                                  std::max({out.merge, c.flat, 1e-9}), out.normal[gap]);
    if (no.code != CornerCode::Ok) {
      return no;
    }
  }

  /* which edges lie between faces in one plane */
  Vector<bool> flat;
  int first = -1; /* an edge where a group starts */
  for (int i = 0; i < k; i++) {
    const V3 a = out.normal[(i + k - 1) % k], b = out.normal[i];
    const ident::PersistentId id = c.edges[input(i)].id;
    const double off = distance ? std::max(kEdgeOff, c.flat) : kEdgeOff;
    if (std::fabs(dot(a, out.dir[i])) > off || std::fabs(dot(b, out.dir[i])) > off) {
      return bad("an edge doesn't lie in the planes of its faces", id);
    }
    flat.append(false);
    /* Points closer than `merge` are one. So if an angle is smaller than that, both faces go through the same points, but
     * the line where their planes meet can be anywhere. */
    const bool same = !c.edges[input(i)].selected && dot(a, b) > 0 && length(cross(a, b)) <= out.merge;
    if (same || length(cross(a, b)) <= std::max(c.flat, 1e-9)) {
      if (dot(a, b) < 0) {
        return {CornerCode::FoldedFaces, id, "the two faces of an edge lie on each other"};
      }
      if (c.edges[input(i)].selected) {
        return {CornerCode::FlatEdge, id, "a selected edge lies between two faces in one plane"};
      }
      flat[i] = true;
    }
    else if (first < 0) {
      first = i;
    }
  }
  if (first < 0) {
    return {CornerCode::EdgesInLine, ident::kNoId, "all faces at the vertex lie in one plane"};
  }
  for (int j = 0; j < k; j++) {
    const int i = (first + j) % k;
    if (!flat[i]) {
      out.groups.append(Group());
      out.edges.append(i);
    }
    out.groups.last().faces.append(i);
  }
  return {};
}

} // namespace

Plane make_plane(V3 n, double d)
{
  Plane p;
  p.n = n;
  p.d = d;
  /* the axis that is the most square to n */
  const double a = std::fabs(n.x), b = std::fabs(n.y), c = std::fabs(n.z);
  const V3 axis = a <= b && a <= c ? V3{1, 0, 0} : b <= c ? V3{0, 1, 0} : V3{0, 0, 1};
  const V3 x = cross(axis, n);
  p.x = (1 / length(x)) * x;
  p.y = cross(n, p.x);
  return p;
}

bool Ring::same_plane(int p, int q) const
{
  const Plane &a = planes[p].plane, &b = planes[q].plane;
  return planes[p].name.is_chamfer() == planes[q].name.is_chamfer() && dot(a.n, b.n) > 0 &&
         length(cross(a.n, b.n)) <= merge && std::fabs(a.d - b.d) <= merge;
}

Refusal make_ring(const ChamferCorner &c, Ring &ring, bool straight)
{
  Reading r;
  if (const Refusal no = read_input(c, {}, r); no.code != CornerCode::Ok) {
    return no;
  }
  const int m = int(r.groups.size());
  if (m < 2 || (m == 2 && !straight)) {
    return {CornerCode::EdgesInLine, ident::kNoId, "the vertex is in the middle of a straight edge"};
  }
  const Vector<V3> &normal = r.normal, &dir = r.dir;
  const double most = r.most;
  const auto input = [&](int i) { return r.input(i); };
  ring.unit = most;
  ring.merge = r.merge;
  ring.touch = 1e-11;
  ring.grid = c.grid / most;
  ring.rounding = std::max(ring.merge, ring.grid);
  ring.groups = r.groups;
  ring.square = c.square;

  /* one normal for each group, from the face with the smallest id; faces further on that lie in the same plane, whichever
   * way they face, get it too */
  struct Start {
    int edge; /* the edge that the group starts with */
    V3 n;
  };
  Vector<Start> starts;
  for (const int e : r.edges) {
    starts.append({e, V3()});
  }
  /* the gap at a rim is alone in its group, or it has no say there */
  const auto is_rim = [&](int g) { return ring.groups[g].faces.size() == 1 && input(ring.groups[g].faces[0]) == c.open; };
  Vector<int> smallest; /* the face of each group with the smallest id */
  for (const Group &group : ring.groups) {
    int best = group.faces[0];
    for (const int i : group.faces) {
      if (input(best) == c.open || (input(i) != c.open && c.faces[input(i)].id < c.faces[input(best)].id)) {
        best = i;
      }
    }
    smallest.append(best);
  }
  const auto set_normal = [&](int g) {
    V3 n = normal[smallest[g]];
    for (int h = 0; h < (is_rim(g) ? m : g); h++) {
      if (is_rim(h)) {
        continue;
      }
      const V3 o = starts[h].n;
      if (length(cross(o, n)) <= std::max(c.flat, 1e-9)) {
        n = dot(o, n) > 0 ? o : -1.0 * o;
        break;
      }
    }
    starts[g].n = n;
  };
  for (const bool rim : {false, true}) {
    for (int g = 0; g < m; g++) {
      if (is_rim(g) == rim) {
        set_normal(g);
      }
    }
  }
  for (int g = 0; g < m; g++) {
    if (length(cross(starts[(g + m - 1) % m].n, starts[g].n)) <= 1e-9) {
      return {CornerCode::FlatEdge, c.edges[input(starts[g].edge)].id, "an edge is too close to flat"};
    }
  }

  /* the planes, each with the ray that starts it */
  Vector<Ray> before;
  int convex = 0, concave = 0;
  for (int g = 0; g < m; g++) {
    const V3 a = starts[(g + m - 1) % m].n, b = starts[g].n;
    const ChamferCorner::Edge &e = c.edges[input(starts[g].edge)];
    V3 u = cross(a, b);
    u = (1 / length(u)) * u;
    const bool out = dot(u, dir[starts[g].edge]) > 0;
    (out ? concave : convex)++;
    if (!out) {
      u = -1.0 * u;
    }
    if (length(u - dir[starts[g].edge]) > 0.05) {
      return bad("an edge isn't where the planes of its faces meet", e.id);
    }
    if (e.selected) {
      const V3 pa = (e.distance[0] / most) * cross(u, a), pb = (e.distance[1] / most) * cross(b, u);
      V3 n = cross(u, pb - pa);
      n = (1 / length(n)) * n;
      RingPlane r;
      r.plane = make_plane(n, 0.5 * (dot(n, pa) + dot(n, pb)));
      r.source = input(starts[g].edge);
      r.name = {e.id, CornerPlaneKind::Chamfer};
      ring.planes.append(r);
      before.append({u, pa});
      before.append({u, pb});
    }
    else {
      before.append({u, V3()});
    }
    RingPlane r;
    r.plane = make_plane(b, 0);
    r.plane.rim = is_rim(g);
    r.source = g;
    r.name = r.plane.rim ? CornerPlane{c.vertex, CornerPlaneKind::Rim} : CornerPlane{c.faces[input(smallest[g])].id};
    ring.planes.append(r);
  }
  ring.bend = concave == 0 ? 1 : convex == 0 ? -1 : 0;
  const int n = ring.size();
  for (int p = 0; p < n; p++) {
    ring.rays.append(before[ring.next(p)]);
  }
  /* chamfers in one plane get exactly the same one */
  for (int p = 0; p < n; p++) {
    for (int q = 0; q < p; q++) {
      if (ring.same_plane(p, q)) {
        const bool rim = ring.planes[p].plane.rim;
        ring.planes[p].plane = ring.planes[q].plane;
        ring.planes[p].plane.rim = rim;
        break;
      }
    }
  }
  /* the edges inside groups; from here on the groups hold the input's indices */
  for (int g = 0; g < m; g++) {
    Group &group = ring.groups[g];
    for (int j = 0; j < int(group.faces.size()); j++) {
      const int i = group.faces[j];
      if (j > 0) {
        V3 u = dir[i] - dot(dir[i], starts[g].n) * starts[g].n;
        group.inner.append(int(ring.rays.size()));
        group.inner_ids.append(c.edges[input(i)].id);
        ring.rays.append({(1 / length(u)) * u, V3()});
      }
      group.faces[j] = input(i);
    }
  }
  return {};
}

} // namespace ubertopo::ops::corner_detail

namespace ubertopo::ops {

bool in_straight_edge(const ChamferCorner &c, StraightEdge &out, double distance)
{
  using namespace corner_detail;
  Reading r;
  if (read_input(c, distance, r).code != CornerCode::Ok || r.groups.size() != 2) {
    return false;
  }
  /* the ring's face 0 has the smallest id */
  for (const Group &g : r.groups) {
    if (g.faces.size() == 1 && r.input(g.faces[0]) == c.open) {
      return false;
    }
  }
  const Vector<int> &one = r.groups[0].faces;
  const int from = std::find(one.begin(), one.end(), 0) != one.end() ? 0 : 1;
  for (const int s : {0, 1}) {
    const int g = (from + s) % 2;
    out.edges[s] = uint32_t(r.input(r.edges[g]));
    out.faces[s].clear();
    for (const int i : r.groups[g].faces) {
      out.faces[s].append(uint32_t(r.input(i)));
    }
  }
  return true;
}

} // namespace ubertopo::ops
