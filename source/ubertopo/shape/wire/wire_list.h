#pragma once

/* The wires that a host shows, as copies of a few tubes (docs/plans/2026-12-26-wires-as-copies.md, "Tubes and copies").
 *
 * - The arrays are laid out as coredcc's InstanceList has them, so that a block can hand them on. coredcc isn't known
 *   here.
 * - The triangles aren't in the list. make_tube() gives those of a tube when they are needed.
 * - A mirrored placement gives a transform with a negative determinant. Who draws or picks it has to turn the triangles
 *   round. A flat placement gives a flat copy. */

#include "ubertopo/shape/draw/placed_mesh.h"
#include "ubertopo/shape/wire/wire_tube.h"

#include <span>

namespace ubertopo::shape {

struct WireList {
  struct Tube {
    TubeShape shape;
    /** tube_key(shape). No two tubes of a list have the same one. */
    ident::PersistentId key;
    /** Exactly around the tube's own vertices. */
    spatial::Box box;
  };
  Vector<Tube> tubes;
  /** The names that copies have, each once. */
  Vector<string> materials;

  /** Added to the position of every copy. Near the middle of all copies, and in whole metres. */
  double origin[3] = {0, 0, 0};
  /** By copy: three rows of four numbers. The last of each row is the position. They take the tube's points to the
   * metres of the PlacedMesh, less the origin. */
  Vector<float> transforms;
  /** By copy: a place in `tubes`. */
  Vector<uint32_t> tube;
  /** By copy: names the wire, also after another run. All are different. It depends on the ids of the placement and of
   * the wire, and on how many copies with the same two ids come before it. */
  Vector<ident::PersistentId> keys;
  /** By copy: a place in `materials`, or -1 if neither the wire nor its placement states a material. */
  Vector<int32_t> material;

  /** Around all copies, in the metres of the PlacedMesh. Empty if there are none. */
  spatial::Box box;
  /** A hash of all that is above. Two lists with the same one can stand for each other. */
  ident::PersistentId content;

  size_t count() const
  {
    return tube.size();
  }
  /** The memory it keeps. */
  int64_t bytes() const;
};

/** The most copies that coredcc takes from a block. */
inline constexpr uint64_t kMostWires = uint64_t(1) << 22;

/** Lists the wires of @p placements: those of a PlacedMesh, in which a body that was given twice is only once. So there
 * are as many copies as PlacedMesh::wires says. They are in the order of the placements.
 *
 * False, with a reason and an empty list, if there are more than @p most wires, or if one doesn't fit into floats. */
bool build_wire_list(std::span<const PlacedMesh::Placement> placements, uint64_t most, WireList &out, string &why);

} // namespace ubertopo::shape
