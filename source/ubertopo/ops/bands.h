#pragma once

/** \file
 * A finished mesh cut into bands by parallel cuts (plan
 * docs/plans/2026-12-27-mesh-bands.md). A shape can only bend where it has
 * corners, and a finished box has them only at its ends. */

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "litestl/util/vector.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/ops/triangulate.h"
#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::ops {

/** The most cuts that one call makes. */
inline constexpr uint32_t kMostCuts = 1000;

/** Where the cuts go. Distances are measured along the direction from the
 * mesh's origin, in the mesh's own coordinates: x for the direction (1, 0, 0). */
struct BandCuts {
  /** The direction in which the bands follow each other; the cuts are square to it. Its length doesn't matter. */
  double along[3] = {0, 0, 0};
  /** The number of bands of equal width between @p from and @p to, or 0 with @p at. */
  uint32_t count = 0;
  /** Without them, the ends of the faces. There are cuts at both, except at the ends of the faces. */
  std::optional<double> from, to;
  /** Or the places of the cuts, in any order. */
  std::vector<double> at;
};

/** What the cuts made, and the refusal if there was one: then the lists are empty. */
struct CutBandsResult {
  /** The pieces, as triangulate() gives its triangles: `face_ids` and
   * `source_ids` in the order of the faces given, and for each face from its
   * lowest band to its highest, `rows` for name_sources(), and the `issue`. A
   * face that no cut crossed isn't listed. */
  TriangulateResult pieces;
  /** The new corners. */
  litestl::util::Vector<ident::PersistentId> vert_ids;
  /** How many cuts met a face, also where it had corners already. */
  uint32_t cuts = 0;
  /** The two ends of the faces along the direction. Set in a refusal too, once it is known. */
  double reach[2] = {0, 0};
  /** For a refusal of the cuts themselves (the issue's code is BadArgument): what is wrong, with the numbers. */
  std::string message;
};

/**
 * Cuts @p faces along parallel planes, in one transaction, all or nothing. The
 * shape doesn't change: every edge that a cut crosses gets a corner there, and
 * every face is divided.
 *
 * - Holes are gone through. Where a cut only touches a hole at one corner, the
 *   face is divided once more, from another corner of the hole.
 * - A corner closer to a cut than a millionth of a band's width, or than 16
 *   rounding steps, is used as it is. So the same call again changes nothing.
 * - Along an axis the new corners have exactly the coordinate asked for.
 * - An edge that a face shares with one that isn't in the list gets the corners
 *   too; the other face isn't divided.
 * - Vertices and uncut edges and faces keep their keys. Values are copied to the
 *   pieces of faces and edges, and interpolated at the new corners. New edges
 *   have default values.
 * - The new ids come from the old ones and the places of the cuts, so they are
 *   the same for any order of the list.
 *
 * Refused, with nothing changed:
 * - BadArgument with a message: cuts that can't be made or that meet nothing. Also a face given twice, or no faces;
 * - DeadElement: a face that isn't live;
 * - SurfacedFace, CurvedEdge, NonPlanarFace: a face that a cut crosses has a
 *   curved surface or a curved edge, or is bent;
 * - InclusionOnChord, EdgeExists: a point or a wire that lies on a cut;
 * - NotOnEdge: float or quantized coordinates that can't hold a new corner;
 * - whatever the validation finds.
 */
template <geom::CoordType C>
topo::EditCode cut_bands(topo::Editor<C> &ed, std::span<const topo::FaceRef> faces, const BandCuts &cuts,
                         CutBandsResult &out);

extern template topo::EditCode cut_bands<double>(topo::Editor<double> &, std::span<const topo::FaceRef>,
                                                 const BandCuts &, CutBandsResult &);
extern template topo::EditCode cut_bands<float>(topo::Editor<float> &, std::span<const topo::FaceRef>,
                                                const BandCuts &, CutBandsResult &);
extern template topo::EditCode cut_bands<geom::Lattice>(topo::Editor<geom::Lattice> &, std::span<const topo::FaceRef>,
                                                        const BandCuts &, CutBandsResult &);

} // namespace ubertopo::ops
