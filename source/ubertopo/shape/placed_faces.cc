#include "ubertopo/shape/placed_faces.h"

#include "ubertopo/shape/units.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ubertopo::shape {

using ident::PersistentId;
using topo::FaceRef;

static const Body &body_at(const PlacedMesh &mesh, uint32_t place)
{
  return static_cast<const Body &>(*mesh.placements[place].body);
}

PlacedFaces::PlacedFaces(const PlacedMesh &mesh) : mesh_(&mesh)
{
  litestl::util::Map<const proc::Object *, uint32_t> number;
  places_.reserve_exact(mesh.placements.size());
  for (uint32_t i = 0; i < uint32_t(mesh.placements.size()); i++) {
    const proc::Object *body = mesh.placements[i].body.get();
    uint32_t at = uint32_t(rows_.size());
    if (const uint32_t *found = number.lookup_ptr(body)) {
      at = *found;
    }
    else {
      number.add(body, at);
      const auto &k = body_at(mesh, i).k;
      Vector<uint32_t> rows;
      rows.reserve_exact(k.faces.capacity());
      for (uint32_t row = 0; row < uint32_t(k.faces.capacity()); row++) {
        rows.append(row);
      }
      std::sort(rows.begin(), rows.end(),
                [&](uint32_t a, uint32_t b) { return k.face_id(FaceRef(a)) < k.face_id(FaceRef(b)); });
      rows_.append(std::move(rows));
    }
    places_.append(Place{mesh.placements[i].id, i, at});
  }
  std::sort(places_.begin(), places_.end(),
            [](const Place &a, const Place &b) { return a.id == b.id ? a.at < b.at : a.id < b.id; });
}

int64_t PlacedFaces::bytes() const
{
  int64_t sum = int64_t(sizeof(*this)) + int64_t(places_.size() * sizeof(Place));
  for (const Vector<uint32_t> &rows : rows_) {
    sum += int64_t(sizeof(rows) + rows.size() * sizeof(uint32_t));
  }
  return sum;
}

template <typename F> void PlacedFaces::for_each(PersistentId placement, PersistentId face, F &&f) const
{
  const Place *first = places_.data(), *end = first + places_.size();
  const Place *place =
      std::lower_bound(first, end, placement, [](const Place &p, const PersistentId &id) { return p.id < id; });
  for (; place != end && place->id == placement; place++) {
    const auto &k = body_at(*mesh_, place->at).k;
    const uint32_t *rows = rows_[place->body].data(), *rows_end = rows + rows_[place->body].size();
    const uint32_t *row = std::lower_bound(
        rows, rows_end, face, [&](uint32_t r, const PersistentId &id) { return k.face_id(FaceRef(r)) < id; });
    /* the ids of a body's faces are different: the builder refuses others */
    if (row != rows_end && k.face_id(FaceRef(*row)) == face && !f(mesh_->placements[place->at].first_face + *row)) {
      return;
    }
  }
}

PlacedFaces::Found PlacedFaces::find(PersistentId placement, PersistentId face, uint32_t nth) const
{
  Found out;
  for_each(placement, face, [&](uint32_t number) {
    if (out.count++ == nth) {
      out.number = number;
    }
    return true;
  });
  return out;
}

uint32_t PlacedFaces::nth(uint32_t number) const
{
  const PlacedMesh::Face face = mesh_->face(number);
  uint32_t before = 0;
  if (face.placement >= 0) {
    for_each(face.placement_id, face.face_id, [&](uint32_t other) {
      before += other < number ? 1 : 0;
      return other < number;
    });
  }
  return before;
}

/* ---- What is known of a face ---- */

static std::string_view text_of(const string &s)
{
  return std::string_view(s.c_str(), s.size());
}

