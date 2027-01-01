#pragma once

/** \file
 * The wires that the block `ubertopo.Generated` shows, as copies of a few tubes: what its RenderInstances gives, and
 * what finds a wire for a pick (docs/plans/2026-12-26-wires-as-copies.md; docs/design/procedural-generated-block.md,
 * "Wires").
 */

#include "ubertopo/shape/wire/wire_list.h"

#include "coredcc/scene/instance_index.h"
#include "coredcc/scene/pick.h"
#include "coredcc/scene/render_instances.h"

namespace ubertopo::dcc {

/**
 * A list of wires that is shown, frozen.
 *
 * - A wire's *place* is its index in the list. It is PickHit::instance, and what a region gives. After another run the
 *   same place can be another wire; its key stays.
 * - No triangles are kept. Those of a tube are made when a renderer asks for them, or when a pick comes near one of its
 *   wires.
 * - The first pick builds the search structure for wires. A GeneratedWires therefore modifies itself when queried,
 *   although callers cannot observe the change. Use a GeneratedWires only on the document's thread, as coredcc uses
 *   a Spatial.
 */
class GeneratedWires {
public:
  explicit GeneratedWires(shape::WireList list);
  GeneratedWires(const GeneratedWires &) = delete;
  GeneratedWires &operator=(const GeneratedWires &) = delete;

  const shape::WireList &list() const
  {
    return list_;
  }

  /** Around all wires, for Spatial::localBounds. It contains the box that coredcc finds for each. */
  const coredcc::Box3d &bounds() const
  {
    return bounds_;
  }

  /* for RenderInstances */
  void read(coredcc::InstanceList &out) const;
  coredcc::Status fill(int32_t prototype, coredcc::GeometrySink &sink) const;
  /** 0 if there is no such place. */
  coredcc::Hash128 key(int32_t place) const;

  /** For Spatial::pick, after the block's own shapes: wires that those hide aren't looked at. A wire is hit as a face:
   * the domain is Face, the element 0, and the instance its place. */
  void pick(const coredcc::PickQuery &query, coredcc::PickSink &sink) const;
  /** For Spatial::elementsInRegion: the places of the wires with a point in the region, ascending. It tests the
   * triangles themselves. */
  proc::Vector<int32_t> in_region(const coredcc::RegionQuery &query) const;

  /** An estimate of the memory, with what was made for picks. */
  int64_t bytes() const;

private:
  void build() const;
  const shape::TubeMesh &tube(uint32_t prototype) const;

  shape::WireList list_;
  coredcc::Box3d bounds_;
  mutable bool built_ = false;
  mutable coredcc::InstanceIndex index_;
  /** The tube that was made last. Wires that are next to each other in the list often have the same one. */
  mutable shape::TubeMesh tube_;
  mutable uint32_t made_ = UINT32_MAX;
};

} // namespace ubertopo::dcc
