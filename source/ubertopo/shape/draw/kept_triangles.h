#pragma once

/* The triangles of large bodies, kept from one mesh to the next. When something else in a graph changes, the mesh is
 * made again, but most of its bodies are the ones that it had before
 * (docs/plans/2026-12-27-vegetation-stand-outcome/stage-9b-updates.md). */

#include "ubertopo/proc/value/object.h"

#include "litestl/util/map.h"

#include <memory>
#include <span>

namespace ubertopo::shape {

struct PlacedMesh;
struct TessellatedBody;

/**
 * Stores per-body triangle data so that later build_placed_mesh() calls can reuse the work.
 *
 * - **A body is the same if it is the same object in memory.** Nobody changes a value once it is made, and each entry
 *   holds its body. While the entry exists, no other body can occupy that address. An equal body that was made
 *   again is split into triangles again.
 * - An entry has what follows from the body alone (TessellatedBody). Places, sizes, names and copies are worked out for
 *   each mesh.
 * - Bodies with few triangles aren't kept, nor those that a mesh only has as copies.
 * - It is for one thread, as ObjectPtr is.
 */
class KeptTriangles {
public:
  /** A body with fewer triangles takes less than 1 ms. */
  static constexpr uint32_t kLeast = 2000;

  /** Bodies with fewer triangles than this won't be kept. For tests, as their bodies are small. */
  void set_least(uint32_t triangles)
  {
    least_ = triangles;
  }
  bool has(const proc::Object *body) const
  {
    return bodies_.lookup_ptr(body) != nullptr;
  }
  /** What there is of @p body, or null. */
  std::shared_ptr<const TessellatedBody> take(const proc::Object *body);
  /** How often take() had something. */
  int64_t taken() const
  {
    return taken_;
  }
  /** Does nothing for a body that has too few triangles, or that is there. */
  void add(const proc::ObjectPtr &body, const std::shared_ptr<const TessellatedBody> &triangles);
  /** Forgets every body that none of @p shown has in its arrays. */
  void keep_only(std::span<const PlacedMesh *const> shown);

  size_t size() const
  {
    return bodies_.size();
  }
  /** An estimate of the memory, without the bodies themselves. Those are in the meshes too. */
  int64_t bytes() const;

private:
  struct Entry {
    proc::ObjectPtr body;
    std::shared_ptr<const TessellatedBody> triangles;
  };
  litestl::util::Map<const proc::Object *, Entry> bodies_;
  uint32_t least_ = kLeast;
  int64_t taken_ = 0;
};

} // namespace ubertopo::shape
