#include "ubertopo/gen/road/cross_section.h"

namespace ubertopo::road {

Vector<SectionPoint> cross_section(const Corridor &corridor, const RoadFrame &frame, double s)
{
  const LineSample line = frame.at(s);
  Vector<SectionPoint> out;
  for (const Border &border : corridor.borders) {
    const double offset = border.offset.eval(s);
    const Place at = line.beside(offset);
    out.append(SectionPoint{offset, at.x, at.y, border.height.eval(s)});
  }
  return out;
}

} // namespace ubertopo::road
