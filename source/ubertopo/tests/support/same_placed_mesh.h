#pragma once

/* Compares two meshes of placed bodies to the last bit, with everything that a host can ask them for. */

#include "proc_bench.h"

#include "ubertopo/shape/draw/placed_mesh.h"

namespace ubertopo::test {

template <typename Array> bool same_bytes(const Array &a, const Array &b)
{
  return a.size() == b.size() && (a.size() == 0 || memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0);
}
inline bool same_parts(const shape::DrawnFaces &a, const shape::DrawnFaces &b)
{
  bool same = a.parts.size() == b.parts.size();
  for (size_t i = 0; same && i < a.parts.size(); i++) {
    const auto &p = a.parts[i], &q = b.parts[i];
    same = p.first_vertex == q.first_vertex && p.first_index == q.first_index && p.face == q.face &&
           p.material == q.material && !memcmp(p.normal, q.normal, sizeof p.normal);
  }
  return same;
}
template <typename Names> bool same_names(const Names &a, const Names &b)
{
  return std::equal(a.begin(), a.end(), b.begin(), b.end());
}

/** What differs first, or nothing. Bodies are the same if they have the same content. @p table has their type. */
inline std::string mesh_difference(const shape::PlacedMesh &a, const shape::PlacedMesh &b, const OpTable &table)
{
  if (!same_bytes(a.positions, b.positions)) {
    return "positions";
  }
  if (!same_bytes(a.normals, b.normals)) {
    return "normals";
  }
  if (!same_bytes(a.indices, b.indices)) {
    return "indices";
  }
  if (!same_parts(a, b)) {
    return "parts";
  }
  if (!same_names(a.materials, b.materials)) {
    return "materials";
  }
  if (a.faces != b.faces || a.skipped != b.skipped || a.wires != b.wires || a.kinds_with_rooms != b.kinds_with_rooms) {
    return "counts";
  }
  if (memcmp(a.lo, b.lo, sizeof a.lo) != 0 || memcmp(a.hi, b.hi, sizeof a.hi) != 0) {
    return "bounds";
  }
  if (a.placements.size() != b.placements.size()) {
    return "the number of placements";
  }
  const TypeFns &body = table.type(table.find_type(shape::kBodyType))->fns;
  const auto content = [&](const ObjectPtr &object) {
    Hasher128 h(ident::tag::TestOnly);
    body.hash(*object, h);
    return h.finish();
  };
  std::map<std::pair<const Object *, const Object *>, bool> compared;
  for (size_t i = 0; i < a.placements.size(); i++) {
    const auto &p = a.placements[i], &q = b.placements[i];
    if (!(p.id == q.id) || p.first_face != q.first_face || memcmp(&p.matrix, &q.matrix, sizeof p.matrix) != 0 ||
        p.scale != q.scale || !(p.material == q.material))
    {
      return "placements";
    }
    const auto [known, is_new] = compared.insert({{p.body.get(), q.body.get()}, true});
    if (is_new && p.body.get() != q.body.get()) {
      known->second = content(p.body) == content(q.body);
    }
    if (!known->second) {
      return "bodies";
    }
  }
  if (a.copies.size() != b.copies.size() || a.kinds.size() != b.kinds.size()) {
    return "the number of copies";
  }
  for (size_t i = 0; i < a.copies.size(); i++) {
    const shape::BodyCopy &c = a.copies[i], &d = b.copies[i];
    if (c.placement != d.placement || c.kind != d.kind || !(c.key == d.key)) {
      return "copies";
    }
  }
  for (size_t i = 0; i < a.kinds.size(); i++) {
    const shape::BodyMesh &m = *a.kinds[i].mesh, &n = *b.kinds[i].mesh;
    if (!(m.key == n.key) || !same_bytes(m.positions, n.positions) || !same_bytes(m.normals, n.normals) ||
        !same_bytes(m.indices, n.indices) || !same_parts(m, n) || !same_names(m.materials, n.materials) ||
        m.skipped != n.skipped || !(a.kinds[i].material == b.kinds[i].material))
    {
      return "kinds";
    }
  }
  return "";
}

} // namespace ubertopo::test
