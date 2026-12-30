#pragma once

/* The moving sides behind make_skeleton() (skeleton.h): when something happens next, and what it changes. */

#include "ubertopo/shape/skeleton/skeleton.h"

namespace ubertopo::shape {

/** A corner while it moves. */
struct MovingCorner {
  PlaneVector at, speed;
  /** The sides that end and start here. */
  int in = 0, out = 0;
  /** Where its path began. */
  int node = 0;
};

/** A piece of the boundary of a face, which lies on its left. */
struct FaceEdge {
  int side = 0, from = 0, to = 0;
};

class Wavefront {
public:
  /** No side may have the length 0. */
  Wavefront(const Outline &outline, double tolerance);

  /** How far the sides can still move until a side vanishes or a corner meets a side. Above 1e200 if they never do. */
  double next_event() const;
  void move(double by);
  /** Joins everything that has met. False, with a reason, if the tolerance doesn't fit. */
  bool join(const char *&why);
  /** Ends all paths here, and the faces with them. */
  void stop();
  /** The rings that run counter-clockwise: the parts that the outline is in. */
  int parts() const;

  Vector<Vector<MovingCorner>> rings;
  Vector<PlaneVector> directions, normals;
  Vector<SkeletonNode> nodes;
  Vector<FaceEdge> edges;
  /** How far the sides have moved. */
  double moved = 0;

private:
  /** Corners that are at one place, by place. */
  struct Places;
  /** A side, or a part of one, between two places. */
  struct Piece {
    int from = 0, to = 0, side = 0;
  };

  int add_node(PlaneVector at);
  PlaneVector speed(int in, int out) const;
  void end_path(const MovingCorner &corner, int node);
  Places find_places() const;
  Vector<Piece> cut_sides(Places &places) const;
  void take_ridges(Places &places, Vector<Piece> &pieces);
  bool find_next(const Places &places, const Vector<Piece> &pieces, Vector<int> &next, const char *&why) const;

  double tolerance_;
};

} // namespace ubertopo::shape
