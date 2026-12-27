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
  const size_t count = m.placements.size() - m.copies.size();
  list.transforms.reserve_exact(count * 12);
  list.prototype.reserve_exact(count);
  list.prototypes.reserve_exact(count);
  search_of_.reserve_exact(count);
  placement_.reserve_exact(count);
  size_t copy = 0;
  for (size_t i = 0; i < m.placements.size(); i++) {
    if (copy < m.copies.size() && m.copies[copy].placement == i) {
      copy++;
      continue;
    }
    const shape::PlacedMesh::Placement &p = m.placements[i];
    placement_.append(uint32_t(i));
    uint32_t at = uint32_t(searches_.size());
    if (const uint32_t *found = number.lookup_ptr(p.body.get())) {
      at = *found;
    }
    else {
      number.add(p.body.get(), at);
      searches_.append(shape::BodySearch());
      searches_.last().build(static_cast<const shape::Body &>(*p.body));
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

void GeneratedPicking::pick(const cd::PickQuery &query, cd::PickSink &sink) const
{
  if (!query.wants(cd::ElementDomain::Face) && !query.occlusion()) {
    return;
  }
  if (!built_) {
    build();
  }
  /* The index names the placement as a hit's instance. The second sink takes that away: a face has no instance. */
  cd::PickSink own(query);
  index_.pick(query, own, [&](int32_t place, const cd::PickQuery &placed, cd::PickSink &found) {
    const auto planes = placed.planes();
    const uint32_t first = mesh_->placements[placement_[place]].first_face;
    searches_[search_of_[place]].for_each_triangle(
        [&](const spatial::Box &box) { return !outside_any(planes, box.lo, box.hi); },
        [&](uint32_t row, const double3(&p)[3]) {
          if (!outside_any(planes, p, 3)) {
            found.element(cd::ElementDomain::Face, int32_t(first + row));
            found.triangle(p[0], p[1], p[2]);
          }
        });
  });
  sink.add(own, -1);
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
    const shape::BodySearch &search = searches_[search_of_[place]];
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
    for (const uint32_t row : rows) {
      out.append(int32_t(mesh_->number(int(placement_[place]), row)));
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
   * tree. The other two numbers are those in search_of_ and placement_. */
  constexpr int64_t kPlace =
      12 * sizeof(float) + 3 * sizeof(uint32_t) + sizeof(cd::InstancePrototype) + 2 * sizeof(cd::Box3d);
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
