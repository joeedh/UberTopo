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

LowestPlace lowest_place(const Vector<SectionPoint> &section, const curves::HeightfieldView &ground, double wall)
{
  LowestPlace out;
  const int strips = int(section.size()) - 1;
  for (int strip = 0; strip < strips; strip++) {
    const SectionPoint &a = section[strip], &b = section[strip + 1];
    const bool right = strip == 0, left = strip + 1 == strips;
    const double need = right || left ? 0 : wall;
    const int looks = std::max(int(std::ceil((b.offset - a.offset) / kLookGap)), 2);
    /* the feet of the slopes are on the ground, so there is nothing to look at in these places */
    for (int i = right ? 1 : 0; i <= (left ? looks - 1 : looks); i++) {
      const double part = double(i) / looks;
      const auto between = [&](double from, double to) { return from + (to - from) * part; };
      const double up = between(a.z, b.z) - need - ground.height(between(a.x, b.x), between(a.y, b.y));
      if (up < out.up) {
        out = {up, between(a.offset, b.offset), strip, right ? part : left ? 1 - part : 1};
      }
    }
  }
  return out;
}

bool check_abutments(const Corridor &c, const RoadFrame &frame, const curves::HeightfieldView &ground, string &why)
{
  for (const Gap &gap : c.gaps()) {
    for (const double s : {gap.from, gap.to}) {
      const LowestPlace lowest = lowest_place(cross_section(c, frame, s), ground, kLeastWall * kSteps);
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
