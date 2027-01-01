#pragma once

/* A fitted road put into a solid piece of ground: what corridor.place does (docs/design/procedural-terrain.md;
 * docs/plans/2026-12-25-terrain-and-road/ops.md, "corridor.place").
 *
 * - The blocks near the road go, and the pieces of lanes and slopes take their place. One face of ground on each side
 *   closes the opening between the foot of the slope and the blocks that stay.
 * - In a gap of the road nothing takes their place. A wall stands at each of its ends, and the ground beside the road
 *   is one face that goes through all gaps.
 * - All of it is one solid body. Its four sides are made again, as the road changes their upper edges. */

#include "ubertopo/gen/road/place/ground.h"

namespace ubertopo::road {

/** The class of the pieces of slopes. */
inline constexpr const char *kSlopeClass = "slope";
/** The class of the walls at the ends of a gap. */
inline constexpr const char *kWallClass = "abutment";
/** The key of the ground beside a road with gaps. Without gaps there are two faces, with the names of the sides. */
inline constexpr const char *kBesideKey = "beside";
/** The road has to stay so far above the bottom of the ground, in metres. */
inline constexpr double kLeastDepth = 1;

/** A place that ids are made from. An op adds what makes them its own (OpCall::make_id()). */
struct PlaceName {
  /** What it is, such as `lane` or `corner`. */
  std::string_view what;
  /** The station where the piece begins, or the null pointer. */
  const Station *station = nullptr;
  /** The key of a lane, or the name of a side. */
  std::string_view key;
  int64_t number = 0, of = 0;
};
class PlaceIds {
public:
  virtual ~PlaceIds() = default;
  virtual ident::PersistentId make(const PlaceName &name) = 0;
};

/** A face that corridor.place makes, for a table and for messages. */
struct PlacedFace {
  enum class Kind : uint8_t { Lane, Slope, Wall, Ground };
  Kind kind = Kind::Lane;
  ident::PersistentId id, draw_key;
  string face_class, material, key;
  /** The place of the station where it begins, counted along the road. A wall stands at that station. -1 for ground. */
  int number = -1;
  /** Where it begins, in metres from the curve's first point. */
  double distance = 0;
};

struct PlacedRoad {
  shape::BodyParts parts;
  /** Along the road, each piece from the right to the left. Then the walls in the same order. Then the ground on the
   * right side and on the left one, or that beside a road with gaps. */
  Vector<PlacedFace> faces;
  /** The index of the first of these faces in `parts.faces`, after the faces of the blocks that stay. The sides and the
   * bottom follow these faces. */
  int first_face = 0;
};

/** How many ids a road needs at most, without the corners that bends add. */
int64_t count_ids(const Corridor &corridor);

/** The parts of the body. @p ground is taken apart. False, with a reason, if the road goes too deep, or if something
 * doesn't fit together, which a corridor and a ground of the same terrain never have.
 *
 * The faces get a column `number` with PlacedFace::number. A column that a graph added to the ground has 0 or false on
 * the new faces. */
bool place_corridor(Ground ground, const Corridor &corridor, PlaceIds &ids, PlacedRoad &out, string &why);

/** Builds the body, and takes the parts of @p road. False, with a reason that names the pieces of the road or of the
 * ground, if they don't make a body. Which faces touch or cross is only looked for with the @p full check. That check
 * can also refuse a body that has been built. */
bool build_placed(PlacedRoad &road, bool full, shape::Body &out, string &why);

} // namespace ubertopo::road
