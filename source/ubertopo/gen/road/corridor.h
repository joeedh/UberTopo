#pragma once

/* The value type `corridor`: a road that is fitted to a terrain, before it has faces (docs/design/
 * procedural-terrain.md; plan 2026-12-25-terrain-and-road, stage 5). corridor.fit makes it, and corridor.place will
 * make the faces, without fitting anything again.
 *
 * Everything is in steps of 2^-13 m, in the space of the tile: coordinates, places along the road (s), offsets from its
 * line (t, positive to the left) and heights. The road is a row of strips from the right to the left: the right slope,
 * the lanes, and the left slope. Between two strips there is a border, and the feet of the slopes are the first and the
 * last one. */

#include "ubertopo/curves/cesaro.h"
#include "ubertopo/gen/road/road_build.h"
#include "ubertopo/gen/road/lanes.h"
#include "ubertopo/gen/terrain/terrain.h"

namespace ubertopo::road {

inline constexpr const char *kCorridorType = "corridor";

/** The largest distance of an edge from the surfaces of its faces: 2^-6 m, 16 mm. */
inline constexpr double kMostTolerance = 0x1p7;

struct Border {
  /** Over s. The domain is the same for all borders, and larger than the part in the tile. */
  curves::Fn1D offset, height;
  /** Where it crosses the edge of the tile. The point there is on the edge once it is rounded to whole steps. */
  double enter = 0, leave = 0;
};

/** Of a strip that isn't a slope. */
struct StripLane {
  string key, lane_class, material;
};

/** A place where all strips are cut, straight across the road. */
struct Station {
  /** What its key belongs to. The numbers are part of saved corridors and of ids. */
  enum class Kind : uint8_t {
    /** It is before the middle of the first bend, and has no key. */
    Start = 0,
    /** The key is that of the last bend whose middle is before it. The middle itself has the number 0. */
    Bend = 1,
    /** It is an end of the gap with this key: number 0 where the gap begins, and 1 where the road goes on. */
    Gap = 2,
  };
  /** The name is the kind, the key and the number, so a bend may have any key.
   *
   * The first piece of the road begins at the edge of the tile and not at a station. Its name is that of a station with
   * the kind Start and the number 0, which never exists. */
  Kind kind = Kind::Start;
  string key;
  int number = 0;
  double at = 0;

  bool begins_gap() const
  {
    return kind == Kind::Gap && number == 0;
  }
};

/** A stretch of the road that is left out, such as for a bridge. Its ends are stations. */
struct Gap {
  string key;
  /** Along the line, in steps. */
  double from = 0, to = 0;

  /** Whether the stretch from @p a to @p b is in it. */
  bool holds(double a, double b) const
  {
    return a >= from && b <= to;
  }
};
/** The least length of a gap, and the least length of the road beside it: up to the next gap, or to where the edge of
 * the tile first cuts the road. In metres. */
inline constexpr double kLeastGapLength = 0.5, kLeastRoadBesideGap = 1;
/** Whether a length in steps is at least that many metres. Metres as an input can't always be exact, so a little less
 * is enough. */
inline bool is_long_enough(double steps, double metres)
{
  return steps >= metres * terrain::kSteps - 0x1p-10;
}

/** A corner of the road on the edge of the tile. */
struct CutPoint {
  /** Whole steps. */
  double x = 0, y = 0, z = 0;
  /** The same place on the surface of the strip. */
  double s = 0, t = 0;
};

/** Where the edge of the tile cuts a strip: straight pieces that lie on it. */
struct Cut {
  /** From the strip's right border to its left one. */
  Vector<CutPoint> points;
  /** Of each piece: how far it is from the surface at most, if its line there is the straight one between the two
   * points in (s, t). */
  Vector<double> tolerances;
};

/** The value. Only fit_corridor() and the reading of a saved one make it. It has no ids. */
class Corridor : public proc::Object {
public:
  /** The curve in plan, and more of it at both ends. */
  curves::Cesaro2 line;
  /** Where the curve that corridor.fit got begins on it. */
  double begin = 0;
  /** From the right to the left. */
  Vector<Border> borders;
  /** The border along the curve itself. */
  int middle = 0;
  /** Of the strips between the slopes, from the right to the left. */
  Vector<StripLane> lanes;
  string slope_material;
  /** In their order along the road. The two of a gap follow each other. */
  Vector<Station> stations;
  /** Of the walls at the ends of the gaps. Empty if there are no gaps. */
  string wall_material;
  /** By RoadSide. Holds, for the foot between two stations, the largest distance between the foot and the ground. The
   * first piece begins where the foot enters the tile, and the last one ends where the foot leaves the tile. In a gap
   * there is no foot on the ground, and the number is 0. The borders of the slopes go on there: their width changes
   * smoothly from one end to the other. */
  Vector<double> foot_tolerances[kSides];
  /** By strip, where the road enters the tile (0) and where it leaves (1). */
  Vector<Cut> cuts[2];
  /** In metres, between the outer edge of the road and the foot at the same place along the road, but not in gaps. 0 if
   * there is none. */
  double deepest_cut = 0, highest_fill = 0;
  /** The hash of the terrain. */
  proc::Hash128 terrain;

  int strips() const
  {
    return int(borders.size()) - 1;
  }
  bool is_slope(int strip) const
  {
    return strip == 0 || strip == strips() - 1;
  }
  /** The border at the foot of a slope, and the one at the road's edge. */
  int foot(int side) const
  {
    return side == kLeft ? int(borders.size()) - 1 : 0;
  }
  int edge(int side) const
  {
    return side == kLeft ? int(borders.size()) - 2 : 1;
  }
  /** Whether a piece is a gap. Piece 0 begins at the edge of the tile, and piece i at the station i - 1. */
  bool is_open(int piece) const
  {
    return piece > 0 && stations[piece - 1].begins_gap();
  }
  bool has_gaps() const;
  /** In their order along the road. */
  Vector<Gap> gaps() const;
  /** The distance along the curve from its first point, in metres. */
  double distance(double s) const
  {
    return (s - begin) * 0x1p-13;
  }
};

/** The curves and surfaces of a corridor as entries of a store, for a body or for calculations. */
struct CorridorCurves {
  /** The line, the surface of all lanes, and those of the slopes by RoadSide. */
  curves::attr::PoolRef line, road, slopes[kSides];
  /** By border: the curve in space, and the same line on the surfaces beside it. */
  Vector<curves::attr::PoolRef> borders, lines;

  curves::attr::PoolRef surface(const Corridor &road_of, int strip) const
  {
    return strip == 0 ? slopes[kRight] : strip == road_of.strips() - 1 ? slopes[kLeft] : road;
  }
  /** The part of its surface that a strip is. */
  static int piece(const Corridor &road_of, int strip)
  {
    return road_of.is_slope(strip) ? 0 : strip - 1;
  }
};

/** Adds them to a store that curves::register_pools() has prepared. Equal corridors give equal entries. Null, or a
 * reason: only lanes or slopes that fold over themselves in a bend can be one. */
const char *add_curves(const Corridor &corridor, curves::attr::PoolStore &store, CorridorCurves &out);

proc::TypeFns corridor_fns();

} // namespace ubertopo::road
