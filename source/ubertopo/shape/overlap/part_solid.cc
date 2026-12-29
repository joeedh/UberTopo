#include "ubertopo/shape/overlap/part_solid.h"

#include "ubertopo/shape/draw/tessellated_body.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace ubertopo::shape {

using geom::Lattice;
using litestl::math::double3;

void PartSolid::build(const Body &body)
{
  const auto &k = body.k;
  if (topo::attr::find<WireRadius>(k.edges.group())) {
    k.edges.for_each_live([&](uint32_t e) { wires += k.edge_coedge(topo::EdgeRef(e)).is_none() ? 1 : 0; });
  }
  boundary_.k = &k;
  boundary_.closed = true;
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    if (!k.faces.live(f)) {
      continue;
    }
    has_faces = true;
    /* the outside is region 0, and all others are taken as solid */
    const bool front = k.region(topo::FaceRef(f), 0).i != 0, back = k.region(topo::FaceRef(f), 1).i != 0;
    if (front != back) {
      boundary_.sides.append(2 * f + (front ? 0u : 1u));
    }
  }
  if (k.regions_dirty) {
    state = State::Broken;
    return;
  }
  if (boundary_.sides.isEmpty()) {
    return;
  }
  triangles_.build(k);
  boundary_.tess = &triangles_;
  const auto *material = topo::attr::find<FaceMaterialName>(k.faces.group());
  for (const uint32_t side : boundary_.sides) {
    const topo::TessFace<Lattice> face = triangles_.face(side / 2);
    if (face.status == topo::TessFaceStatus::Unbuilt || face.status == topo::TessFaceStatus::NoTess ||
        face.tris.empty())
    {
      state = State::Broken;
      return;
    }
    for (const auto &p : face.pts) {
      const double3 at = topo::to_metres<Lattice>(k, p);
      const double x[3] = {at[0], at[1], at[2]};
      box.add(x);
    }
    for (size_t i = 0; i < face.tris.size(); i++) {
      own.append(material ? (*material)[side / 2] : 0);
    }
  }
  boundary_.status = topo::ShapeStatus::Ok;
  state = State::Closed;
}

void PartSolid::place(const topo::Placement &at, topo::PlacedSolid &out) const
{
  /* the triangles stay in the order of the sides, which is that of `own` */
  topo::place_solid<Lattice>(boundary_, at, out);
}

namespace {

/* Six times the volume of the tetrahedron, with a sign. */
double volume(const double3 &a, const double3 &b, const double3 &c, const double3 &d)
{
  double x[3], y[3], z[3];
  for (int i = 0; i < 3; i++) {
    x[i] = b[i] - a[i];
    y[i] = c[i] - a[i];
    z[i] = d[i] - a[i];
  }
  return x[0] * (y[1] * z[2] - y[2] * z[1]) - x[1] * (y[0] * z[2] - y[2] * z[0]) + x[2] * (y[0] * z[1] - y[1] * z[0]);
}

/* For each corner of @p s: 1 in front of the plane of @p t, -1 behind it, 0 if it is no farther away than the margin. */
struct Sides {
  int of[3];
  Sides(const double3 (&s)[3], const double3 (&t)[3], double margin)
  {
    double u[3], v[3], n[3];
    for (int i = 0; i < 3; i++) {
      u[i] = t[1][i] - t[0][i];
      v[i] = t[2][i] - t[0][i];
    }
    for (int i = 0; i < 3; i++) {
      n[i] = u[(i + 1) % 3] * v[(i + 2) % 3] - u[(i + 2) % 3] * v[(i + 1) % 3];
    }
    const double least = margin * std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (int i = 0; i < 3; i++) {
      const double d = (s[i][0] - t[0][0]) * n[0] + (s[i][1] - t[0][1]) * n[1] + (s[i][2] - t[0][2]) * n[2];
      of[i] = d > least ? 1 : d < -least ? -1 : 0;
    }
  }
  bool both() const
  {
    return std::max({of[0], of[1], of[2]}) > 0 && std::min({of[0], of[1], of[2]}) < 0;
  }
  /* the only corner that isn't in the plane, or -1 */
  int only() const
  {
    const int i = of[0] ? 0 : of[1] ? 1 : 2;
    return of[i] && !of[(i + 1) % 3] && !of[(i + 2) % 3] ? i : -1;
  }
};

/* An edge of @p s goes through @p t. */
bool goes_through(const double3 (&s)[3], const double3 (&t)[3])
{
  for (int i = 0; i < 3; i++) {
    const double3 &p = s[i], &q = s[(i + 1) % 3];
    if ((volume(t[0], t[1], t[2], p) > 0) == (volume(t[0], t[1], t[2], q) > 0)) {
      continue;
    }
    const bool a = volume(p, q, t[0], t[1]) > 0, b = volume(p, q, t[1], t[2]) > 0, c = volume(p, q, t[2], t[0]) > 0;
    if (a == b && b == c) {
      return true;
    }
  }
  return false;
}

bool cross(const double3 (&s)[3], const double3 (&t)[3], double margin)
{
  return Sides(s, t, margin).both() && Sides(t, s, margin).both() && (goes_through(s, t) || goes_through(t, s));
}

/* A triangle that ends at another one's plane, with an edge that lies across the other one. If the triangle behind that
 * edge goes on at the other side of the plane, the two cross the other one together. */
struct EndsAt {
  bool of_a;       /* the triangle that ends is one of a's */
  uint32_t other;  /* the one at which it ends */
  uint32_t edge[2]; /* its corners' numbers, the smaller one first */
  int side;
  int paint[2]; /* the triangle's own, and the other one's */

