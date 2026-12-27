#include "ubertopo/shape/join/placed_part.h"

#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/units.h"

#include "litestl/util/set.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using ident::kNoId;
using ident::PersistentId;

/* ---- Boxes ---- */

void GridBox::add(const GridPoint &p)
{
  for (int c = 0; c < 3; c++) {
    lo[c] = std::min(lo[c], p.x[c]);
    hi[c] = std::max(hi[c], p.x[c]);
  }
}
void GridBox::add(const GridBox &b)
{
  for (int c = 0; c < 3; c++) {
    lo[c] = std::min(lo[c], b.lo[c]);
    hi[c] = std::max(hi[c], b.hi[c]);
  }
}
bool GridBox::holds(const GridPoint &p) const
{
  return p.x[0] >= lo[0] && p.x[0] <= hi[0] && p.x[1] >= lo[1] && p.x[1] <= hi[1] && p.x[2] >= lo[2] && p.x[2] <= hi[2];
}
bool GridBox::touches(const GridBox &b) const
{
  return lo[0] <= b.hi[0] && b.lo[0] <= hi[0] && lo[1] <= b.hi[1] && b.lo[1] <= hi[1] && lo[2] <= b.hi[2] &&
         b.lo[2] <= hi[2];
}

/* ---- Sets that are joined ---- */

/* The number of a set is the smallest one in it. */
class JoinedSets {
public:
  explicit JoinedSets(size_t size)
  {
    for (uint32_t i = 0; i < size; i++) {
      up_.append(i);
    }
  }
  uint32_t find(uint32_t i)
  {
    while (up_[i] != i) {
      up_[i] = up_[up_[i]];
      i = up_[i];
    }
    return i;
  }
  void join(uint32_t a, uint32_t b)
  {
    a = find(a);
    b = find(b);
    up_[std::max(a, b)] = std::min(a, b);
  }

private:
  Vector<uint32_t> up_;
};

/* ---- The body itself ---- */

PartFaces::PartFaces(BodyParts from) : parts(std::move(from))
{
  litestl::util::Set<PersistentId> open;
  open.add(kNoId);
  for (const auto &[space, inside] : parts.inside) {
    if (inside == topo::Occupancy::Empty) {
      open.add(space);
    }
  }
  JoinedSets joined(parts.vertices.size());
  uint32_t loop = 0, corner = 0;
  for (const BodyParts::Face &face : parts.faces) {
    first_loop.append(loop);
    first_corner.append(corner);
    const uint32_t first = parts.corners[corner];
    for (const uint32_t end = loop + face.loops; loop < end; loop++) {
      for (const uint32_t last = corner + parts.loop_sizes[loop]; corner < last; corner++) {
        joined.join(first, parts.corners[corner]);
      }
    }
    thin = thin || (open.contains(face.side[0]) && open.contains(face.side[1]));
  }
  first_loop.append(loop);
  first_corner.append(corner);

  Vector<uint32_t> number; /* by the smallest point of a piece */
  number.resize(parts.vertices.size());
  std::fill(number.begin(), number.end(), UINT32_MAX);
  for (uint32_t i = 0; i < parts.faces.size(); i++) {
    const uint32_t root = joined.find(parts.corners[first_corner[i]]);
    if (number[root] == UINT32_MAX) {
      number[root] = uint32_t(point_of.size());
      point_of.append(root);
    }
    piece_of.append(number[root]);
  }
}

/* ---- Placing ---- */

/* As floor(x + 1/2) for the number itself. The sum of doubles would be rounded first. */
static double rounded(double x)
{
  const double low = std::floor(x);
  return x - low >= 0.5 ? low + 1 : low;
}

static void find_boxes(const PartFaces &own, PlacedPart &out)
{
  for (uint32_t i = 0; i < own.parts.faces.size(); i++) {
    GridBox box;
    for (uint32_t c = own.first_corner[i]; c < own.first_corner[i + 1]; c++) {
      box.add(out.at[own.parts.corners[c]]);
    }
    out.boxes.append(box);
    out.box.add(box);
  }
}

