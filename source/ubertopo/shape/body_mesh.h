#pragma once

/* Bodies that a host draws as copies of one mesh, instead of having them all in a PlacedMesh
 * (docs/plans/2026-12-26-bodies-as-copies.md, section 2).
 *
 * - Bodies that are equal as drawn and have the same material from their placement are one *kind*. Equal as drawn means
 *   equal positions, normals, triangles, face rows and material names. The ids and the classes of the faces can differ,
 *   so what a face is has to come from the body that stands there, and never from the kind.
 * - A kind is *listed* if it is placed at least kCopyTimes times, has at least kCopyTriangles triangles, and encloses
 *   exactly one space, which nobody has stated to be empty. So rooms, open sheets and hollow bodies stay in the mesh.
 * - Nothing is listed unless the host asks for it (CopyRule). The rule depends only on the bodies, never on what was
 *   shown before. */

#include "ubertopo/shape/drawn_faces.h"
#include "ubertopo/spatial/box.h"

#include <memory>

namespace ubertopo::shape {

inline constexpr uint32_t kCopyTimes = 8;
inline constexpr uint32_t kCopyTriangles = 100;
/** The most copies in the list of a block, with its wires. It is what forgedcc takes in a whole scene. */
inline constexpr uint64_t kMostCopies = uint64_t(1) << 20;
/** Goes into the key of every BodyMesh. It has to change when an equal body gives another mesh. */
inline constexpr uint32_t kBodyMeshVersion = 1;

/** What a host asks for. */
struct CopyRule {
  bool on = false;
  /** Wires count too. A kind that would make the list longer stays in the mesh, in the order of the bodies. */
  uint64_t most = kMostCopies;
};

/** The triangles of one body, in its own metres. Their coordinates are exact. Frozen, and shared. */
struct BodyMesh : DrawnFaces {
  /** A hash of what it is made of. Equal keys mean equal meshes, in every document. No tube of a wire has one of
   * them. */
  ident::PersistentId key;
  /** By Part::material: the names that the faces have themselves, sorted, each once. The empty name stands for faces
   * without one, which get that of the placement. */
  Vector<string, 1> materials;
  /** Faces without triangles or without a normal. */
  uint32_t skipped = 0;
  /** Exactly around the vertices. */
  spatial::Box box;
  /** One of the bodies with these triangles, for a BodySearch. Its ids are only those of this one. */
  proc::ObjectPtr body;

  /** Without the body. */
  int64_t bytes() const;
};

/** Bodies that are drawn as copies. */
struct BodyKind {
  /** Not null. Kinds that differ only in the placement's material share it. */
  std::shared_ptr<const BodyMesh> mesh;
  /** PlacedBody::material. */
  string material;

  /** The name of the material that faces with this Part::material have. Can be empty. */
  const string &material_name(uint32_t number) const
  {
    return mesh->materials[number].size() > 0 ? mesh->materials[number] : material;
  }
};

/** A placed body that is a copy. */
struct BodyCopy {
  /** Places in PlacedMesh::placements and PlacedMesh::kinds. */
  uint32_t placement = 0, kind = 0;
  /** Names the copy, also after another run. All in a mesh are different. It depends on the ids of the placement and of
   * the output that shows it, and on how many copies with the same two come before it. Of outputs that show the same
   * placement the first one counts, as it is drawn once. */
  ident::PersistentId key;
};

} // namespace ubertopo::shape