  bool same_edge(const EndsAt &b) const
  {
    return of_a == b.of_a && other == b.other && edge[0] == b.edge[0] && edge[1] == b.edge[1];
  }
  bool operator<(const EndsAt &b) const
  {
    return std::tie(of_a, other, edge[0], edge[1], side) < std::tie(b.of_a, b.other, b.edge[0], b.edge[1], b.side);
  }
};

bool ends_at(const topo::PlacedSolid::Tri &s, const topo::PlacedSolid::Tri &t, double margin, EndsAt &out)
{
  const Sides sides(s.p, t.p, margin);
  const int top = sides.only();
  if (top < 0) {
    return false;
  }
  /* twice as large, seen from the corner that isn't in the plane: it goes through the plane exactly along the edge */
  double3 twice[3] = {s.p[0], s.p[1], s.p[2]};
  for (int i = 0; i < 3; i++) {
    for (int x = 0; x < 3; x++) {
      twice[i][x] += s.p[i][x] - s.p[top][x];
    }
  }
  if (!cross(twice, t.p, margin)) {
    return false;
  }
  const uint32_t p = s.corner[(top + 1) % 3], q = s.corner[(top + 2) % 3];
  out.edge[0] = std::min(p, q);
  out.edge[1] = std::max(p, q);
  out.side = sides.of[top];
  return true;
}

bool has(const Vector<int, 4> &all, int one)
{
  return std::find(all.begin(), all.end(), one) != all.end();
}

} // namespace

uint64_t find_crossed(const PaintedSolid &a, const PaintedSolid &b, double margin, Vector<int, 4> &of_a,
                      Vector<int, 4> &of_b)
{
  of_a.clear();
  of_b.clear();
  if (a.solid.tris.size() > b.solid.tris.size()) {
    return find_crossed(b, a, margin, of_b, of_a);
  }
  uint64_t looked = 0;
  Vector<EndsAt> ends;
  const auto add = [&](int paint_a, int paint_b) {
    if (!has(of_a, paint_a)) {
      of_a.append(paint_a);
    }
    if (!has(of_b, paint_b)) {
      of_b.append(paint_b);
    }
  };
  const auto order = b.solid.tree.order();
  for (size_t i = 0; i < a.solid.tris.size(); i++) {
    const topo::PlacedSolid::Tri &s = a.solid.tris[int(i)];
    spatial::Box box = s.box();
    for (int x = 0; x < 3; x++) { /* triangles that end at each other count too */
      box.lo[x] -= margin;
      box.hi[x] += margin;
    }
    if (!box.overlaps(b.solid.bounds)) {
      continue;
    }
    const int paint = a.paint[i];
    b.solid.tree.for_each_leaf(box, [&](uint32_t first, uint32_t count) {
      for (uint32_t at = first; at < first + count; at++) {
        looked++;
        const uint32_t j = order[at];
        const int other = b.paint[j];
        const topo::PlacedSolid::Tri &t = b.solid.tris[int(j)];
        if ((has(of_a, paint) && has(of_b, other)) || !box.overlaps(t.box())) {
          continue; /* nothing new, or too far away */
        }
        if (cross(s.p, t.p, margin)) {
          add(paint, other);
          continue;
        }
        EndsAt end;
        if (ends_at(s, t, margin, end)) {
          end.of_a = true;
          end.other = j;
          end.paint[0] = paint;
          end.paint[1] = other;
          ends.append(end);
        }
        else if (ends_at(t, s, margin, end)) {
          end.of_a = false;
          end.other = uint32_t(i);
          end.paint[0] = other;
          end.paint[1] = paint;
          ends.append(end);
        }
      }
    });
    if (of_a.size() == a.paints && of_b.size() == b.paints) {
      break;
    }
  }
  std::sort(ends.begin(), ends.end());
  for (int i = 1; i < int(ends.size()); i++) {
    const EndsAt &one = ends[i - 1], &next = ends[i];
    if (one.same_edge(next) && one.side != next.side) {
      for (const EndsAt *end : {&one, &next}) {
        end->of_a ? add(end->paint[0], end->paint[1]) : add(end->paint[1], end->paint[0]);
      }
    }
  }
  std::sort(of_a.begin(), of_a.end());
  std::sort(of_b.begin(), of_b.end());
  return looked;
}

} // namespace ubertopo::shape
