/* The connected surfaces of a mesh. */

#include "ubertopo/implicit/mesh/pieces.h"

#include <algorithm>

#include "ubertopo/geom/segment_tri.h"
#include "ubertopo/topo/face_volume.h"

namespace ubertopo::implicit {

using geom::Lattice;
using topo::NONE;
using util::Vector;
using Box = topo::TriangleTree::Box;

namespace {

/** Numbers the pieces of @p mesh, and sets the size of the list. */
template <typename Mesh> void number_pieces(const Mesh &mesh, Pieces &out)
{
  /* Vertices with a common triangle are joined. Each points to one with a smaller number, or to itself. */
  Vector<uint32_t> joined;
  joined.resize(mesh.vertices.size());
  for (uint32_t v = 0; v < uint32_t(joined.size()); v++) {
    joined[v] = v;
  }
  const auto first_of = [&](uint32_t v) {
    while (joined[v] != v) {
      joined[v] = joined[joined[v]];
      v = joined[v];
    }
    return v;
  };
  const uint32_t triangles = uint32_t(mesh.triangle_count());
  for (uint32_t t = 0; t < triangles; t++) {
    for (int i = 1; i < 3; i++) {
      const uint32_t a = first_of(mesh.corners[3 * t]), b = first_of(mesh.corners[3 * t + i]);
      joined[std::max(a, b)] = std::min(a, b);
    }
  }
  Vector<uint32_t> number;
  number.resize(joined.size());
  std::fill(number.begin(), number.end(), NONE);
  out.list.clear();
  out.of_triangle.resize(triangles);
  for (uint32_t t = 0; t < triangles; t++) {
    uint32_t &n = number[first_of(mesh.corners[3 * t])];
    if (n == NONE) {
      n = uint32_t(out.list.size());
      out.list.append(Piece());
    }
    out.of_triangle[t] = n;
  }
}

using Volume = topo::SignedVolume<Lattice>;

/** The exact volume of each piece, times 6. */
Vector<Volume> volumes(const TriangleMesh &mesh, const Pieces &pieces, const Vector<uint8_t> *gone)
{
  Vector<Volume> out;
  out.resize(pieces.list.size());
  for (size_t t = 0; t < mesh.triangle_count(); t++) {
    if (!gone || !(*gone)[t]) {
      const uint32_t *c = &mesh.corners[3 * t];
      out[pieces.of_triangle[t]].add(mesh.vertices[c[0]], mesh.vertices[c[1]], mesh.vertices[c[2]]);
    }
  }
  return out;
}

void add_to(Box &box, const GridPoint &p)
{
  for (int k = 0; k < 3; k++) {
    box.lo[k] = std::min(box.lo[k], double(p[k].raw));
    box.hi[k] = std::max(box.hi[k], double(p[k].raw));
  }
}

constexpr Box kNothing = {{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};

/** For each piece the pieces around it, in any order. */
Vector<Vector<uint32_t>> find_containers(const TriangleMesh &mesh, const Pieces &pieces, const Vector<uint8_t> &gone)
{
  Vector<Vector<uint32_t>> out;
  out.resize(pieces.list.size());

  topo::TriangleTree tree;
  tree.reserve(mesh.triangle_count());
  Vector<uint32_t> some_vertex; /* of each piece */
  some_vertex.resize(pieces.list.size());
  std::fill(some_vertex.begin(), some_vertex.end(), NONE);
  Box all = kNothing;
  uint32_t left = 0;
  for (uint32_t t = 0; t < uint32_t(mesh.triangle_count()); t++) {
    if (gone[t]) {
      continue;
    }
    const uint32_t piece = pieces.of_triangle[t];
    if (some_vertex[piece] == NONE) {
      some_vertex[piece] = mesh.corners[3 * t];
      left++;
    }
    for (int i = 0; i < 3; i++) {
      add_to(all, mesh.vertices[mesh.corners[3 * t + i]]);
    }
  }
  if (left < 2) {
    return out;
  }
  for (uint32_t t = 0; t < uint32_t(mesh.triangle_count()); t++) {
    if (!gone[t]) {
      tree.add(GridTriangle(mesh, t).box, pieces.of_triangle[t], t);
    }
  }
  tree.build();

  GridPoint lo, hi;
  for (int k = 0; k < 3; k++) {
    lo[k] = Lattice(int64_t(all.lo[k]));
    hi[k] = Lattice(int64_t(all.hi[k]));
  }
  Vector<int32_t> winding; /* of each piece around the vertex */
  winding.resize(pieces.list.size());
  std::fill(winding.begin(), winding.end(), 0);
  Vector<uint32_t> met;
  for (uint32_t piece = 0; piece < uint32_t(pieces.list.size()); piece++) {
    if (some_vertex[piece] == NONE) {
      continue;
    }
    /* Along a segment to the outside, the crossings with each piece add up to 0 unless the vertex is in it. Pieces don't
     * touch, so the vertex is never on another one, and the end is always in range. */
    const GridPoint from = mesh.vertices[some_vertex[piece]];
    GridPoint to;
    geom::exit_point<Lattice>(from, lo, hi, to);
    Box box = kNothing;
    add_to(box, from);
    add_to(box, to);
    met.clear();
    tree.query(box, piece, [&](uint32_t other, uint32_t t) {
      const uint32_t *c = &mesh.corners[3 * t];
      const geom::SegTri crossing = geom::segment_tri<Lattice>(from, to, mesh.vertices[c[0]], mesh.vertices[c[1]],
                                                               mesh.vertices[c[2]]);
      if (crossing.kind == geom::SegTriKind::Cross) {
        winding[other] += crossing.sign;
        met.append(other);
      }
    });
    for (const uint32_t other : met) {
      if (winding[other] != 0) {
        out[piece].append(other);
        winding[other] = 0; /* it can be in the list several times */
      }
    }
  }
  return out;
}

/** The boxes of the pieces that are left. */
Vector<Box> boxes(const TriangleMesh &mesh, const Pieces &pieces, const Vector<uint8_t> &gone)
{
  Vector<Box> out;
  for (size_t i = 0; i < size_t(pieces.list.size()); i++) {
    out.append(kNothing);
  }
  for (size_t t = 0; t < mesh.triangle_count(); t++) {
    for (int i = 0; i < 3 && !gone[t]; i++) {
      add_to(out[pieces.of_triangle[t]], mesh.vertices[mesh.corners[3 * t + i]]);
    }
  }
  return out;
}

void drop(const Pieces &pieces, const Vector<uint8_t> &dropped, Vector<uint8_t> &gone)
{
  for (size_t t = 0; t < size_t(gone.size()); t++) {
    gone[t] |= dropped[pieces.of_triangle[t]];
  }
}

} // namespace

void find_pieces(const ContourMesh &mesh, Pieces &out)
{
  number_pieces(mesh, out);
  /* Volumes from a vertex of the piece. From the grid's corner, a small piece far away would get lost in rounding. */
  Vector<uint32_t> base;
  Vector<double> volume;
  base.resize(out.list.size());
  volume.resize(out.list.size());
  std::fill(base.begin(), base.end(), NONE);
  std::fill(volume.begin(), volume.end(), 0.0);
  for (size_t t = 0; t < mesh.triangle_count(); t++) {
    const uint32_t piece = out.of_triangle[t], *c = &mesh.corners[3 * t];
    if (base[piece] == NONE) {
      base[piece] = c[0];
    }
    double p[3][3];
    for (int i = 0; i < 3; i++) {
      for (int k = 0; k < 3; k++) {
        p[i][k] = mesh.vertices[c[i]].at[k] - mesh.vertices[base[piece]].at[k];
      }
    }
    volume[piece] += p[0][0] * (p[1][1] * p[2][2] - p[1][2] * p[2][1]) + p[0][1] * (p[1][2] * p[2][0] - p[1][0] * p[2][2]) +
                     p[0][2] * (p[1][0] * p[2][1] - p[1][1] * p[2][0]);
  }
  for (size_t i = 0; i < size_t(out.list.size()); i++) {
    out.list[i].solid = volume[i] >= 0;
  }
}

void find_pieces(const TriangleMesh &mesh, Pieces &out)
{
  number_pieces(mesh, out);
  const Vector<Volume> volume = volumes(mesh, out, nullptr);
  for (size_t i = 0; i < size_t(out.list.size()); i++) {
    out.list[i].solid = volume[i].sign() >= 0;
  }
}

void WidestDropped::add(const Box &box)
{
  double most = 0;
  for (int k = 0; k < 3; k++) {
    most = std::max(most, box.hi[k] - box.lo[k]);
  }
  if (most > width) {
    width = most;
    std::copy_n(box.lo, 3, lo);
    std::copy_n(box.hi, 3, hi);
  }
}

uint32_t drop_flat_and_inverted(const TriangleMesh &mesh, const Pieces &pieces, Vector<uint8_t> &gone,
                                WidestDropped &widest)
{
  const Vector<Volume> volume = volumes(mesh, pieces, &gone);
  Vector<uint8_t> has_triangles, dropped;
  has_triangles.resize(pieces.list.size());
  dropped.resize(pieces.list.size());
  std::fill(has_triangles.begin(), has_triangles.end(), uint8_t(0));
  for (size_t t = 0; t < size_t(gone.size()); t++) {
    has_triangles[pieces.of_triangle[t]] |= !gone[t];
  }
  uint32_t count = 0;
  for (size_t i = 0; i < size_t(pieces.list.size()); i++) {
    dropped[i] = volume[i].sign() != (pieces.list[i].solid ? 1 : -1);
    count += dropped[i] && has_triangles[i];
  }
  if (count) {
    const Vector<Box> box = boxes(mesh, pieces, gone);
    for (size_t i = 0; i < size_t(box.size()); i++) {
      if (dropped[i] && has_triangles[i]) {
        widest.add(box[i]);
      }
    }
  }
  drop(pieces, dropped, gone);
  return count;
}

bool nest_pieces(const TriangleMesh &mesh, double cell, Pieces &pieces, Vector<uint8_t> &gone, uint32_t &dropped,
                 WidestDropped &widest, NestingFault &fault)
{
  const uint32_t count = uint32_t(pieces.list.size());
  const Vector<Vector<uint32_t>> containers = find_containers(mesh, pieces, gone);
  const Vector<Box> box = boxes(mesh, pieces, gone);
  Vector<uint8_t> is_dropped;
  is_dropped.resize(count);
  std::fill(is_dropped.begin(), is_dropped.end(), uint8_t(0));

  /* From outside to inside, so that what is around a piece is settled before it. */
  Vector<uint32_t> order;
  for (uint32_t i = 0; i < count; i++) {
    if (box[i].lo[0] <= box[i].hi[0]) {
      order.append(i);
    }
  }
  std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
    const int depth_a = int(containers[a].size()), depth_b = int(containers[b].size());
    return depth_a != depth_b ? depth_a < depth_b : a < b;
  });
  dropped = 0;
  for (const uint32_t i : order) {
    /* All pieces around it lie in each other. The innermost has the most around itself. */
    int32_t inside = -1;
    for (const uint32_t c : containers[i]) {
      if (!is_dropped[c] && (inside < 0 || containers[c].size() > containers[inside].size())) {
        inside = int32_t(c);
      }
    }
    pieces.list[i].inside = inside;
    const bool solid = pieces.list[i].solid;
    if (inside < 0 ? solid : pieces.list[inside].solid != solid) {
      continue;
    }
    bool small = true; /* before the rounding, which can widen it by almost a step */
    for (int k = 0; k < 3; k++) {
      small = small && box[i].hi[k] - box[i].lo[k] < cell + 1;
      fault.at[k] = (box[i].lo[k] + box[i].hi[k]) / 2;
    }
    if (!small) {
      fault.kind = solid        ? NestingFault::Kind::SolidInSolid :
                   inside < 0   ? NestingFault::Kind::HollowInNothing :
                                  NestingFault::Kind::HollowInHollow;
      fault.piece = i;
      return false;
    }
    is_dropped[i] = 1;
    widest.add(box[i]);
    dropped++;
  }
  drop(pieces, is_dropped, gone);
  return true;
}

