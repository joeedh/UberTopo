#pragma once

/* The body of terrain.body as corridor.place reads it, and the blocks that have to go for a road
 * (docs/plans/2026-12-25-terrain-and-road/ops.md). Everything is in steps. */

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/gen/road/fit/tile_edge.h"
#include "ubertopo/gen/terrain/ground_body.h"

namespace ubertopo::road {

struct Ground {
  shape::BodyParts parts;
  terrain::GroundFaces faces;
  /** By face: where its corners begin in `parts`. There is one more at the end. */
  Vector<uint32_t> first;
  /** The terrain that the body was made from: its surface, and the margin that the size of the bottom tells. */
  proc::ObjectPtr terrain;
  /** The upper edge of the tile goes from -half to half. */
  double half_x = 0, half_y = 0, bottom = 0;

  TileEdge edge() const
  {
    return TileEdge(half_x, half_y);
  }
  Place place(uint32_t vertex) const
  {
    const auto &p = parts.vertices[int(vertex)].at;
    return {double(p[0].raw), double(p[1].raw)};
  }
};

/** False, with a reason that goes on after the name of an input, if terrain.body doesn't make such a body. */
bool read_ground(const shape::Body &body, Ground &out, string &why);

/** A straight piece of the road's outline: of a foot, or of a cut at the edge of the tile. */
struct OutlinePiece {
  Place a, b;
};

/** The ground without the blocks at the road. */
struct OpenGround {
  /** By place in GroundFaces::blocks. */
  Vector<uint8_t> stays;
  /** The outline of the hole, counterclockwise, as places in BodyParts::vertices. */
  struct Corner {
    uint32_t vertex = 0;
    /** The edge to the next corner is one of the tile's edge. If not, a block stays on its other side. */
    bool at_edge = false;
  };
  Vector<Corner> ring;
};

/** Removes the blocks that the road's closed outline comes closer to than 10 m, in x or in y. Then those that are cut
 * off from the edge of the tile, which also removes blocks that lie in the road. Of two blocks that only touch at a
 * corner it removes one, as the ground beside the road would go through that corner twice.
 *
 * It finds neighbours by the edges that blocks share. False, with a reason, if the hole isn't in one piece. */
bool open_ground(const Ground &ground, const Vector<OutlinePiece> &outline, OpenGround &out, string &why);

} // namespace ubertopo::road
