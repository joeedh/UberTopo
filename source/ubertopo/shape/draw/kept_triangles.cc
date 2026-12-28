#include "ubertopo/shape/draw/kept_triangles.h"

#include "ubertopo/shape/draw/tessellated_body.h"

namespace ubertopo::shape {

std::shared_ptr<const TessellatedBody> KeptTriangles::take(const proc::Object *body)
{
  const Entry *entry = bodies_.lookup_ptr(body);
  taken_ += entry != nullptr;
  return entry ? entry->triangles : nullptr;
}

void KeptTriangles::add(const proc::ObjectPtr &body, const std::shared_ptr<const TessellatedBody> &triangles)
{
  if (triangles->mesh.indices >= 3 * uint64_t(least_) && !has(body.get())) {
    bodies_.add(body.get(), Entry{body, triangles});
  }
}

void KeptTriangles::keep_only(std::span<const PlacedMesh *const> shown)
{
  if (bodies_.size() == 0) {
    return;
  }
  litestl::util::Map<const proc::Object *, Entry> left;
  for (const PlacedMesh *mesh : shown) {
    const proc::Object *last = nullptr; /* neighbours are often the same */
    size_t next = 0;
    for (size_t i = 0; i < mesh->placements.size(); i++) {
      if (next < mesh->copies.size() && mesh->copies[next].placement == i) {
        next++;
        continue;
      }
      const proc::Object *body = mesh->placements[i].body.get();
      if (body == last) {
        continue;
      }
      last = body;
      const Entry *entry = bodies_.lookup_ptr(body);
      if (entry && !left.lookup_ptr(body)) {
        left.add(body, *entry);
      }
    }
  }
  bodies_ = std::move(left);
}

int64_t KeptTriangles::bytes() const
{
  int64_t sum = 0;
  for (const auto &entry : bodies_) {
    sum += entry.value.triangles->bytes();
  }
  return sum;
}

} // namespace ubertopo::shape
