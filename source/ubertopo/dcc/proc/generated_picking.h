#pragma once

/** \file
 * Picking of faces on the block `ubertopo.Generated` (docs/plans/2026-12-24-generated-output.md, section 5;
 * docs/design/procedural-generated-block.md, "Picking").
 *
 * - A face has one number everywhere: in the picture (coredcc's vertex attribute Face, PlacedMesh::Part::face), in a
 *   hit (PickHit::element, with the instance -1), and in what a region gives.
 * - A hit with an instance is a copy: a wire, or a body that the host asked to have as copies (generated_copies.h).
 * - Bodies that are copies are found here too, with those in the mesh and in the same order. So a click names the same
 *   face whether a host asks for copies or not, also where faces of two bodies are at one place.
 * - A number is only right for the mesh that it came from. After another run it can be another face.
 */

#include "ubertopo/shape/draw/body_search.h"
#include "ubertopo/shape/draw/placed_faces.h"
#include "ubertopo/shape/draw/placed_mesh.h"

#include "coredcc/scene/instance_index.h"
#include "coredcc/scene/pick.h"

#include <memory>

namespace ubertopo::dcc {

/**
 * A mesh, with what finds its faces. Blocks that show the same mesh share one.
 *
 * - The search structures are made when somebody first picks: an index over the placements, and one structure for each
 *   different body. A slider that makes a new building in every frame doesn't pay for them.
 * - The same goes for faces(), a small list that finds a face by its ids. Picking alone never builds that list.
 * - A GeneratedPicking therefore modifies itself on first use, although callers cannot observe the change. Use a
 *   GeneratedPicking only on the document's thread, as coredcc uses a Spatial.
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
  /** For Spatial::pick. Faces are hit from both sides, as those of a complex are. The hit has no instance.
   *
   * - The element of a hit on the mesh is the face's number. Then this gives -1.
   * - The element of a hit on a copy is the face's row in the body. Then this gives the copy's place in
   *   PlacedMesh::copies, and the caller has to state the instance (Generated::pick).
   * - A hit on a partial result (PlacedMesh::partial()) has no domain and the element -1, like one on the bounds of an
   *   object: its triangles are found exactly, but they have no faces that could be named. That looks at every triangle,
   *   which takes some milliseconds for a million. */
  int32_t pick(const coredcc::PickQuery &query, coredcc::PickSink &sink) const;
  /** For Spatial::elementsInRegion: the numbers in the picture of the faces with a point in the region, ascending. It
   * tests the triangles themselves. Those of copies aren't given. For a partial result it is one -1 if a triangle has a
   * point there, so that a region can select the object. */
  proc::Vector<int32_t> faces_in(const coredcc::RegionQuery &query) const;
  /** The places in PlacedMesh::copies of those with a point in the region, ascending. */
  proc::Vector<int32_t> copies_in(const coredcc::RegionQuery &query) const;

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
  void pick_partial(const coredcc::PickQuery &query, coredcc::PickSink &sink) const;
  /** The rows of the faces of the body at @p placement that have a point in the region, ascending. */
  void rows_in(int32_t placement, const coredcc::RegionQuery &query, proc::Vector<uint32_t> &rows) const;

  std::unique_ptr<const shape::PlacedMesh> mesh_;
  mutable bool built_ = false;
  /** Its places are those of PlacedMesh::placements. Each has a prototype of its own with the same number, because
   * InstanceIndex::pick tells only the prototype. */
  mutable coredcc::InstanceIndex index_;
  /** By different body, and by placement: which of them. */
  mutable proc::Vector<shape::BodySearch, 1> searches_;
  mutable proc::Vector<uint32_t> search_of_;
  /** By different body. The mesh keeps the bodies. */
  mutable proc::Vector<shape::TurnedFaces> turned_;
  mutable std::unique_ptr<const shape::PlacedFaces> faces_;
};

/** How a hit names a face. */
struct PickedFace {
  /** PickHit::instance, which is -1 for a face of the mesh, and PickHit::element, which is -1 if there is no such
   * face. */
  int32_t instance = -1, element = -1;

  bool operator==(const PickedFace &) const = default;
};

/** The number in the picture of the face that @p hit names. PlacedMesh::kNoFace if it isn't a hit on a face of
 * @p mesh, such as one on a copy, or on the bounds of an object. generated_hit_face() (generated_faces.h) knows copies
 * too. */
uint32_t picture_face(const shape::PlacedMesh &mesh, const coredcc::PickHit &hit);
/** The way back, also only for a face that is in the arrays of @p mesh. PlacedMesh::face() gives the ids too. */
PickedFace picked_face(const shape::PlacedMesh &mesh, uint32_t number);

} // namespace ubertopo::dcc
