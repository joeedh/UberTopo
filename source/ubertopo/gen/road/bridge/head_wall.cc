/* The order of the operations is part of the results of corridor.culvert, so a change of it changes hashes. */

#include "ubertopo/gen/road/bridge/head_wall.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

namespace {

constexpr double kMetre = terrain::kSteps;
/* How thick a wall is, and how thin it may get where there is little room between the lanes and the end of the dam. */
constexpr double kThickness = 0.3 * kMetre, kLeastThickness = 0.1 * kMetre;
/* How far the wall stands above the highest place of the slope behind it. */
constexpr double kAbove = 0.1 * kMetre;
/* The least distance of its back from the lanes. */
constexpr double kBesideLanes = 0.05 * kMetre;
/* The least height of the slope above the roof: behind the wall, and in front of it at its two ends, so that the corners
 * of the roof are inside the dam. */
constexpr double kLeastEarth = 0.05 * kMetre, kLeastAtEnds = 0.02 * kMetre;

/* A cut across the road on one side. Distances count from the road's line to that side. */
struct Side {
  double s = 0;
  LineSample line;
  double edge = 0, foot = 0, edge_z = 0, foot_z = 0;

  /* How far the slope is at least @p z high. It has no end if the ground at the foot is that high. */
  double reach(double z) const
  {
    if (foot_z >= z) {
      return HUGE_VAL;
    }
    return z >= edge_z ? edge : edge + (foot - edge) * ((edge_z - z) / (edge_z - foot_z));
  }
  /* The slope goes on beyond its foot. That matters where the foot is closer to the lanes than a wall can be. */
  double height(double distance) const
  {
    return edge_z + (foot_z - edge_z) * ((distance - edge) / (foot - edge));
  }
};

class WallFinder {
public:
  WallFinder(const Corridor &corridor, const RoadFrame &frame, const Gap &gap, int side, double roof)
      : side_(side), sign_(sign_of(side)), roof_(roof), first_(side_at(corridor, frame, gap.from)),
        last_(side_at(corridor, frame, gap.to))
  {
    /* the ends inside the dam count too */
    const double from = gap.from - kCulvertInside, to = gap.to + kCulvertInside;
    const int pieces = std::max(4, int(std::ceil((to - from) / LineSamples::kGap)));
    for (int i = 0; i <= pieces; i++) {
      all_.append(side_at(corridor, frame, i == pieces ? to : from + (to - from) * i / pieces));
    }
  }

  HeadWallFault find(double earth, HeadWall &out) const
  {
    /* at this height the back follows the slope from one end to the other */
    double level = roof_ + earth;
    for (const Side &at : all_) {
      level = std::max(level, at.foot_z);
    }
    const auto wanted = [&](const Side &at) {
      return std::min({at.reach(level), at.foot, at.reach(roof_ + kLeastAtEnds) - kThickness});
    };
    double from = wanted(first_), to = wanted(last_);
    out.side = side_;
    HeadWallFault fault;
    /* In a bend the wall is straight and the slope isn't: it moves toward the road until there is enough earth behind it
     * everywhere, and then away from the road if it is too close to the lanes. Moving it changes its angle a little. */
    for (int i = 0; i < 4; i++) {
      place(from, to, out);
      const double in = most_beyond(out, level, fault);
      if (fault.kind != HeadWallFault::Kind::None) {
        return fault;
      }
      if (in > 0) {
        from -= in;
        to -= in;
        place(from, to, out);
      }
      double away = 0;
      for (int j = 0; j < 8; j++) {
        const double more = kBesideLanes - least_beside(out);
        if (!(more > 0.5)) {
          break;
        }
        away += more;
        from += more;
        to += more;
        place(from, to, out);
      }
      if (!(in > 1) && !(away > 1)) {
        break;
      }
    }
    const double room = std::min(first_.reach(roof_ + kLeastAtEnds) - from, last_.reach(roof_ + kLeastAtEnds) - to);
    out.thickness = std::clamp(room, kLeastThickness, kThickness);
    double highest = -HUGE_VAL;
    fault.at = first_.s;
    const auto check = [&](const Side &at, double distance, double least) {
      const double missing = roof_ + least - at.height(distance);
      if (missing > fault.missing) {
        fault.missing = missing;
        fault.at = at.s;
      }
    };
    for (const Side &at : all_) {
      const double back = distance(out, at, false);
      highest = std::max(highest, at.height(back));
      check(at, back, kLeastEarth);
    }
    if (first_.reach(roof_ + kLeastAtEnds) < HUGE_VAL) {
      check(first_, distance(out, first_, true), kLeastAtEnds);
    }
    if (last_.reach(roof_ + kLeastAtEnds) < HUGE_VAL) {
      check(last_, distance(out, last_, true), kLeastAtEnds);
    }
    out.top = highest + kAbove;
    /* an eighth of a millimetre is the rounding of the points */
    fault.kind = fault.missing > 1 ? HeadWallFault::Kind::TooLow : HeadWallFault::Kind::None;
    return fault;
  }

private:
  const int side_;
  const double sign_, roof_;
  const Side first_, last_;
  Vector<Side> all_;

