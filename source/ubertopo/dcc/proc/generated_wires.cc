#include "ubertopo/dcc/proc/generated_wires.h"

#include "ubertopo/dcc/complex_spatial.h"

#include <algorithm>
#include <string>

namespace ubertopo::dcc {

namespace cd = coredcc;
using litestl::math::double3;
using proc::Vector;
using spatial_detail::outside_any;

namespace {

cd::Hash128 key_of(const ident::PersistentId &id)
{
  return cd::Hash128{id.lo, id.hi};
}
cd::Box3d box_of(const spatial::Box &box)
{
  cd::Box3d out;
  if (!box.empty()) {
    out.include(box.lo[0], box.lo[1], box.lo[2]);
    out.include(box.hi[0], box.hi[1], box.hi[2]);
  }
  return out;
}

/* Calls fn(corners) for each triangle, until it returns false. */
template <typename Fn> void for_each_triangle(const shape::TubeMesh &m, Fn &&fn)
{
  for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
    double3 p[3];
    for (size_t k = 0; k < 3; k++) {
      const float *v = &m.positions[3 * size_t(m.indices[i + k])];
      p[k] = double3(v[0], v[1], v[2]);
    }
    if (!fn(p)) {
      return;
    }
  }
}

} // namespace

GeneratedWires::GeneratedWires(shape::WireList list) : list_(std::move(list))
{
  /* WireList::box is rounded another way, so it can be smaller by the last digit */
  cd::InstanceList copies;
  read(copies);
  bounds_ = cd::instanceBounds(copies);
}

/* ---- what a renderer gets ---- */

void GeneratedWires::read(cd::InstanceList &out) const
{
  out.origin = double3(list_.origin[0], list_.origin[1], list_.origin[2]);
  out.prototypes.reserve_exact(list_.tubes.size());
  for (const shape::WireList::Tube &t : list_.tubes) {
    cd::InstancePrototype p;
    p.key = key_of(t.key);
    p.bounds = box_of(t.box);
    p.materials.append(-1); /* the copies have the materials */
    out.prototypes.append(std::move(p));
  }
  for (const proc::string &name : list_.materials) {
    out.materials.append(name);
  }
  out.transforms = list_.transforms;
  out.prototype = list_.tube;
  out.material = list_.material;
  out.keys.reserve_exact(list_.count());
  for (const ident::PersistentId &id : list_.keys) {
    out.keys.append(key_of(id));
  }
}

const shape::TubeMesh &GeneratedWires::tube(uint32_t prototype) const
{
  if (made_ != prototype) {
    shape::make_tube(list_.tubes[prototype].shape, tube_); /* the list has only shapes that have a tube */
    made_ = prototype;
  }
  return tube_;
}

cd::Status GeneratedWires::fill(int32_t prototype, cd::GeometrySink &sink) const
{
  if (prototype < 0 || size_t(prototype) >= list_.tubes.size()) {
    return cd::Status::error(cd::StatusCode::OutOfRange,
                             ("ubertopo.Generated: there is no tube " + std::to_string(prototype)).c_str());
  }
  const shape::TubeMesh &m = tube(uint32_t(prototype));
  CDCC_TRY(sink.begin(m.vertex_count(), uint32_t(m.indices.size())));
  sink.setBounds(box_of(list_.tubes[prototype].box));
  CDCC_TRY(sink.writePositions(0, std::span<const float>(m.positions.data(), m.positions.size())));
  CDCC_TRY(sink.writeIndices(0, std::span<const uint32_t>(m.indices.data(), m.indices.size())));
  for (int a = 0; a < sink.attributeCount(); a++) {
    const cd::GeometryName name = cd::parseGeometryName(sink.attributeName(a));
    if (name.role == cd::GeometryRole::Normal && name.set.empty()) {
      CDCC_TRY(sink.writeAttribute(a, 0, std::span<const float>(m.normals.data(), m.normals.size())));
    }
    else if (name.role == cd::GeometryRole::Face) {
      /* a tube is one face, and a hit has the element 0 */
      const std::span<float> out = sink.attributeOut(a, 0, m.vertex_count());
      std::fill(out.begin(), out.end(), 0.0f);
    }
  }
  return cd::Status();
}

cd::Hash128 GeneratedWires::key(int32_t place) const
{
  return place >= 0 && size_t(place) < list_.count() ? key_of(list_.keys[place]) : cd::Hash128();
}

/* ---- picking ---- */

void GeneratedWires::build() const
{
  built_ = true;
  cd::InstanceList list;
  read(list);
  /* It can't fail: the arrays fit together, and there are at most kMostWires. */
  index_.build(std::move(list)).ignore();
}

void GeneratedWires::pick(const cd::PickQuery &query, cd::PickSink &sink) const
{
  if (!query.wants(cd::ElementDomain::Face) && !query.occlusion()) {
    return;
  }
  if (!built_) {
    build();
  }
  index_.pick(query, sink, [&](int32_t prototype, const cd::PickQuery &placed, cd::PickSink &found) {
    pick_tube(uint32_t(prototype), placed, found);
  });
}

void GeneratedWires::pick_tube(uint32_t prototype, const cd::PickQuery &placed, cd::PickSink &found) const
{
  const auto planes = placed.planes();
  found.element(cd::ElementDomain::Face, 0);
  for_each_triangle(tube(prototype), [&](const double3(&p)[3]) {
    if (!outside_any(planes, p, 3)) {
      found.triangle(p[0], p[1], p[2]);
    }
    return true;
  });
}

bool GeneratedWires::tube_in(uint32_t prototype, const cd::RegionQuery &placed) const
{
  const auto planes = placed.planes();
  /* most wires in a large rectangle are inside it as a whole */
  bool in = region::inside_all(planes, box_of(list_.tubes[prototype].box));
  if (!in) {
    for_each_triangle(tube(prototype), [&](const double3(&p)[3]) {
      in = !outside_any(planes, p, 3) && region::triangle_in(planes, p[0], p[1], p[2]);
      return !in;
    });
  }
  return in;
}

Vector<int32_t> GeneratedWires::in_region(const cd::RegionQuery &query) const
{
  if (!built_) {
    build();
  }
  Vector<int32_t> out;
  for (const int32_t place : index_.inRegion(query)) {
    if (tube_in(list_.tube[place], query.placed(index_.matrix(place)))) {
      out.append(place);
    }
  }
  return out;
}

int64_t GeneratedWires::bytes() const
{
  /* InstanceIndex doesn't say what it keeps: a matrix and a number, and about two boxes of doubles in its tree. */
  constexpr int64_t kPlace = 12 * sizeof(float) + sizeof(uint32_t) + 2 * sizeof(cd::Box3d);
  const int64_t index =
      built_ ? index_.count() * kPlace + int64_t(list_.tubes.size() * sizeof(cd::InstancePrototype)) : 0;
  const int64_t tube = int64_t((tube_.positions.size() + tube_.normals.size()) * sizeof(float) +
                               tube_.indices.size() * sizeof(uint32_t));
  return int64_t(sizeof(*this) - sizeof(list_)) + list_.bytes() + index + tube;
}

} // namespace ubertopo::dcc
