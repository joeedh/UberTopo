#include "ubertopo/ops/chamfer/corner_ring.h"

#include <algorithm>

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
  return planes[p].name.kind == planes[q].name.kind && dot(a.n, b.n) > 0 &&
         length(cross(a.n, b.n)) <= merge && std::fabs(a.d - b.d) <= merge;
}

Refusal make_ring(const ChamferCorner &c, Ring &ring)
{
  const int k = int(c.faces.size());
  const auto bad = [](std::string message, ident::PersistentId id = ident::kNoId) {
    return Refusal{CornerCode::BadInput, id, std::move(message)};
  };
  if (k < 2 || c.edges.size() != c.faces.size()) {
    return bad("a corner needs at least two faces, and as many edges as faces");
  }
  if (!(c.step >= 0) || !(c.grid >= 0) || !(c.flat >= 0) || !(c.flat < 0.1) || !std::isfinite(c.step) ||
      !std::isfinite(c.grid))
  {
    return bad("the rounding step, the grid or the flat angle is out of range");
  }

  /* the ring starts at the smallest face id */
  int start = 0;
  for (int i = 1; i < k; i++) {
    if (c.faces[i].id < c.faces[start].id) {
      start = i;
    }
  }
  const auto input = [&](int i) { return (start + i) % k; };

  Vector<V3> normal, dir;
  double most = 0;
  bool any = false;
  for (int i = 0; i < k; i++) {
    const ChamferCorner::Face &f = c.faces[input(i)];
    const ChamferCorner::Edge &e = c.edges[input(i)];
    V3 n, d;
    if (!unit(f.normal, n)) {
      return bad("a face has no normal", f.id);
    }
    if (!unit(e.direction, d)) {
      return bad("an edge has no direction", e.id);
    }
    normal.append(n);
    dir.append(d);
    if (e.selected) {
      any = true;
      for (const double x : e.distance) {
        if (!(x > 0) || !std::isfinite(x)) {
          return bad("a distance isn't positive", e.id);
        }
        most = std::max(most, x);
      }
    }
    for (int j = 0; j < i; j++) {
      if (c.faces[input(j)].id == f.id) {
        return {CornerCode::FaceTwice, f.id, "a face is at the vertex twice"};
      }
      if (c.edges[input(j)].id == e.id) {
        return bad("an edge is at the vertex twice", e.id);
      }
    }
  }
  if (!any) {
    return {CornerCode::NothingSelected, ident::kNoId, "no edge is selected"};
  }
  ring.unit = most;
  ring.merge = std::max(1e-9, 16 * c.step / most);
  ring.touch = 1e-11;
  ring.grid = c.grid / most;
  ring.rounding = std::max(ring.merge, ring.grid);
  if (ring.merge > (c.grid > 0 ? kMostMerge : 0.01) || ring.grid > 0.5) {
    return bad("the distances are too small for the coordinates");
  }

  /* which edges lie between faces in one plane */
  Vector<bool> flat;
  int first = -1; /* an edge where a group starts */
  for (int i = 0; i < k; i++) {
    const V3 a = normal[(i + k - 1) % k], b = normal[i];
    const ident::PersistentId id = c.edges[input(i)].id;
    if (std::fabs(dot(a, dir[i])) > kEdgeOff || std::fabs(dot(b, dir[i])) > kEdgeOff) {
      return bad("an edge doesn't lie in the planes of its faces", id);
    }
    flat.append(false);
    /* Points closer than `merge` are one. So if an angle is smaller than that, both faces go through the same points, but
     * the line where their planes meet can be anywhere. */
    const bool same = !c.edges[input(i)].selected && dot(a, b) > 0 && length(cross(a, b)) <= ring.merge;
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

  /* one normal for each group, from the face with the smallest id; faces further on that lie in the same plane, whichever
   * way they face, get it too */
  struct Start {
    int edge; /* the edge that the group starts with */
    V3 n;
  };
  Vector<Start> starts;
  for (int j = 0; j < k; j++) {
    const int i = (first + j) % k;
    if (!flat[i]) {
      ring.groups.append(Group());
      starts.append({i, V3()});
    }
    ring.groups.last().faces.append(i);
  }
  const int m = int(ring.groups.size());
  if (m < 3) {
    return {CornerCode::EdgesInLine, ident::kNoId, "the vertex is in the middle of a straight edge"};
  }
  for (int g = 0; g < m; g++) {
    int best = ring.groups[g].faces[0];
    for (const int i : ring.groups[g].faces) {
      if (c.faces[input(i)].id < c.faces[input(best)].id) {
        best = i;
      }
    }
    V3 n = normal[best];
    for (int h = 0; h < g; h++) {
      const V3 o = starts[h].n;
      if (length(cross(o, n)) <= std::max(c.flat, 1e-9)) {
        n = dot(o, n) > 0 ? o : -1.0 * o;
        break;
      }
    }
    starts[g].n = n;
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
    r.source = g;
    r.name = {c.faces[input(ring.groups[g].faces[0])].id};
    for (const int i : ring.groups[g].faces) {
      r.name = std::min(r.name, CornerPlane{c.faces[input(i)].id});
    }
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
        ring.planes[p].plane = ring.planes[q].plane;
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
        ring.rays.append({(1 / length(u)) * u, V3()});
      }
      group.faces[j] = input(i);
    }
  }
  return {};
}

} // namespace ubertopo::ops::corner_detail
