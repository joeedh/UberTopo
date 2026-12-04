#pragma once

/* Copies the operands' attributes to a result (plan 2026-11-25-exact-booleans
 * §5). */

#include "ubertopo/csg/names.h"
#include "ubertopo/csg/provenance.h"
#include "ubertopo/topo/edit/propagate.h"

namespace ubertopo::csg {

/** Where the elements of a result are in its complex, and come from. */
struct ElementMap {
  std::span<const uint32_t> vert_of;   /* by point */
  std::span<const uint32_t> edge_of;   /* by result edge */
  std::span<const uint32_t> face_of;   /* by result face */
  std::span<const uint32_t> coedge_of; /* by corner (Provenance::corners): the coedge that starts there */
  std::span<const RegionSides> regions;
};

/** Each element from what it comes from, by the editor's events (topo/edit/
 * propagate.h) and @p rules:
 *  - faces, face sides and edges: a Split of the source face or edge, as
 *    parts that it is split into. An edge on several operand edges is a
 *    Merge of their parts (the default: CopyFirst when they are equal, else
 *    WeightedMean for floats, else CopyFirst, which takes the first source);
 *  - coedges: a corner that is a source corner is a Split of weight 1 from
 *    it; one on a source edge between two corners is an Interp of them; one
 *    from nothing (inside the source face) has the default;
 *  - vertices: from the operand's own vertex. Regions: from the first region
 *    with their label.
 * A rule's CustomMixFn runs on a scratch column that holds the sources. Merges
 * leave columns of refs as the first source has them. Columns are created for
 * the leaves that something comes from. BadOperand: one name with two types
 * (*bad_leaf: the later one). */
CsgCode copy_attributes(const Provenance &from, const NameSource &source, const ElementMap &map,
                        const topo::PropagationRules *rules, topo::Complex<geom::Lattice> &k,
                        uint32_t *bad_leaf = nullptr);

} // namespace ubertopo::csg
