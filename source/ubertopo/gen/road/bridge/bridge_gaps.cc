/* The order of the operations is part of the results of the ops, so a change of it changes hashes. */

#include "ubertopo/gen/road/bridge/bridge_gaps.h"

#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;
using terrain::append_metres;

/* ---- Which gaps ---- */

bool find_bridge_gaps(OpCall &call, int name, const Corridor &corridor, Vector<BridgeGap> &out)
{
  const std::string_view wanted = view(call.input(name).value().s);
  const Vector<Gap> gaps = corridor.gaps();
  for (int i = 0; i < int(gaps.size()); i++) {
    if (wanted.empty() || view(gaps[i].key) == wanted) {
      out.append(BridgeGap{gaps[i], i});
    }
  }
  if (wanted.empty() || out.size() > 0) {
    return true;
  }
  constexpr int kMostNames = 8;
  string message = op_says(call) + "the corridor has no gap ";
  append_excerpt(message, wanted);
  append(message, gaps.size() == 0 ? ". It has no gaps" : "; it has ");
  for (int i = 0; i < int(gaps.size()) && i < kMostNames; i++) {
    append(message, i > 0 ? ", " : "");
    append_excerpt(message, view(gaps[i].key));
  }
  if (int(gaps.size()) > kMostNames) {
    append(message, " and ");
    append_int(message, int(gaps.size()) - kMostNames);
    append(message, " more");
  }
  call.fail(std::move(message), name);
  return false;
}

/* ---- Where a deck is cut ---- */

/* How far straight pieces may be from the lanes, and how short they may get for it. In steps. */
constexpr double kMostOff = 0.005 * terrain::kSteps, kLeastPiece = 0.25 * terrain::kSteps;
/* The longest piece of a straight and even road. */
constexpr double kMostPiece = 20 * terrain::kSteps;

/* How far the lanes are from straight pieces between two cuts, at some places between them. */
static double off_between(const Corridor &corridor, const RoadFrame &frame, double from, double to)
{
  const Vector<SectionPoint> a = cross_section(corridor, frame, from), b = cross_section(corridor, frame, to);
  const int right = corridor.edge(kRight), left = corridor.edge(kLeft);
  double most = 0;
  for (const double part : {0.25, 0.5, 0.75}) {
    const Vector<SectionPoint> between = cross_section(corridor, frame, from + (to - from) * part);
    for (int i = right; i <= left; i++) {
      const double dx = b[i].x - a[i].x, dy = b[i].y - a[i].y, square = dx * dx + dy * dy;
      if (!(square > 0)) {
        return HUGE_VAL;
      }
      const double x = between[i].x - a[i].x, y = between[i].y - a[i].y;
      const double beside = (x * dy - y * dx) / std::sqrt(square), along = (x * dx + y * dy) / square;
      const double up = a[i].z + (b[i].z - a[i].z) * along - between[i].z;
      most = std::max({most, std::fabs(beside), std::fabs(up)});
    }
  }
  /* The four corners of a lane's piece needn't be in a plane. In its middle, its two diagonals are that far apart. */
  for (int i = right; i < left; i++) {
    const double apart = ((a[i + 1].z + b[i].z) - (a[i].z + b[i + 1].z)) / 2;
    most = std::max(most, std::fabs(apart) / 2);
  }
  return most;
}

Vector<double> deck_cuts(const Corridor &corridor, const RoadFrame &frame, const Gap &gap)
{
  const double length = gap.to - gap.from;
  const int most_pieces = std::max(1, int(std::ceil(length / kLeastPiece)));
  int pieces = std::clamp(int(std::ceil(length / kMostPiece)), 1, most_pieces);
  const auto cut = [&](int i) { return i == pieces ? gap.to : gap.from + length * i / pieces; };
  while (pieces < most_pieces) {
    double off = 0;
    for (int i = 0; i < pieces; i++) {
      off = std::max(off, off_between(corridor, frame, cut(i), cut(i + 1)));
    }
    if (off <= kMostOff) {
      break;
    }
    /* the distance falls with the square of the length of a piece */
    const double times = std::sqrt(std::min(off / kMostOff, 200.0)) * 0.98;
    pieces = std::min(most_pieces, std::max(pieces + 1, int(std::ceil(pieces * times))));
  }
  Vector<double> out;
  for (int i = 0; i <= pieces; i++) {
    out.append(cut(i));
  }
  return out;
}

/* ---- Bends ---- */

bool check_beside_lanes(OpCall &call, int input, const char *what, const Corridor &corridor, const RoadFrame &frame,
                        const Gap &gap, int side, double beside)
{
  /* How far a line beside the road goes on for each metre of the road, at least. */
  constexpr double kLeastOn = 0.05;
  const curves::Fn1D &edge = corridor.borders[corridor.edge(side)].offset;
  const double length = gap.to - gap.from;
  const int samples = std::max(1, int(std::ceil(length / LineSamples::kGap)));
  for (int i = 0; i <= samples; i++) {
    const double s = i == samples ? gap.to : gap.from + length * i / samples;
    const double curvature = frame.at(s).curvature;
    const double offset = edge.eval(s) + sign_of(side) * beside * terrain::kSteps;
    if (1 - curvature * offset >= kLeastOn) {
      continue;
    }
    string message = op_says(call) + "in the gap ";
    append_excerpt(message, view(gap.key));
    append(message, ", ");
    append(message, what);
    append(message, side == kLeft ? " on the left side is " : " on the right side is ");
    append_metres(message, std::fabs(offset) / terrain::kSteps);
    append(message, " from the road's line, but at ");
    append_metres(message, corridor.distance(s));
    append(message, " the road has a bend to that side with a radius of only ");
    append_metres(message, 1 / std::fabs(curvature) / terrain::kSteps);
    call.fail(std::move(message), input);
    return false;
  }
  return true;
}

} // namespace ubertopo::road
