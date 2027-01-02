#include "ubertopo/dcc/proc/generated_picking.h"

#include "ubertopo/dcc/complex_spatial.h"
#include "ubertopo/shape/units.h"

#include "litestl/util/map.h"

#include <algorithm>

namespace ubertopo::dcc {

namespace cd = coredcc;
using litestl::math::double3;
using proc::Vector;
using spatial_detail::outside_any;

void GeneratedPicking::build() const
{
  built_ = true;
  const shape::PlacedMesh &m = *mesh_;
  if (m.vertex_count() == 0 && m.copies.size() == 0) {
    return;
  }
  cd::InstanceList list;
  double3 &middle = list.origin;
  /* The box is that of all bodies, so that the numbers below are the same with and without copies, to the last bit. */
  double lo[3], hi[3];
  m.whole_box(lo, hi);
  for (int c = 0; c < 3; c++) {
    middle[c] = (lo[c] + hi[c]) / 2;
  }
  litestl::util::Map<const proc::Object *, uint32_t> number;
  list.transforms.reserve_exact(m.placements.size() * 12);
  list.prototype.reserve_exact(m.placements.size());
  list.prototypes.reserve_exact(m.placements.size());
  search_of_.reserve_exact(m.placements.size());
  for (const shape::PlacedMesh::Placement &p : m.placements) {
    uint32_t at = uint32_t(searches_.size());
    if (const uint32_t *found = number.lookup_ptr(p.body.get())) {
      at = *found;
    }
    else {
      number.add(p.body.get(), at);
      searches_.append(shape::BodySearch());
      searches_.last().build(static_cast<const shape::Body &>(*p.body));
      turned_.append(shape::TurnedFaces(static_cast<const shape::Body &>(*p.body)));
    }
    search_of_.append(at);
    cd::InstancePrototype prototype;
    const spatial::Box &box = searches_[at].bounds();
    if (!box.empty()) {
      prototype.bounds.include(box.lo[0], box.lo[1], box.lo[2]);
      prototype.bounds.include(box.hi[0], box.hi[1], box.hi[2]);
    }
    list.prototype.append(uint32_t(list.prototypes.size()));
    list.prototypes.append(std::move(prototype));
    for (int row = 0; row < 3; row++) {
      for (int c = 0; c < 3; c++) {
        list.transforms.append(float(p.matrix.m[row][c] * shape::kStep));
      }
      list.transforms.append(float(p.matrix.m[row][3] - middle[row]));
    }
  }
  /* It refuses more than 4 million placements. Nothing can be picked then. */
  index_.build(std::move(list)).ignore();
}

/* @p each gets the corners of every triangle of a partial result, until it returns false. */
template <typename Each> static void partial_triangles(const shape::PlacedMesh &m, Each each)
{
  for (size_t i = 0; i < size_t(m.indices.size()); i += 3) {
    double3 p[3];
    for (int k = 0; k < 3; k++) {
      const float *at = &m.positions[3 * size_t(m.indices[i + k])];
      p[k] = double3(at[0], at[1], at[2]);
    }
    if (!each(p)) {
      return;
    }
  }
}

void GeneratedPicking::pick_partial(const cd::PickQuery &query, cd::PickSink &sink) const
{
  sink.element(cd::ElementDomain::None, -1);
  const auto planes = query.planes();
  partial_triangles(*mesh_, [&](const double3(&p)[3]) {
    if (!outside_any(planes, p, 3)) {
      sink.triangle(p[0], p[1], p[2]);
    }
    return true;
  });
}

int32_t GeneratedPicking::pick(const cd::PickQuery &query, cd::PickSink &sink) const
{
  if (mesh_->partial()) {
    pick_partial(query, sink);
    return -1;
  }
  if (!query.wants(cd::ElementDomain::Face) && !query.occlusion()) {
    return -1;
  }
  if (!built_) {
    build();
  }
  /* The index names the placement as a hit's instance. The second sink takes that away: a face has no instance. */
  cd::PickSink own(query);
  index_.pick(query, own, [&](int32_t place, const cd::PickQuery &placed, cd::PickSink &found) {
    const auto planes = placed.planes();
    const uint32_t first = mesh_->copy_at(uint32_t(place)) ? 0 : mesh_->placements[place].first_face;
    const shape::TurnedFaces &turned = turned_[search_of_[place]];
    searches_[search_of_[place]].for_each_triangle(
        [&](const spatial::Box &box) { return !outside_any(planes, box.lo, box.hi); },
        [&](uint32_t row, const double3(&p)[3]) {
          if (!outside_any(planes, p, 3)) {
            found.element(cd::ElementDomain::Face, int32_t(first + row));
            /* the corners as they are drawn, as the hit's normal comes from them */
            const bool swap = turned(row);
            found.triangle(p[0], p[swap ? 2 : 1], p[swap ? 1 : 2]);
          }
        });
  });
  sink.add(own, -1);
  /* It keeps one hit at most, because all shapes are triangles of one domain. */
  const shape::BodyCopy *copy = own.any() ? mesh_->copy_at(uint32_t(own.kept()[0].hit.instance)) : nullptr;
  return copy ? int32_t(copy - mesh_->copies.data()) : -1;
}

void GeneratedPicking::rows_in(int32_t placement, const cd::RegionQuery &query, Vector<uint32_t> &rows) const
{
  const cd::RegionQuery placed = query.placed(index_.matrix(placement));
  const auto planes = placed.planes();
  rows.clear();
  const shape::BodySearch &search = searches_[search_of_[placement]];
  const spatial::Box &around = search.bounds();
  cd::Box3d body;
  body.include(around.lo[0], around.lo[1], around.lo[2]);
  body.include(around.hi[0], around.hi[1], around.hi[2]);
  const bool all = region::inside_all(planes, body);
  search.for_each_triangle(
      [&](const spatial::Box &box) { return all || !outside_any(planes, box.lo, box.hi); },
      [&](uint32_t row, const double3(&p)[3]) {
        /* the triangles of a face often follow each other */
        if ((rows.size() == 0 || rows.last() != row) && (all || region::triangle_in(planes, p[0], p[1], p[2]))) {
          rows.append(row);
        }
      });
  std::sort(rows.begin(), rows.end());
  rows.resize(size_t(std::unique(rows.begin(), rows.end()) - rows.begin()));
}

Vector<int32_t> GeneratedPicking::faces_in(const cd::RegionQuery &query) const
{
  if (mesh_->partial()) {
    Vector<int32_t> found;
    partial_triangles(*mesh_, [&](const double3(&p)[3]) {
      if (region::triangle_in(query.planes(), p[0], p[1], p[2])) {
        found.append(-1);
      }
      return found.size() == 0;
    });
    return found;
  }
  if (!built_) {
    build();
  }
  Vector<int32_t> out;
  Vector<uint32_t> rows;
  for (const int32_t place : index_.inRegion(query)) {
    if (mesh_->copy_at(uint32_t(place))) {
      continue;
    }
    rows_in(place, query, rows);
    for (const uint32_t row : rows) {
      out.append(int32_t(mesh_->number(place, row)));
    }
  }
  return out;
}

Vector<int32_t> GeneratedPicking::copies_in(const cd::RegionQuery &query) const
{
  Vector<int32_t> out;
  if (mesh_->copies.size() == 0) {
    return out;
  }
  if (!built_) {
    build();
  }
  Vector<uint32_t> rows;
  for (const int32_t place : index_.inRegion(query)) {
    if (const shape::BodyCopy *copy = mesh_->copy_at(uint32_t(place))) {
      rows_in(place, query, rows);
      if (rows.size() > 0) {
        out.append(int32_t(copy - mesh_->copies.data()));
      }
    }
  }
  return out;
}

const shape::PlacedFaces &GeneratedPicking::faces() const
{
  if (!faces_) {
    faces_ = std::make_unique<const shape::PlacedFaces>(*mesh_);
  }
  return *faces_;
}

int64_t GeneratedPicking::bytes() const
{
  const int64_t ids = faces_ ? faces_->bytes() : 0;
  if (!built_) {
    return ids;
  }
  /* InstanceIndex doesn't say what it keeps: a matrix, a number and a prototype, and about two boxes of doubles in its
   * tree. The other number is that in search_of_. */
  constexpr int64_t kPlace =
      12 * sizeof(float) + 2 * sizeof(uint32_t) + sizeof(cd::InstancePrototype) + 2 * sizeof(cd::Box3d);
  int64_t sum = ids + int64_t(sizeof(*this)) + index_.count() * kPlace;
  for (const shape::BodySearch &s : searches_) {
    sum += s.bytes();
  }
  return sum;
}

uint32_t picture_face(const shape::PlacedMesh &mesh, const cd::PickHit &hit)
{
  const bool is = hit.domain == cd::ElementDomain::Face && hit.instance == -1 && hit.element >= 0 &&
                  uint32_t(hit.element) < mesh.faces &&
                  !mesh.copy_at(uint32_t(mesh.face(uint32_t(hit.element)).placement));
  return is ? uint32_t(hit.element) : shape::PlacedMesh::kNoFace;
}

PickedFace picked_face(const shape::PlacedMesh &mesh, uint32_t number)
{
  const bool is = number < mesh.faces && !mesh.copy_at(uint32_t(mesh.face(number).placement));
  return is ? PickedFace{-1, int32_t(number)} : PickedFace();
}

} // namespace ubertopo::dcc
