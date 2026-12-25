#pragma once

/** \file
 * Picking of faces on the block `ubertopo.Generated` (docs/plans/2026-12-24-generated-output.md, section 5;
 * docs/design/procedural-generated-block.md, "Picking").
 *
 * A face has two names, and this file turns one into the other:
 *
 * - **Its number in the picture** (coredcc's vertex attribute Face, PlacedMesh::Part::face, and what a region gives):
 *   one number for each face of the block.
 * - **A hit** (PickHit): `instance` is the body's place in PlacedMesh::placements, and `element` the row of the face in
 *   that body. Two hits on two poles can have the same `element`.
 *
 * Both are only right for the mesh that they came from. After another run the same number can be another face.
 */

#include "ubertopo/shape/body_search.h"
#include "ubertopo/shape/placed_faces.h"
#include "ubertopo/shape/placed_mesh.h"

#include "coredcc/scene/instance_index.h"
#include "coredcc/scene/pick.h"

#include <memory>

namespace ubertopo::dcc {

/**
 * A mesh, with what finds its faces. Blocks that show the same mesh share one.
 *
 * - The search structures are made when somebody first picks: an index over the placements, and one structure for each
 *   different body. A slider that makes a new building in every frame doesn't pay for them.
 * - The same goes for faces(), a small list that finds a face by its ids. Whoever only picks doesn't make it.
 * - So it changes when it is asked for the first time, though nobody can see that. Use it only on the document's
 *   thread, as coredcc uses a Spatial.
 */
class GeneratedPicking {
public:
  /** @p mesh isn't null. */
  explicit GeneratedPicking(std::unique_ptr<const shape::PlacedMesh> mesh) : mesh_(std::move(mesh)) {}
  GeneratedPicking(const GeneratedPicking &) = delete;
  GeneratedPicking &operator=(const GeneratedPicking &) = delete;

  const shape::PlacedMesh &mesh() const
  {
    return *mesh_;
  }
  /** For Spatial::pick. Faces are hit from both sides, as those of a complex are. */
  void pick(const coredcc::PickQuery &query, coredcc::PickSink &sink) const;
  /** For Spatial::elementsInRegion: the numbers in the picture of the faces with a point in the region, ascending. It
   * tests the triangles themselves. */
  proc::Vector<int32_t> faces_in(const coredcc::RegionQuery &query) const;

  /** Finds a face of the mesh by the ids of its placement and its own. */
  const shape::PlacedFaces &faces() const;

  /** Whether somebody has picked. */
  bool built() const
  {
    return built_;
  }
  /** An estimate of the memory of what was made. 0 before anybody asked for anything. */
  int64_t bytes() const;

private:
  void build() const;

  std::unique_ptr<const shape::PlacedMesh> mesh_;
  mutable bool built_ = false;
  /** The places are those in PlacedMesh::placements, and the prototypes those in searches_. */
  mutable coredcc::InstanceIndex index_;
  mutable proc::Vector<shape::BodySearch, 1> searches_;
  mutable std::unique_ptr<const shape::PlacedFaces> faces_;
};

/** How a hit names a face. */
struct PickedFace {
  /** PickHit::instance and PickHit::element. Both -1 if there is no such face. */
  int32_t instance = -1, element = -1;

  bool operator==(const PickedFace &) const = default;
};

/** The number in the picture of the face that @p hit names. PlacedMesh::kNoFace if it isn't a hit on a face of
 * @p mesh, such as one on the bounds of an object. */
uint32_t picture_face(const shape::PlacedMesh &mesh, const coredcc::PickHit &hit);
/** The way back. PlacedMesh::face() gives the ids too. */
PickedFace picked_face(const shape::PlacedMesh &mesh, uint32_t number);

} // namespace ubertopo::dcc
