#include "ubertopo/gen/road/fit/crossings.h"

namespace ubertopo::road {

bool RoadFrame::locate(Place p, double &s, double &t) const
{
  /* the place on the line whose normal goes through p, by Newton's method */
  for (int i = 0; i < 40; i++) {
    const LineSample at = this->at(std::clamp(s, 0.0, length_));
    const double dx = p.x - at.at.x, dy = p.y - at.at.y;
    const double ahead = dx * at.tx + dy * at.ty;
    t = dy * at.tx - dx * at.ty;
    const double along = 1 - at.curvature * t;
    if (!(along > 0.01)) {
      return false;
    }
    const double step = std::clamp(ahead / along, -50 * terrain::kSteps, 50 * terrain::kSteps);
    s += step;
    if (!(s >= 0 && s <= length_)) {
      return false;
    }
    if (std::fabs(step) < 1e-7) {
      const LineSample end = this->at(s);
      t = (p.y - end.at.y) * end.tx - (p.x - end.at.x) * end.ty;
      return true;
    }
  }
  return false;
}

Vector<Place> corners_between(const TileEdge &tile, Place from, Place to)
{
  const double begin = tile.along(from);
  double end = tile.along(to);
  if (end < begin) {
    end += tile.length();
  }
  Vector<Place> out;
  for (int round = 0; round < 2; round++) {
    for (int side = 0; side < terrain::kSides; side++) {
      const double at = tile.corner_at(side) + round * tile.length();
      if (at > begin && at < end) {
        out.append(tile.corner(side));
      }
    }
  }
  return out;
}

} // namespace ubertopo::road
