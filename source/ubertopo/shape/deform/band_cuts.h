#pragma once

/* Cuts the faces of a shape into equal bands along an axis, so that it has corners where a twist or a bend needs them
 * (docs/plans/2026-12-29-graph-bending/ops.md). The cuts move no point; move_bands.h does the moving. */

#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/shape/faces/shape_maker.h"

#include "litestl/math/vector.h"

namespace ubertopo::shape {

using litestl::math::double3;

/** More bands than that are refused, as in ops/bands.h. */
inline constexpr int kMostBands = 1000;
/** A corner this close to a cut counts as being on it, so that no slivers arise there: 1 mm. */
inline constexpr double kOnCut = 8 * 0x1p-13;

inline constexpr double kRadians = 3.14159265358979323846 / 180;

/** Where a shape is cut, and by how much the parts turn. */
struct Bands {
  /** Its z direction is the direction along the shape. The bands begin at its position. */
  proc::Frame axis;
  /** Of all bands together, in metres. */
  double length = 1;
  int count = 1;
  /** From the beginning to the end. */
  double degrees = 0;

  /** The place of a cut along the axis. */
  double cut_at(int cut) const
  {
    return length * cut / count;
  }
  /** The level of a place at @p height along the axis, as BandCuts says: 2 k + 1 on the cut k or within kOnCut of it, and
   * 2 k between the cuts k - 1 and k. */
  uint32_t level_of(double height) const;
};

/** The place @p metres in the frame of the axis whose matrix is @p axis. */
double3 local_place(const proc::FrameMatrix &axis, const double3 &metres);

/** A shape after the cuts. Every corner has a level, as in ops/bands_find.h: 2 k + 1 on the cut k, and 2 k between the
 * cuts k - 1 and k. The cut 0 is at the beginning, and the last one, with the number Bands::count, at the end. */
class BandCuts {
public:
  struct Point {
    proc::PersistentId id;
    /** Before the move, in metres and not rounded. */
    double3 place;
    /** The same in the frame of the axis. */
    double3 local;
    uint32_t level;
  };
  struct Piece {
    /** The row of the face that it comes from. */
    int face;
    /** From 0. A piece before the beginning has -1, and one beyond the end the number of bands. One that lies on a cut
     * counts to the band that begins there, or on the last cut to the last band. */
    int band;
    /** The numbers are those of points(). */
    FaceLoops loops;
  };

  BandCuts(proc::OpCall &call, const Shape &s, const Bands &bands);
  /** Cuts all faces. False if the call has failed. */
  bool run();

  /** First those of the shape, in their order, and then the new ones. */
  const Vector<Point, 1> &points() const
  {
    return points_;
  }
  /** In the order of the faces that they come from. */
  const Vector<Piece, 1> &pieces() const
  {
    return pieces_;
  }
  /** The place of a cut along the axis. */
  double cut_at(int cut) const
  {
    return bands_.cut_at(cut);
  }
  const proc::FrameMatrix &frame() const
  {
    return frame_;
  }

private:
  void append_cuts(Vector<int> &loop, int from, int to);
  bool cut_face(int face);
  int band_of(const FaceLoops &loops) const;

  proc::OpCall &call_;
  const Shape &s_;
  const Bands &bands_;
  const proc::FrameMatrix frame_;
  Vector<Point, 1> points_;
  Vector<Piece, 1> pieces_;
  /* By edge, which is the numbers of its two points: the first of its new points. They follow each other upwards. */
  litestl::util::Map<uint64_t, int> first_cut_;
};

/** Some loops as the functions of geom/ and ops/ take them: all corners in one list. */
struct FlatLoops {
  Vector<double3> places;
  Vector<uint32_t> starts;
  /** By corner: the number in BandCuts::points(). */
  Vector<int> numbers;

  void set(const Vector<BandCuts::Point, 1> &points, const FaceLoops &loops);
};

} // namespace ubertopo::shape
