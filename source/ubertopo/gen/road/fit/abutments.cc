#include "ubertopo/gen/road/fit/abutments.h"

#include "ubertopo/gen/terrain/follow.h"

namespace ubertopo::road {

using proc::append;
using proc::append_excerpt;
using proc::view;
using terrain::append_metres;
using terrain::kSteps;

/* The ground is looked at in places that are at most this far apart. */
constexpr double kLookGap = 0.05 * kSteps;

namespace {

/* The place along a wall where the road is the least above what it needs. */
struct Lowest {
  double up = HUGE_VAL, offset = 0;
  int strip = 0;
};

} // namespace

/* The feet of the slopes are on the ground, so there is nothing to look at in these places. */
static Lowest find_lowest(const Corridor &c, const Vector<SectionPoint> &section,
                          const curves::HeightfieldView &ground)
{
  Lowest out;
  for (int strip = 0; strip < c.strips(); strip++) {
    const SectionPoint &a = section[strip], &b = section[strip + 1];
    const double need = c.is_slope(strip) ? 0 : kLeastWall * kSteps;
    const int looks = std::max(int(std::ceil((b.offset - a.offset) / kLookGap)), 2);
    const int first = strip == 0 ? 1 : 0, last = strip + 1 == c.strips() ? looks - 1 : looks;
    for (int i = first; i <= last; i++) {
      const double part = double(i) / looks;
      const auto between = [&](double from, double to) { return from + (to - from) * part; };
      const double up = between(a.z, b.z) - need - ground.height(between(a.x, b.x), between(a.y, b.y));
      if (up < out.up) {
        out = {up, between(a.offset, b.offset), strip};
      }
    }
  }
  return out;
}

bool check_abutments(const Corridor &c, const RoadFrame &frame, const curves::HeightfieldView &ground, string &why)
{
  for (const Gap &gap : c.gaps()) {
    for (const double s : {gap.from, gap.to}) {
      const Lowest lowest = find_lowest(c, cross_section(c, frame, s), ground);
      if (lowest.up > 0) {
        continue;
      }
      why = "the gap ";
      append_excerpt(why, view(gap.key));
      append(why, s == gap.from ? " can't begin at the distance " : " can't end at the distance ");
      append_metres(why, c.distance(s));
      append(why, ": the ground there is ");
      if (c.is_slope(lowest.strip)) {
        append_metres(why, 0 - lowest.up / kSteps);
        append(why, lowest.strip == 0 ? " higher than the right slope, " : " higher than the left slope, ");
      }
      else {
        const double up = lowest.up / kSteps + kLeastWall;
        append_metres(why, std::fabs(up));
        append(why, up < 0 ? " higher than the lane " : " below the lane ");
        append_excerpt(why, view(c.lanes[lowest.strip - 1].key));
        append(why, ", ");
      }
      append_metres(why, std::fabs(lowest.offset) / kSteps);
      append(why, lowest.offset < 0 ? " to the right of the line" : " to the left of the line");
      append(why, ". A wall has to go down from the road to the ground there, by at least 5 cm below a lane. So the "
                  "road has to be higher, or the gap longer");
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::road
