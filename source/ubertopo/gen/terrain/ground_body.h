#pragma once

/* The body of a tile of ground: what terrain.body makes, and how a later op recognises one (corridor.place, plan
 * 2026-12-25-terrain-and-road, stage 5).
 *
 * The top is a grid of blocks, square faces on the terrain's surface. The builder closes the body with four flat sides
 * and a flat bottom, and marks the whole interior as one solid space. Lengths are in steps. */

#include "ubertopo/gen/terrain/terrain.h"
#include "ubertopo/shape/body/body.h"

namespace ubertopo::terrain {

/** The classes of the faces, sorted as a body has them. */
inline constexpr const char *kBlockClass = "terrain";
inline constexpr const char *kBottomClass = "terrain_bottom";
inline constexpr const char *kSideClass = "terrain_side";

/** The sides by number. Their lower corners are the corners `side` and `side + 1` of the bottom, which go
 * counterclockwise seen from above and start in the south-west. */
enum TileSide : int { kSouth, kEast, kNorth, kWest };
inline constexpr int kSides = 4;

/** The ids of the elements, for ground_parts(). An op makes them from numbers and names, so they don't depend on the
 * heights. */
class GroundIds {
public:
  virtual ~GroundIds() = default;
  /** Rows and columns count from the south-west corner. */
  virtual ident::PersistentId block(int row, int column) = 0;
  /** A corner of blocks. */
  virtual ident::PersistentId corner(int row, int column) = 0;
  virtual ident::PersistentId side(int side) = 0;
  /** A corner of the bottom. */
  virtual ident::PersistentId low_corner(int side) = 0;
  virtual ident::PersistentId bottom() = 0;
  virtual ident::PersistentId space() = 0;
};

struct GroundSpec {
  /** The size of a block, in gaps between samples. */
  int block = 10;
  /** Of the blocks, and of the sides and the bottom. */
  string material, earth;
  /** From the lowest sample to the bottom, in metres. */
  double depth = 20;
};

/** Counts the blocks of a tile. Returns false, with a reason, if the tile
 * doesn't divide into a whole number of blocks. */
bool count_blocks(const Terrain &terrain, int64_t block, int &rows, int &columns, string &why);

/** The parts of the body. The faces are the blocks row by row, then the sides, then the bottom. False, with a reason,
 * if the bottom would be too deep, or if the surface can go below it. */
bool ground_parts(const Terrain &terrain, const GroundSpec &spec, GroundIds &ids, shape::BodyParts &out, string &why);

/** Appends the corners of a side to @p corners: its two lower ones, then @p upper, which has the corners at its upper
 * edge in the direction of the bottom's corners. */
void append_side(int side, const uint32_t (&low)[kSides], const Vector<uint32_t> &upper, Vector<uint32_t> &corners);

/** What a body of terrain.body is made of. The numbers are places in the parts that it was read from. */
struct GroundFaces {
  Vector<uint32_t> blocks;
  uint32_t sides[kSides] = {}, bottom = 0;
  /** The corners of the bottom, in the order of TileSide. */
  uint32_t low[kSides] = {};
  /** The entry of the surface that all blocks are on. */
  litestl::attr::PoolRef surface;
  ident::PersistentId space;
};

/** Finds them in the parts of a body (shape::parts_of()). It goes by classes, surfaces and places, and not by ids, so
 * a body whose ids were changed is recognised too. False, with a reason that goes on after the name of an input, if
 * terrain.body doesn't make such a body, or if it is one of another terrain. */
bool find_ground_faces(const shape::BodyParts &parts, const Terrain &terrain, GroundFaces &out, string &why);

} // namespace ubertopo::terrain