/* Twice the area of the face, as a vector along its normal, in steps. The loops of holes run the other way round. */
static void doubled_area(const Body &body, FaceRef f, double out[3])
{
  body.k.for_each_loop(f, [&](topo::LoopRef l) {
    double first[3], last[3];
    bool any = false;
    body.k.for_each_coedge(l, [&](topo::CoedgeRef c) {
      const geom::Point<geom::Lattice> &p = body.k.pos(body.k.end_vert(c));
      double v[3];
      for (int i = 0; i < 3; i++) {
        const double at = double(p[i].raw);
        if (!any) {
          first[i] = at;
        }
        v[i] = at - first[i];
      }
      for (int i = 0; i < 3 && any; i++) {
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        out[i] += last[j] * v[k] - last[k] * v[j];
      }
      any = true;
      std::copy(v, v + 3, last);
    });
  });
}

/* Its corners alone don't tell the area. */
static bool is_curved(const Body &body, FaceRef f)
{
  const auto &k = body.k;
  bool curved = !k.faces.get<".f.surface">()[f.i].none();
  k.for_each_loop(f, [&](topo::LoopRef l) {
    k.for_each_coedge(l, [&](topo::CoedgeRef c) {
      curved = curved || !k.edges.get<".e.curve">()[k.edge_of(c).i].none();
    });
  });
  return curved;
}

/* The area and the normal of a curved face, from its triangles. */
static void measure_triangles(const PlacedMesh &mesh, uint32_t number, FaceFacts &out)
{
  const PlacedMesh::Part *first = mesh.parts.data(), *end = first + mesh.parts.size();
  const PlacedMesh::Part *part =
      std::lower_bound(first, end, number, [](const PlacedMesh::Part &p, uint32_t n) { return p.face < n; });
  if (part == end || part->face != number) {
    return;
  }
  for (uint32_t i = part->first_index; i < mesh.index_end(size_t(part - first)); i += 3) {
    const float *at[3];
    for (int c = 0; c < 3; c++) {
      at[c] = mesh.positions.data() + 3 * size_t(mesh.indices.data()[i + c]);
    }
    double n[3];
    for (int c = 0; c < 3; c++) {
      const int d = (c + 1) % 3, e = (c + 2) % 3;
      n[c] = (double(at[1][d]) - at[0][d]) * (double(at[2][e]) - at[0][e]) -
             (double(at[1][e]) - at[0][e]) * (double(at[2][d]) - at[0][d]);
    }
    out.area += std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) / 2;
  }
  std::copy(part->normal, part->normal + 3, out.normal);
}

FaceFacts face_facts(const PlacedMesh &mesh, uint32_t number)
{
  FaceFacts out;
  const PlacedMesh::Face face = mesh.face(number);
  if (face.placement < 0) {
    return out;
  }
  const PlacedMesh::Placement &placement = mesh.placements[face.placement];
  const Body &body = body_at(mesh, uint32_t(face.placement));
  const auto text = [&](const auto *column, const Vector<string, 1> &names) {
    const uint32_t name = column ? (*column)[face.row] : 0;
    return name < names.size() ? text_of(names[name]) : std::string_view();
  };
  out.name = text(topo::attr::find<FaceClassName>(body.k.faces.group()), body.classes);
  out.material = text(topo::attr::find<FaceMaterialName>(body.k.faces.group()), body.materials);
  if (out.material.empty()) {
    out.material = text_of(placement.material);
  }
  if (const auto *thickness = topo::attr::find<FaceThickness>(body.k.faces.group())) {
    out.thickness = (*thickness)[face.row];
  }
  if (is_curved(body, FaceRef(face.row))) {
    measure_triangles(mesh, number, out);
    return out;
  }
  double own[3] = {0, 0, 0};
  doubled_area(body, FaceRef(face.row), own);
  const double length = std::sqrt(own[0] * own[0] + own[1] * own[1] + own[2] * own[2]);
  if (length > 0) {
    out.area = length / 2 * kStep * kStep;
    /* a placement only turns, moves and mirrors */
    for (int r = 0; r < 3; r++) {
      const double *m = placement.matrix.m[r];
      out.normal[r] = (m[0] * own[0] + m[1] * own[1] + m[2] * own[2]) / length;
    }
  }
  return out;
}

} // namespace ubertopo::shape