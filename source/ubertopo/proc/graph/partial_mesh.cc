#include "ubertopo/proc/graph/partial_mesh.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::proc {

bool PartialMesh::sound() const
{
  const size_t count = triangle_count();
  return count > 0 && corners.size() == 3 * count && part.size() == count && faulty.size() == count &&
         std::all_of(corners.begin(), corners.end(), [&](uint32_t v) { return v < vertices.size(); }) &&
         std::all_of(part.begin(), part.end(), [&](int32_t p) { return p >= 0 && size_t(p) < parts.size(); }) &&
         std::all_of(vertices.begin(), vertices.end(), [](const Point &p) {
           return std::isfinite(p.at[0]) && std::isfinite(p.at[1]) && std::isfinite(p.at[2]);
         });
}

Hash128 PartialMesh::content_hash() const
{
  ident::Hasher128 h(ident::tag::ProcValue);
  const auto add = [&](const auto &list) {
    h.u64(list.size()).raw_bytes(list.data(), list.size() * sizeof(list[0]));
  };
  h.str("partial mesh");
  add(vertices);
  add(corners);
  add(part);
  add(faulty);
  h.u64(parts.size());
  for (const Part &p : parts) {
    h.str(view(p.name)).str(view(p.material));
  }
  return h.str(view(shows)).finish();
}

int64_t PartialMesh::bytes() const
{
  int64_t sum = int64_t(sizeof(*this) + vertices.size() * sizeof(Point) + corners.size() * sizeof(uint32_t) +
                        part.size() * sizeof(int32_t) + faulty.size() + parts.size() * sizeof(Part) + shows.size());
  for (const Part &p : parts) {
    sum += int64_t(p.name.size() + p.material.size());
  }
  return sum;
}

} // namespace ubertopo::proc
