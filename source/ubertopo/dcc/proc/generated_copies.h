#pragma once

/** \file
 * The copies that the block `ubertopo.Generated` shows: its wires (generated_wires.h), and after them the bodies that
 * are repeated, if the host asked for those (shape/body_mesh.h; docs/plans/2026-12-26-bodies-as-copies.md, section 3).
 * It is what the block's RenderInstances gives, and what finds a copy for a pick.
 */

#include "ubertopo/dcc/proc/generated_wires.h"
#include "ubertopo/shape/body_copies.h"
#include "ubertopo/shape/body_search.h"

#include "coredcc/scene/render_geometry.h"

#include <memory>

namespace ubertopo::dcc {

/** Writes triangles with normals, material numbers and Part::face as the attribute Face. After GeometrySink::begin. */
coredcc::Status write_faces(const shape::DrawnFaces &mesh, coredcc::GeometrySink &sink);

/**
 * A list of copies that is shown, frozen.
 *
 * - A copy's *place* is its index in the list. It is PickHit::instance, and what a region gives. After another run the
 *   same place can be another copy; its key stays.
 * - **It doesn't know which placement a copy is.** A block keeps an unchanged list when it gets another mesh, and there
 *   the placements can have moved. generated_copy() (generated_faces.h) asks the present mesh.
 * - What finds copies is made at the first pick. So this changes when it is asked, though nobody can see that. Use it
 *   only on the document's thread, as coredcc uses a Spatial.
 */
class GeneratedCopies {
public:
  /** @p wires can be null. If there are some, @p bodies has their origin. */
  GeneratedCopies(std::shared_ptr<const GeneratedWires> wires, shape::BodyCopyList bodies);
  GeneratedCopies(const GeneratedCopies &) = delete;
  GeneratedCopies &operator=(const GeneratedCopies &) = delete;

  /** Null if there are none. */
  const std::shared_ptr<const GeneratedWires> &wires() const
  {
    return wires_;
  }
  const shape::BodyCopyList &bodies() const
  {
    return bodies_;
  }
  size_t wire_count() const
  {
    return wires_ ? wires_->list().count() : 0;
  }
  size_t count() const
  {
    return wire_count() + bodies_.count();
  }
  /** Two lists with the same one can stand for each other. That of the wires if there are no bodies. */
  const ident::PersistentId &content() const
  {
    return content_;
  }
  /** Around all copies, for Spatial::localBounds. It contains the box that coredcc finds for each. */
  const coredcc::Box3d &bounds() const
  {
    return bounds_;
  }

  /* for RenderInstances */
  void read(coredcc::InstanceList &out) const;
  coredcc::Status fill(int32_t prototype, coredcc::GeometrySink &sink) const;
  /** 0 if there is no such place. */
  coredcc::Hash128 key(int32_t place) const;

  /** For Spatial::pick, after the block's own shapes: copies that those hide aren't looked at. The domain is Face and
   * the instance the place. The element is 0 for a wire, and the row of the face for a body. */
  void pick(const coredcc::PickQuery &query, coredcc::PickSink &sink) const;
  /** For Spatial::elementsInRegion: the places of the copies with a point in the region, ascending. It tests the
   * triangles themselves. */
  proc::Vector<int32_t> in_region(const coredcc::RegionQuery &query) const;

  /** An estimate of the memory, with what was made for picks. Meshes that @p shown has too aren't counted. */
  int64_t bytes(const shape::PlacedMesh &shown) const;

private:
  size_t tubes() const
  {
    return wires_ ? wires_->list().tubes.size() : 0;
  }
  void read_bodies(coredcc::InstanceList &out) const;
  void build() const;
  const shape::BodySearch &search(uint32_t kind) const;

  std::shared_ptr<const GeneratedWires> wires_;
  shape::BodyCopyList bodies_;
  ident::PersistentId content_;
  coredcc::Box3d bounds_;
  mutable bool built_ = false;
  /** All copies. The space of a body is in steps here, as a BodySearch has it. */
  mutable coredcc::InstanceIndex index_;
  /** By kind, null until a pick comes near one. */
  mutable proc::Vector<std::shared_ptr<const shape::BodySearch>> searches_;
};

} // namespace ubertopo::dcc
