#include "ubertopo/gen/road/fit/stations.h"

#include "ubertopo/gen/terrain/terrain.h"

#include <cmath>

namespace ubertopo::road {

/* A station that is closer than this to the one before, to the end or to a gap is left out. */
constexpr double kLeastPiece = 2 * terrain::kSteps;

Vector<Station> make_stations(const Vector<shape::RoadLine::Bend> &bends, double first, double last, double step)
{
  Vector<Station> out;
  double before = first;
  const auto add = [&](const Station &station) {
    if (station.at - before >= kLeastPiece && last - station.at >= kLeastPiece) {
      out.append(station);
      before = station.at;
    }
  };
  /* the section that begins at `from`, which is the first place or the middle of a bend */
  Station from;
  from.at = first;
  const auto section = [&](double to) {
    const int pieces = std::max(int(std::ceil((to - from.at) / step)), 1);
    for (int i = 1; i < pieces; i++) {
      Station station = from;
      station.number = i;
      station.at = from.at + (to - from.at) * i / pieces;
      add(station);
    }
  };
  for (const shape::RoadLine::Bend &bend : bends) {
    if (bend.middle >= last) {
      break;
    }
    if (bend.middle > first) {
      section(bend.middle);
      from.at = bend.middle;
    }
    from.kind = Station::Kind::Bend;
    from.key = bend.key;
    if (bend.middle > first) {
      add(from);
    }
  }
  section(last);
  return out;
}

void add_gap_stations(const Vector<Gap> &gaps, Vector<Station> &stations)
{
  Vector<Station> out;
  int next = 0;
  const auto keep_until = [&](double end) {
    while (next < int(stations.size()) && stations[next].at <= end) {
      out.append(std::move(stations[next++]));
    }
  };
  for (const Gap &gap : gaps) {
    keep_until(gap.from - kLeastPiece);
    out.append(Station{Station::Kind::Gap, gap.key, 0, gap.from});
    out.append(Station{Station::Kind::Gap, gap.key, 1, gap.to});
    while (next < int(stations.size()) && stations[next].at < gap.to + kLeastPiece) {
      next++;
    }
  }
  keep_until(HUGE_VAL);
  stations = std::move(out);
}

} // namespace ubertopo::road
