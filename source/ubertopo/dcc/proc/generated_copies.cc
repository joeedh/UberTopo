#include "ubertopo/dcc/proc/generated_copies.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <string>

namespace ubertopo::dcc {

namespace cd = coredcc;
using ident::PersistentId;
using litestl::math::double3;
using proc::Vector;

namespace {

cd::Hash128 key_of(const PersistentId &id)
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

} // namespace

cd::Status write_faces(const shape::DrawnFaces &m, cd::GeometrySink &sink)
{
  const uint32_t vertices = m.vertex_count(), indices = uint32_t(m.indices.size());
  if (vertices == 0) {
    return cd::Status();
  }
  CDCC_TRY(sink.writePositions(0, std::span<const float>(m.positions.data(), m.positions.size())));
  CDCC_TRY(sink.writeIndices(0, std::span<const uint32_t>(m.indices.data(), m.indices.size())));
  /* an empty span is a run that the sink refused; it remembers why */
  const auto refused = [] { return cd::Status::error(cd::StatusCode::Internal, "ubertopo.Generated: a refused run"); };
  const std::span<uint32_t> materials = sink.materialsOut(0, indices / 3);
  if (materials.empty()) {
    return refused();
  }
  for (size_t p = 0; p < m.parts.size(); p++) {
    std::fill(materials.begin() + m.parts[p].first_index / 3, materials.begin() + m.index_end(p) / 3,
              m.parts[p].material);
  }
  for (int a = 0; a < sink.attributeCount(); a++) {
    const cd::GeometryName name = cd::parseGeometryName(sink.attributeName(a));
    const bool normal = name.role == cd::GeometryRole::Normal && name.set.empty();
    if (!normal && name.role != cd::GeometryRole::Face) {
      continue; /* coredcc fills it */
    }
    const std::span<float> out = sink.attributeOut(a, 0, vertices);
    if (out.empty()) {
      return refused();
    }
    if (normal) {
      std::copy(m.normals.begin(), m.normals.end(), out.begin());
      continue;
    }
    for (size_t p = 0; p < m.parts.size(); p++) {
      const uint32_t face = m.parts[p].face;
      std::fill(out.begin() + m.parts[p].first_vertex, out.begin() + m.vertex_end(p),
                face == shape::PlacedMesh::kNoFace ? -1.0f : float(face));
    }
  }
  return cd::Status();
}

GeneratedCopies::GeneratedCopies(std::shared_ptr<const GeneratedWires> wires, shape::BodyCopyList bodies)
    : wires_(std::move(wires)), bodies_(std::move(bodies))
{
  if (wires_) {
    content_ = wires_->list().content;
    bounds_ = wires_->bounds();
  }
  if (bodies_.count() == 0) {
    return;
  }
  content_ = ident::derive(ident::tag::ProcValue, "copies", content_, bodies_.content);
  cd::InstanceList copies;
  read_bodies(copies);
  const cd::Box3d box = cd::instanceBounds(copies);
  bounds_.include(box.min[0], box.min[1], box.min[2]);
  bounds_.include(box.max[0], box.max[1], box.max[2]);
}

/* ---- what a renderer gets ---- */

/* Appends them to what @p out has. */
void GeneratedCopies::read_bodies(cd::InstanceList &out) const
{
  out.origin = double3(bodies_.origin[0], bodies_.origin[1], bodies_.origin[2]);
  litestl::util::Map<proc::string, int32_t> number;
  for (size_t i = 0; i < out.materials.size(); i++) {
    number.add_overwrite(out.materials[i], int32_t(i));
  }
  const auto number_of = [&](const proc::string &name) {
    if (name.size() == 0) {
      return -1;
    }
    if (const int32_t *found = number.lookup_ptr(name)) {
      return *found;
    }
    const int32_t made = int32_t(out.materials.size());
    number.add(name, made);
    out.materials.append(name);
    return made;
  };
  const uint32_t first = uint32_t(out.prototypes.size());
  const size_t count = out.count() + bodies_.count();
  out.prototypes.reserve_exact(first + bodies_.kinds.size());
  for (const shape::BodyKind &kind : bodies_.kinds) {
    cd::InstancePrototype p;
    p.key = key_of(kind.mesh->key);
    p.bounds = box_of(kind.mesh->box);
    for (uint32_t m = 0; m < uint32_t(kind.mesh->materials.size()); m++) {
      p.materials.append(number_of(kind.material_name(m)));
    }
    out.prototypes.append(std::move(p));
  }
  out.transforms.reserve_exact(12 * count);
  out.prototype.reserve_exact(count);
  out.material.reserve_exact(count);
  out.keys.reserve_exact(count);
  for (const float v : bodies_.transforms) {
    out.transforms.append(v);
  }
  for (size_t i = 0; i < bodies_.count(); i++) {
    out.prototype.append(first + bodies_.kind[i]);
    out.material.append(-1); /* the prototypes have the materials */
    out.keys.append(key_of(bodies_.keys[i]));
  }
}

void GeneratedCopies::read(cd::InstanceList &out) const
{
  if (wires_) {
    wires_->read(out);
  }
  if (bodies_.count() > 0) {
    read_bodies(out);
  }
}

cd::Status GeneratedCopies::fill(int32_t prototype, cd::GeometrySink &sink) const
{
  if (prototype >= 0 && size_t(prototype) < tubes()) {
    return wires_->fill(prototype, sink);
  }
  if (prototype < 0 || size_t(prototype) - tubes() >= bodies_.kinds.size()) {
    return cd::Status::error(cd::StatusCode::OutOfRange,
                             ("ubertopo.Generated: there is no prototype " + std::to_string(prototype)).c_str());
  }
  const shape::BodyMesh &m = *bodies_.kinds[size_t(prototype) - tubes()].mesh;
  CDCC_TRY(sink.begin(m.vertex_count(), uint32_t(m.indices.size())));
  sink.setSkipped(m.skipped);
  sink.setBounds(box_of(m.box));
  return write_faces(m, sink);
}

cd::Hash128 GeneratedCopies::key(int32_t place) const
{
  if (place < 0 || size_t(place) >= count()) {
    return cd::Hash128();
  }
  return size_t(place) < wire_count() ? wires_->key(place) : key_of(bodies_.keys[size_t(place) - wire_count()]);
}

int64_t GeneratedCopies::bytes(const shape::PlacedMesh &shown) const
{
  int64_t sum = int64_t(sizeof(*this)) + bodies_.bytes() + (wires_ ? wires_->bytes() : 0);
  const auto shows = [&](const shape::BodyMesh *mesh) {
    return std::any_of(shown.kinds.begin(), shown.kinds.end(),
                       [&](const shape::BodyKind &kind) { return kind.mesh.get() == mesh; });
  };
  /* A list that was kept has the meshes of the run that made it. */
  if (bodies_.count() > 0 && !shows(bodies_.kinds[0].mesh.get())) {
    const shape::BodyMesh *last = nullptr;
    for (const shape::BodyKind &kind : bodies_.kinds) {
      sum += kind.mesh.get() != last ? kind.mesh->bytes() : 0;
      last = kind.mesh.get();
    }
  }
  return sum;
}

} // namespace ubertopo::dcc