bool place_part(const PartFaces &own, const proc::FrameMatrix &m, bool mirrored, PlacedPart &out)
{
  constexpr double kPerMetre = 1 / kStep; /* a power of two */
  constexpr double kMost = double(kMaxSteps);
  out = PlacedPart();
  out.own = &own;
  out.mirrored = mirrored;
  double shift[3];
  for (int r = 0; r < 3; r++) {
    shift[r] = m.m[r][3] * kPerMetre;
    for (int c = 0; c < 3; c++) {
      out.exact = out.exact && (m.m[r][c] == 0 || std::fabs(m.m[r][c]) == 1);
    }
  }
  if (out.exact) {
    for (double &s : shift) {
      s = rounded(s);
    }
  }
  for (const BodyParts::Vertex &v : own.parts.vertices) {
    const auto p = geom::to_double3<geom::Lattice>(v.at);
    GridPoint q;
    for (int r = 0; r < 3; r++) {
      const double turned = m.m[r][0] * p[0] + m.m[r][1] * p[1] + m.m[r][2] * p[2];
      const double x = rounded(turned + shift[r]);
      if (!(std::fabs(x) <= kMost)) {
        return false;
      }
      q.x[r] = int64_t(x);
    }
    out.at.append(q);
  }
  find_boxes(own, out);
  return true;
}

void keep_part(const PartFaces &own, PlacedPart &out)
{
  out = PlacedPart();
  out.own = &own;
  for (const BodyParts::Vertex &v : own.parts.vertices) {
    const auto p = geom::to_double3<geom::Lattice>(v.at);
    out.at.append(GridPoint{{int64_t(p[0]), int64_t(p[1]), int64_t(p[2])}});
  }
  find_boxes(own, out);
}

BodyParts placed_parts(const PlacedPart &part)
{
  const BodyParts &own = part.own->parts;
  BodyParts out;
  out.vertices = own.vertices;
  for (uint32_t i = 0; i < part.at.size(); i++) {
    const int64_t *x = part.at[i].x;
    out.vertices[i].at = geom::Point<geom::Lattice>(geom::Lattice(x[0]), geom::Lattice(x[1]), geom::Lattice(x[2]));
  }
  out.faces = own.faces;
  for (BodyParts::Face &face : out.faces) {
    face.name = 0;
    face.material = 0;
  }
  out.corners = own.corners;
  out.loop_sizes = own.loop_sizes;
  if (part.mirrored) {
    uint32_t *corner = out.corners.data();
    for (const uint32_t size : out.loop_sizes) {
      std::reverse(corner + 1, corner + size); /* the first one stays */
      corner += size;
    }
  }
  out.inside = own.inside;
  out.classes.append(proc::string());
  out.materials.append(proc::string());
  return out;
}

/* ---- Inside ---- */

/* Whether the line up from @p p crosses the face, which is above the point, an odd number of times. The line is moved
 * by the least bit to +x and by far less to +y, so that it meets no edge. Two ways of filling a bent outline are
 * crossed equally often, or the difference is even, as the point isn't between them. */
static bool line_crosses(const PlacedPart &part, uint32_t face, const GridPoint &p)
{
  const PartFaces &own = *part.own;
  bool odd = false;
  uint32_t corner = own.first_corner[face];
  for (uint32_t loop = own.first_loop[face]; loop < own.first_loop[face + 1]; loop++) {
    const uint32_t size = own.parts.loop_sizes[loop];
    for (uint32_t i = 0; i < size; i++) {
      const GridPoint &a = part.at[own.parts.corners[corner + i]];
      const GridPoint &b = part.at[own.parts.corners[corner + (i + 1 < size ? i + 1 : 0)]];
      if ((a.x[1] > p.x[1]) == (b.x[1] > p.x[1])) {
        continue;
      }
      /* below 2^56 */
      const int64_t side = (b.x[0] - a.x[0]) * (p.x[1] - a.x[1]) - (p.x[0] - a.x[0]) * (b.x[1] - a.x[1]);
      odd ^= b.x[1] > a.x[1] ? side > 0 : side < 0;
    }
    corner += size;
  }
  return odd;
}

