/* The rings of moving corners: their start, the next event, and moving. */

#include "ubertopo/shape/skeleton/wavefront.h"

#include <algorithm>

namespace ubertopo::shape {

/* Slower than this, or closer to parallel, counts as not at all. */
constexpr double kStandsStill = 1e-14;

Wavefront::Wavefront(const Outline &outline, double tolerance) : tolerance_(tolerance)
{
  for (int ring = 0; ring < outline.rings(); ring++) {
    const int first = outline.starts[ring], size = outline.ring_size(ring);
    const auto at = [&](int i) {
      const OutlinePoint &p = outline.points[first + i % size];
      return PlaneVector{p[0], p[1]};
    };
    for (int i = 0; i < size; i++) {
      const PlaneVector along = at(i + 1) - at(i);
      directions.append(along * (1 / length(along)));
      normals.append(left_of(directions.last()));
      add_node(at(i));
    }
    Vector<MovingCorner> corners;
    for (int i = 0; i < size; i++) {
      const int in = first + (i + size - 1) % size, out = first + i;
      corners.append(MovingCorner{at(i), speed(in, out), in, out, out});
      edges.append(FaceEdge{out, out, first + (i + 1) % size});
    }
    rings.append(std::move(corners));
  }
}

int Wavefront::add_node(PlaneVector at)
{
  nodes.append(SkeletonNode{at, moved});
  return int(nodes.size()) - 1;
}

/* The corner stays on both sides, which move by 1. Between sides that run back on each other it can't, and stands. */
PlaneVector Wavefront::speed(int in, int out) const
{
  const double d = 1 + dot(normals[in], normals[out]);
  return d < 1e-12 ? PlaneVector() : (normals[in] + normals[out]) * (1 / d);
}

double Wavefront::next_event() const
{
  double best = 1e300;
  /* a side gets the length 0 */
  for (const Vector<MovingCorner> &ring : rings) {
    const int size = int(ring.size());
    for (int i = 0; i < size; i++) {
      const MovingCorner &a = ring[i], &b = ring[(i + 1) % size];
      const PlaneVector along = directions[a.out];
      const double left = dot(b.at - a.at, along), rate = dot(b.speed - a.speed, along);
      if (rate < -kStandsStill) {
        best = std::min(best, std::max(0.0, left / -rate));
      }
    }
  }
  /* an inward corner meets a side */
  for (const Vector<MovingCorner> &from : rings) {
    for (const MovingCorner &c : from) {
      if (cross(directions[c.in], directions[c.out]) >= -kStandsStill) {
        continue;
      }
      for (const Vector<MovingCorner> &ring : rings) {
        const int size = int(ring.size());
        for (int i = 0; i < size; i++) {
          const MovingCorner &a = ring[i], &b = ring[(i + 1) % size];
          const int side = a.out;
          if (side == c.in || side == c.out) {
            continue;
          }
          const double left = dot(c.at - a.at, normals[side]), rate = dot(c.speed, normals[side]) - 1;
          if (rate > -kStandsStill || left < -tolerance_) {
            continue;
          }
          const double time = std::max(0.0, left / -rate);
          if (time >= best) {
            continue;
          }
          const PlaneVector meets = c.at + c.speed * time;
          const double after = dot(meets - (a.at + a.speed * time), directions[side]);
          const double before = dot((b.at + b.speed * time) - meets, directions[side]);
          if (after >= -tolerance_ && before >= -tolerance_) {
            best = time;
          }
        }
      }
    }
  }
  return best;
}

void Wavefront::move(double by)
{
  moved += by;
  for (Vector<MovingCorner> &ring : rings) {
    for (MovingCorner &c : ring) {
      c.at = c.at + c.speed * by;
    }
  }
}

void Wavefront::end_path(const MovingCorner &corner, int node)
{
  if (corner.node != node) {
    edges.append(FaceEdge{corner.in, corner.node, node});
    edges.append(FaceEdge{corner.out, node, corner.node});
  }
}

void Wavefront::stop()
{
  for (Vector<MovingCorner> &ring : rings) {
    Vector<int> ends;
    for (const MovingCorner &c : ring) {
      ends.append(add_node(c.at));
      end_path(c, ends.last());
    }
    const int size = int(ring.size());
    for (int i = 0; i < size; i++) {
      edges.append(FaceEdge{ring[i].out, ends[(i + 1) % size], ends[i]});
    }
  }
}

int Wavefront::parts() const
{
  int parts = 0;
  for (const Vector<MovingCorner> &ring : rings) {
    double area = 0;
    for (int i = 1; i + 1 < int(ring.size()); i++) {
      area += cross(ring[i].at - ring[0].at, ring[i + 1].at - ring[0].at);
    }
    parts += area > 0;
  }
  return parts;
}

} // namespace ubertopo::shape
