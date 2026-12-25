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
  if (m.vertex_count() == 0) {
    return;
  }
  cd::InstanceList list;
  double3 &middle = list.origin;
  for (int c = 0; c < 3; c++) {
    middle[c] = (m.lo[c] + m.hi[c]) / 2;
  }
  litestl::util::Map<const proc::Object *, uint32_t> number;
  list.transforms.reserve_exact(m.placements.size() * 12);
  list.prototype.reserve_exact(m.placements.size());
  for (const shape::PlacedMesh::Placement &p : m.placements) {
    uint32_t at = uint32_t(searches_.size());
    if (const uint32_t *found = number.lookup_ptr(p.body.get())) {
      at = *found;
    }
    else {
      number.add(p.body.get(), at);
      searches_.append(shape::BodySearch());
      searches_.last().build(static_cast<const shape::Body &>(*p.body));
      cd::InstancePrototype prototype;
      const spatial::Box &box = searches_.last().bounds();
      if (box.lo[0] <= box.hi[0]) {
        prototype.bounds.include(box.lo[0], box.lo[1], box.lo[2]);
        prototype.bounds.include(box.hi[0], box.hi[1], box.hi[2]);
      }
      list.prototypes.append(std::move(prototype));
    }
    list.prototype.append(at);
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

void GeneratedPicking::pick(const cd::PickQuery &query, cd::PickSink &sink) const
{
  if (!query.wants(cd::ElementDomain::Face) && !query.occlusion()) {
    return;
  }
  if (!built_) {
    build();
  }
  index_.pick(query, sink, [&](int32_t prototype, const cd::PickQuery &placed, cd::PickSink &found) {
    const auto planes = placed.planes();
    searches_[prototype].for_each_triangle(
        [&](const spatial::Box &box) { return !outside_any(planes, box.lo, box.hi); },
        [&](uint32_t row, const double3(&p)[3]) {
          if (!outside_any(planes, p, 3)) {
            found.element(cd::ElementDomain::Face, int32_t(row));
            found.triangle(p[0], p[1], p[2]);
          }
        });
  });
}

Vector<int32_t> GeneratedPicking::faces_in(const cd::RegionQuery &query) const
{
  if (!built_) {
    build();
  }
  Vector<int32_t> out;
  Vector<uint32_t> rows;
  for (const int32_t place : index_.inRegion(query)) {
    const cd::RegionQuery placed = query.placed(index_.matrix(place));
    const auto planes = placed.planes();
    rows.clear();
    searches_[index_.prototype(place)].for_each_triangle(
        [&](const spatial::Box &box) { return !outside_any(planes, box.lo, box.hi); },
        [&](uint32_t row, const double3(&p)[3]) {
          /* the triangles of a face often follow each other */
          if ((rows.size() == 0 || rows.last() != row) && region::triangle_in(planes, p[0], p[1], p[2])) {
            rows.append(row);
          }
        });
    std::sort(rows.begin(), rows.end());
    rows.resize(size_t(std::unique(rows.begin(), rows.end()) - rows.begin()));
    for (const uint32_t row : rows) {
      out.append(int32_t(mesh_->number(place, row)));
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
  /* InstanceIndex doesn't say what it keeps: a matrix and a number, and about two boxes of doubles in its tree. */
  constexpr int64_t kPlace = 12 * sizeof(float) + sizeof(uint32_t) + 2 * sizeof(cd::Box3d);
  int64_t sum = ids + int64_t(sizeof(*this)) + index_.count() * kPlace;
  for (const shape::BodySearch &s : searches_) {
    sum += s.bytes();
  }
  return sum;
}

uint32_t picture_face(const shape::PlacedMesh &mesh, const cd::PickHit &hit)
{
  if (hit.domain != cd::ElementDomain::Face || hit.element < 0) {
    return shape::PlacedMesh::kNoFace;
  }
  return mesh.number(hit.instance, uint32_t(hit.element));
}

PickedFace picked_face(const shape::PlacedMesh &mesh, uint32_t number)
{
  const shape::PlacedMesh::Face face = mesh.face(number);
  return face.placement < 0 ? PickedFace() : PickedFace{face.placement, int32_t(face.row)};
}

} // namespace ubertopo::dcc
