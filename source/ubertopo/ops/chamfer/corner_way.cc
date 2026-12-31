#include "ubertopo/ops/chamfer/corner_way.h"

namespace ubertopo::ops::corner_detail {

bool pairs_match(const Vector<Half> &halves)
{
  if (halves.size() % 2) {
    return false;
  }
  for (int i = 0; i < int(halves.size()); i += 2) {
    if (halves[i].a != halves[i + 1].b || halves[i].b != halves[i + 1].a) {
      return false;
    }
  }
  return true;
}

CornerPlane plane_of_face(const ChamferCorner &corner, int i)
{
  return i == corner.open ? CornerPlane{corner.vertex, CornerPlaneKind::Rim} : CornerPlane{corner.faces[i].id};
}

bool write_pieces(const ChamferCorner &corner, const Ring &ring, const Points &points, const Vector<Piece> &pieces,
                  CornerWay &way, Vector<int> *numbers)
{
  const int k = int(corner.faces.size());
  way.faces.resize(k);
  way.chamfers.resize(k);
  Vector<int> number;
  number.resize(points.at.size());
  std::fill(number.data(), number.data() + number.size(), -1);
  Vector<CornerPlane> names;
  for (const Piece &p : pieces) {
    CornerPlane name = p.name;
    if (name.kind == CornerPlaneKind::Face) {
      name = plane_of_face(corner, p.source); /* not that of its group */
    }
    names.append(name);
    Vector<uint32_t> &list = name.is_patch()     ? way.patch[name.number].outline
                             : name.is_end()     ? way.end
                             : name.is_chamfer() ? way.chamfers[p.source]
                                                 : way.faces[p.source];
    if (!list.isEmpty()) {
      return false;
    }
    for (const int q : p.chain.pts) {
      if (number[q] < 0) {
        number[q] = int(way.points.size());
        CornerWay::Point at;
        const V3 x = points.at[q];
        at.at[0] = x.x * ring.unit;
        at.at[1] = x.y * ring.unit;
        at.at[2] = x.z * ring.unit;
        way.points.append(at);
      }
      list.append(uint32_t(number[q]));
      way.points[number[q]].planes.append(name);
    }
  }
  for (CornerWay::Point &p : way.points) {
    sort_unique(p.planes);
  }
  if (numbers) {
    *numbers = number;
  }
  const Vector<Half> edges = list_halves([&](const auto &fn) {
    for (int p = 0; p < int(pieces.size()); p++) {
      Chain c = pieces[p].chain;
      for (int &q : c.pts) {
        q = number[q];
      }
      fn(p, c);
    }
  });
  if (!pairs_match(edges)) {
    return false;
  }
  for (int i = 0; i < int(edges.size()); i += 2) {
    const Half &h = edges[i];
    way.new_edges.append({uint32_t(h.a), uint32_t(h.b), names[h.face], names[edges[i + 1].face]});
  }
  for (const Vector<uint32_t> &f : way.faces) {
    if (f.isEmpty()) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::ops::corner_detail
