#include "ubertopo/shape/draw/body_copies.h"

#include <cmath>

namespace ubertopo::shape {

int64_t BodyCopyList::bytes() const
{
  int64_t sum = int64_t(sizeof(*this)) + int64_t(transforms.size() * sizeof(float) + kind.size() * sizeof(uint32_t) +
                                                 keys.size() * sizeof(ident::PersistentId));
  for (const BodyKind &k : kinds) {
    sum += int64_t(sizeof(k) + k.material.size());
  }
  return sum;
}

static ident::PersistentId content_of(const BodyCopyList &list)
{
  ident::Hasher128 h(ident::tag::ProcValue);
  h.str("body copies").u64(list.kinds.size()).u64(list.count());
  for (const double v : list.origin) {
    h.f64_canonical(v);
  }
  for (const BodyKind &k : list.kinds) {
    h.h128(k.mesh->key).str(std::string_view(k.material.c_str(), k.material.size()));
  }
  for (size_t i = 0; i < list.count(); i++) {
    h.h128(list.keys[i]).u32(list.kind[i]);
  }
  for (const float v : list.transforms) {
    h.f64_canonical(v);
  }
  return h.finish();
}

bool build_body_copies(const PlacedMesh &mesh, const double *origin, BodyCopyList &out, string &why)
{
  out = BodyCopyList();
  const size_t count = mesh.copies.size();
  if (count == 0) {
    return true;
  }
  spatial::Box at;
  for (const BodyCopy &c : mesh.copies) {
    const proc::FrameMatrix &m = mesh.placements[c.placement].matrix;
    const double p[3] = {m.m[0][3], m.m[1][3], m.m[2][3]};
    at.add(p);
  }
  for (int c = 0; c < 3; c++) {
    out.origin[c] = origin ? origin[c] : std::floor(at.lo[c] / 2 + at.hi[c] / 2) + 0.0; /* no -0 */
  }
  out.transforms.reserve_exact(12 * count);
  out.kind.reserve_exact(count);
  out.keys.reserve_exact(count);
  bool finite = true;
  for (const BodyCopy &c : mesh.copies) {
    const proc::FrameMatrix &m = mesh.placements[c.placement].matrix;
    for (int row = 0; row < 3; row++) {
      for (int i = 0; i < 3; i++) {
        out.transforms.append(float(m.m[row][i]));
      }
      /* The body reaches at most 2 km times its size from here, so 200 km. Numbers close to the largest float are much
       * farther apart than that, so it changes nothing in what is finite. */
      const float place = float(m.m[row][3] - out.origin[row]);
      finite = finite && std::isfinite(place) && std::isfinite(float(m.m[row][3]));
      out.transforms.append(place);
    }
    out.kind.append(c.kind);
    out.keys.append(c.key);
  }
  if (!finite) {
    out = BodyCopyList();
    why = "a copy of a body is too far away: its coordinates don't fit into a float";
    return false;
  }
  for (const BodyKind &k : mesh.kinds) {
    out.kinds.append(k);
  }
  out.content = content_of(out);
  return true;
}

} // namespace ubertopo::shape
