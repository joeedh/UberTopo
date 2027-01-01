#pragma once

/* The corners of a road, and the edges and curves between them, for corridor.place. The faces of it are in
 * place_corridor.cc. */

#include "ubertopo/gen/road/place/place_corridor.h"

namespace ubertopo::road {

/** An edge as a face goes along it: the corner where it starts, and its line on the face's surface. */
struct Step {
  uint32_t vertex = 0;
  curves::attr::PoolRef line;
};

/** Adds vertices, edges and geometry to the parts of a body. */
class RoadNet {
public:
  RoadNet(const Corridor &corridor, PlaceIds &ids, shape::BodyParts &parts) : c_(corridor), ids_(ids), parts_(parts) {}

  /** False, with a reason, if a curve can't be made. */
  bool build(string &why);

  /** From the edge of the tile to the first station, and so on. A gap is one of them, but there is nothing between its
   * corners. */
  int pieces() const
  {
    return int(c_.stations.size()) + 1;
  }
  /** The station where a piece begins. The first one has the name of the edge of the tile. */
  const Station &begin_of(int piece) const
  {
    return piece == 0 ? start_ : c_.stations[piece - 1];
  }
  const CorridorCurves &curves() const
  {
    return curves_;
  }
  /** Where a border enters the tile (0) and where it leaves (1). */
  uint32_t end_of(int border, int end) const
  {
    return ends_[end][border];
  }
  /** The corner of a border where a piece begins. */
  uint32_t corner_at(int border, int piece) const
  {
    return corners_[border][piece][0];
  }
  /** What ids and messages call a border, such as `lane walk` or `foot left`. */
  string border_name(int border) const;
  /** Goes round a piece of a strip counterclockwise. */
  void round_piece(int piece, int strip, Vector<Step> &out) const;
  /** Along a border, without the last corner. The lines are those of the surfaces beside it. */
  void along(int border, int piece, bool forward, Vector<Step> &out) const;
  /** The road's outline: both feet as straight pieces that are at most 5 cm away, and the cuts. */
  bool outline(Vector<OutlinePiece> &out) const;

private:
  /** A part of a piece that ends at number / of. `of` is a power of 2, and the number is odd, so the name of a corner
   * there doesn't depend on how often other parts are halved. */
  struct Split {
    int64_t number = 0, of = 1;
  };
  string border_key(int border, std::string_view &what) const;
  bool add_vertex(const PlaceName &name, double x, double y, double z, uint32_t &out);
  bool add_cuts(string &why);
  bool bends(int piece, double from, double to) const;
  void split(int piece, int depth, int64_t number, Vector<Split> &out) const;
  double place_on(int border, int piece, double part) const;
  double begin_at(int border, int piece) const;
  bool add_corners(string &why);
  void add_edges();

  const Corridor &c_;
  PlaceIds &ids_;
  shape::BodyParts &parts_;
  Station start_;
  CorridorCurves curves_;
  Vector<litestl::util::UniquePtr<curves::Curve3>> lines_;
  /* by border */
  Vector<uint32_t> ends_[2];
  /* by strip, from the right to the left */
  Vector<Vector<uint32_t>> cuts_[2];
  Vector<Vector<curves::attr::PoolRef>> cut_lines_[2];
  /* by piece: where it is split. The same for all borders, so that the straight lines between the corners of narrow
   * strips don't cross */
  Vector<Vector<Split>> splits_;
  /* by border, then by piece: the corners from its beginning to its end, both included */
  Vector<Vector<Vector<uint32_t>>> corners_;
  /* by station, then by strip: the straight line across, from the right to the left and back */
  Vector<Vector<curves::attr::PoolRef>> across_[2];
};

} // namespace ubertopo::road