PersistentId space_at(const PlacedPart &part, const GridPoint &p)
{
  /* a point is in a space if the line up from it crosses the faces around the space an odd number of times */
  Vector<PersistentId, 4> odd;
  const auto cross = [&](const PersistentId &space) {
    if (space == kNoId) {
      return;
    }
    for (int i = 0; i < int(odd.size()); i++) {
      if (odd[i] == space) {
        odd[i] = odd.last();
        odd.pop_back();
        return;
      }
    }
    odd.append(space);
  };
  if (!part.box.holds(p)) {
    return kNoId;
  }
  for (uint32_t i = 0; i < part.boxes.size(); i++) {
    const GridBox &box = part.boxes[i];
    const BodyParts::Face &face = part.own->parts.faces[i];
    if (box.lo[2] > p.x[2] && p.x[0] >= box.lo[0] && p.x[0] <= box.hi[0] && p.x[1] >= box.lo[1] &&
        p.x[1] <= box.hi[1] && !(face.side[0] == face.side[1]) && line_crosses(part, i, p))
    {
      cross(face.side[0]);
      cross(face.side[1]);
    }
  }
  return odd.size() > 0 ? odd[0] : kNoId;
}

/* ---- Groups ---- */

/* The faces of @p part whose boxes touch @p box, by the first x of their boxes. */
static Vector<uint32_t> faces_near(const PlacedPart &part, const GridBox &box)
{
  Vector<uint32_t> out;
  for (uint32_t i = 0; i < part.boxes.size(); i++) {
    if (part.boxes[i].touches(box)) {
      out.append(i);
    }
  }
  std::sort(out.begin(), out.end(), [&](uint32_t a, uint32_t b) {
    return part.boxes[a].lo[0] != part.boxes[b].lo[0] ? part.boxes[a].lo[0] < part.boxes[b].lo[0] : a < b;
  });
  return out;
}

static bool faces_touch(const PlacedPart &a, const PlacedPart &b)
{
  const Vector<uint32_t> in_a = faces_near(a, b.box), in_b = faces_near(b, a.box);
  for (const uint32_t i : in_a) {
    for (const uint32_t j : in_b) {
      if (b.boxes[j].lo[0] > a.boxes[i].hi[0]) {
        break;
      }
      if (a.boxes[i].touches(b.boxes[j])) {
        return true;
      }
    }
  }
  return false;
}

/* Whether a piece of @p a lies in a space of @p b, whose faces it doesn't touch. */
static bool lies_inside(const PlacedPart &a, const PlacedPart &b)
{
  return std::any_of(a.own->point_of.begin(), a.own->point_of.end(),
                     [&](uint32_t point) { return !(space_at(b, a.at[point]) == kNoId); });
}

bool parts_meet(const PlacedPart &a, const PlacedPart &b)
{
  return a.box.touches(b.box) && (faces_touch(a, b) || lies_inside(a, b) || lies_inside(b, a));
}

Vector<int> find_groups(std::span<const PlacedPart> parts)
{
  /* along the axis on which they reach farthest, so that few are at one place of it */
  GridBox all;
  Vector<uint32_t> order;
  for (uint32_t i = 0; i < parts.size(); i++) {
    if (parts[i].boxes.size() > 0) {
      all.add(parts[i].box);
      order.append(i);
    }
  }
  int axis = 0;
  for (int c = 1; c < 3 && order.size() > 0; c++) {
    axis = all.hi[c] - all.lo[c] > all.hi[axis] - all.lo[axis] ? c : axis;
  }
  std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
    const int64_t x = parts[a].box.lo[axis], y = parts[b].box.lo[axis];
    return x != y ? x < y : a < b;
  });
  JoinedSets joined(parts.size());
  Vector<uint32_t> open; /* those that reach as far as the next one */
  for (const uint32_t i : order) {
    uint32_t kept = 0;
    for (uint32_t k = 0; k < open.size(); k++) {
      const uint32_t j = open[k];
      if (parts[j].box.hi[axis] < parts[i].box.lo[axis]) {
        continue;
      }
      open[kept++] = j;
      if (joined.find(i) != joined.find(j) && parts_meet(parts[i], parts[j])) {
        joined.join(i, j);
      }
    }
    open.resize(kept);
    open.append(i);
  }
  Vector<int> out;
  for (uint32_t i = 0; i < parts.size(); i++) {
    out.append(int(joined.find(i)));
  }
  return out;
}

} // namespace ubertopo::shape