  Side side_at(const Corridor &corridor, const RoadFrame &frame, double s) const
  {
    const Border &edge = corridor.borders[corridor.edge(side_)], &foot = corridor.borders[corridor.foot(side_)];
    return {s,
            frame.at(s),
            sign_ * edge.offset.eval(s),
            sign_ * foot.offset.eval(s),
            edge.height.eval(s),
            foot.height.eval(s)};
  }

  void place(double from, double to, HeadWall &out) const
  {
    out.from = first_.line.beside(sign_ * from);
    out.to = last_.line.beside(sign_ * to);
  }

  double distance(const HeadWall &wall, const Side &at, bool front) const
  {
    return sign_ * wall.offset(at.line, front);
  }

  /* How far the back is beyond the place where the slope is @p level high, at most. */
  double most_beyond(const HeadWall &wall, double level, HeadWallFault &fault) const
  {
    /* how far a line beside the road goes on for each metre of the road, at least */
    constexpr double kLeastOn = 0.05;
    double most = 0;
    for (const Side &at : all_) {
      const double back = distance(wall, at, false);
      const double far = back + kThickness;
      if (!std::isfinite(back) || 1 - at.line.curvature * sign_ * far < kLeastOn) {
        fault.kind = HeadWallFault::Kind::TooBent;
        fault.at = at.s;
        return 0;
      }
      most = std::max(most, back - std::min(at.reach(level), at.foot));
    }
    return most;
  }

  double least_beside(const HeadWall &wall) const
  {
    double least = HUGE_VAL;
    for (const Side &at : all_) {
      least = std::min(least, distance(wall, at, false) - at.edge);
    }
    return least;
  }
};

} // namespace

double HeadWall::offset(const LineSample &line, bool front) const
{
  /* A right angle between the wall and the cut across the road is the usual case. At less than 15 degrees they nearly
   * miss each other. */
  constexpr double kLeastAngle = 0.25;
  const double dx = to.x - from.x, dy = to.y - from.y, length = std::hypot(dx, dy);
  const double nx = -dy / length, ny = dx / length;
  const double across = ny * line.tx - nx * line.ty;
  if (!(across > kLeastAngle)) {
    return NAN;
  }
  const double out = front ? sign_of(side) * thickness : 0;
  return (out - nx * (line.at.x - from.x) - ny * (line.at.y - from.y)) / across;
}

double slope_height(const Corridor &corridor, const Vector<SectionPoint> &section, int side, double offset)
{
  const SectionPoint &edge = section[corridor.edge(side)], &foot = section[corridor.foot(side)];
  return edge.z + (foot.z - edge.z) * ((offset - edge.offset) / (foot.offset - edge.offset));
}

HeadWallFault find_head_wall(const Corridor &corridor, const RoadFrame &frame, const Gap &gap, int side, double roof,
                             double earth, HeadWall &out)
{
  return WallFinder(corridor, frame, gap, side, roof).find(earth, out);
}

} // namespace ubertopo::road