void remove_gone(const Vector<uint8_t> &gone, TriangleMesh &mesh, Pieces &pieces)
{
  const size_t triangles = mesh.triangle_count();
  Vector<uint32_t> vertex, piece; /* the new numbers */
  vertex.resize(mesh.vertices.size());
  piece.resize(pieces.list.size());
  std::fill(vertex.begin(), vertex.end(), NONE);
  std::fill(piece.begin(), piece.end(), NONE);
  uint32_t left = 0;
  for (size_t t = 0; t < triangles; t++) {
    if (gone[t]) {
      continue;
    }
    for (int i = 0; i < 3; i++) {
      const uint32_t v = mesh.corners[3 * t + i];
      vertex[v] = 0;
      mesh.corners[3 * left + i] = v;
    }
    piece[pieces.of_triangle[t]] = 0;
    pieces.of_triangle[left] = pieces.of_triangle[t];
    mesh.face_keys[left] = mesh.face_keys[t];
    mesh.owner[left] = mesh.owner[t];
    left++;
  }
  mesh.corners.resize(3 * size_t(left));
  pieces.of_triangle.resize(left);
  mesh.face_keys.resize(left);
  mesh.owner.resize(left);

  uint32_t vertices = 0, count = 0;
  for (size_t v = 0; v < size_t(vertex.size()); v++) {
    if (vertex[v] != NONE) {
      mesh.vertices[vertices] = mesh.vertices[v];
      mesh.vertex_keys[vertices] = mesh.vertex_keys[v];
      vertex[v] = vertices++;
    }
  }
  mesh.vertices.resize(vertices);
  mesh.vertex_keys.resize(vertices);
  for (uint32_t &v : mesh.corners) {
    v = vertex[v];
  }
  for (size_t i = 0; i < size_t(piece.size()); i++) {
    if (piece[i] != NONE) {
      pieces.list[count] = pieces.list[i];
      piece[i] = count++;
    }
  }
  pieces.list.resize(count);
  for (uint32_t &p : pieces.of_triangle) {
    p = piece[p];
  }
  for (Piece &p : pieces.list) {
    p.inside = p.inside < 0 ? -1 : int32_t(piece[p.inside]);
  }
}

} // namespace ubertopo::implicit
