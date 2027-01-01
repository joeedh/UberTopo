#include "ubertopo/gen/road/fit/foot.h"

#include "ubertopo/gen/road/lanes.h"
#include "ubertopo/topo/for_each_pulled.h"

namespace ubertopo::road {

using curves::HeightfieldView;
using terrain::kSteps;

/* ---- What the rule asks for ---- */

static bool in_samples(const HeightfieldView &ground, Place p)
{
  const auto u = ground.domain_u(), v = ground.domain_v(0, curves::Side::Above);
  return p.x >= u.lo && p.x <= u.hi && p.y >= v.lo && p.y <= v.hi;
}

/* The foot at one place of the line. */
struct OneFoot {
  double width = 0, height_left = 0;
  FootState state = FootState::Found;
};

static OneFoot find_one(const LineSample &line, double offset, double height, double sign, const SlopeRule &rule,
                        const HeightfieldView &ground)
{
  /* the road is this much above the ground at a width */
  const auto above = [&](double width, double &out) {
    const Place p = line.beside(offset + sign * width);
    if (!in_samples(ground, p)) {
      return false;
    }
    out = height - ground.height(p.x, p.y);
    return true;
  };
  const double least = rule.verge * rule.verge;
  const auto is_enough = [&](double width, double up) {
    const double run = (up > 0 ? rule.fill : rule.cut) * up;
    return width * width >= least + run * run;
  };
  double lo = rule.verge, up = 0;
  if (!above(lo, up)) {
    return {rule.verge, 0, FootState::NoSamples};
  }
  /* at the least width itself only a height of 0 is enough */
  if (is_enough(lo, up)) {
    return {rule.verge, 0, FootState::Found};
  }
  /* in steps of 1 m to the first width that is enough, and then to the place in between */
  for (double hi = lo; hi < rule.limit;) {
    hi = std::min(rule.limit, hi + kSteps);
    if (!above(hi, up)) {
      return {lo, 0, FootState::NoSamples};
    }
    if (is_enough(hi, up)) {
      for (int i = 0; i < 30; i++) {
        const double middle = 0.5 * (lo + hi);
        above(middle, up);
        (is_enough(middle, up) ? hi : lo) = middle;
      }
      return {hi, 0, FootState::Found};
    }
    lo = hi;
  }
  const double run = up > 0 ? rule.fill : rule.cut;
  return {rule.limit, std::fabs(up) - std::sqrt(rule.limit * rule.limit - least) / run, FootState::TooFar};
}

/* ---- A smooth line from that ---- */

/* The width may change by at most this much for each metre along the road. */
constexpr double kMostChange = 1;
/* Where the foot crosses the edge of the tile, this part of the change with which it would run along the edge, and at
 * least that much. */
constexpr double kPartOfEdge = 0.7, kLeastChange = 0.1;
/* The width is averaged over so many samples on both sides, which makes 2 m, twice. */
constexpr int kReach = 4;

/* How much the width may change at each sample. */
static Vector<double> changes_allowed(const LineSamples &line, const EdgeSamples &edge, const Vector<double> &wanted,
                                      double sign, const HeightfieldView &ground, const TileEdge &tile)
{
  const int count = line.size();
  Vector<double> out;
  out.resize(count);
  for (double &v : out) {
    v = kMostChange;
  }
  /* from both ends to where the line and the slope are inside */
  for (int end = 0; end < 2; end++) {
    for (int n = 0; n < count; n++) {
      const int i = end == 0 ? n : count - 1 - n;
      const LineSample &at = line.line[i];
      const double t = edge.offset[i] + sign * (wanted[i] + 5 * kSteps);
      const Place foot = at.beside(t);
      if (tile.holds(at.at) && tile.holds(foot)) {
        break;
      }
      if (!in_samples(ground, at.at)) {
        continue;
      }
      const double along = std::max(0.05, 1 - at.curvature * t);
      const double x = std::max(std::fabs(at.tx), 1e-9), y = std::max(std::fabs(at.ty), 1e-9);
      double most = kMostChange;
      if (tile.beyond_x(foot) || tile.beyond_x(at.at)) {
        most = std::min(most, kPartOfEdge * along * x / y);
      }
      if (tile.beyond_y(foot) || tile.beyond_y(at.at)) {
        most = std::min(most, kPartOfEdge * along * y / x);
      }
      out[i] = std::max(kLeastChange, most);
    }
  }
  return out;
}

/* Each value becomes the mean of those around it. */
static void average(Vector<double> &v)
{
  const int count = int(v.size());
  Vector<double> out;
  out.resize(count);
  for (int i = 0; i < count; i++) {
    const int from = std::max(i - kReach, 0), to = std::min(i + kReach, count - 1);
    double sum = 0;
    for (int j = from; j <= to; j++) {
      sum += v[j];
    }
    out[i] = sum / (to - from + 1);
  }
  v = std::move(out);
}

static Vector<double> smooth(const Vector<double> &wanted, const Vector<double> &change)
{
  const int count = int(wanted.size());
  /* the smallest widths that are wide enough and don't change too fast */
  Vector<double> out = wanted;
  for (int i = 1; i < count; i++) {
    out[i] = std::max(out[i], out[i - 1] - change[i] * LineSamples::kGap);
  }
  for (int i = count - 2; i >= 0; i--) {
    out[i] = std::max(out[i], out[i + 1] - change[i] * LineSamples::kGap);
  }
  average(out);
  average(out);
  /* That cut the peaks. What is missing is added, over as many samples as two averages reach, and as smoothly. */
  Vector<double> missing;
  missing.resize(count);
  for (int i = 0; i < count; i++) {
    double most = 0;
    for (int j = std::max(i - 2 * kReach, 0); j <= std::min(i + 2 * kReach, count - 1); j++) {
      most = std::max(most, wanted[j] - out[j]);
    }
    missing[i] = most;
  }
  average(missing);
  average(missing);
  for (int i = 0; i < count; i++) {
    out[i] += missing[i];
  }
  return out;
}

/* ---- In gaps ---- */

/* The samples strictly between the last one before a gap and the first one behind it. */
struct GapSamples {
  int before = 0, behind = 0;
};

static GapSamples samples_in(const Gap &gap, const LineSamples &line)
{
  const int last = line.size() - 1;
  const auto place = [&](double at) { return int(std::clamp(at, 0.0, double(last))); };
  return {place(std::floor((gap.from - line.from) / LineSamples::kGap)),
          place(std::ceil((gap.to - line.from) / LineSamples::kGap))};
}

/* What a slope in a gap leaves of 1 - curvature * offset at its foot, so that it doesn't fold. It is the same for the
 * whole gap: as much as the slopes at its ends leave, but not more than needed. Then the width has no step there. */
static double room_in(const GapSamples &gap, const LineSamples &line, const EdgeSamples &edge, double sign,
                      const Vector<double> &wanted)
{
  constexpr double kEnoughRoom = 0.15;
  double out = kEnoughRoom;
  for (const int i : {gap.before, gap.behind}) {
    out = std::min(out, 1 - line.line[i].curvature * (edge.offset[i] + sign * wanted[i]));
  }
  return std::max(out, kNearFold);
}

/* How wide a slope can be if it leaves that much. If the road's edge itself leaves little, they share it. */
static double widest_flat(const LineSample &at, double edge, double sign, double room)
{
  if (!(at.curvature * sign > 0)) {
    return HUGE_VAL;
  }
  const double at_edge = 1 - at.curvature * edge;
  return std::max(at_edge - std::min(room, (at_edge + kNearFold) / 2), 0.0) / std::fabs(at.curvature);
}

/* How wide the slope can be at each sample strictly inside of a gap. */
static Vector<double> widest_in(const GapSamples &gap, const LineSamples &line, const EdgeSamples &edge, double sign,
                                const Vector<double> &wanted)
{
  const double room = room_in(gap, line, edge, sign, wanted);
  const int count = std::max(gap.behind - gap.before - 1, 0);
  Vector<double> out;
  for (int i = 0; i < count; i++) {
    /* a bend can begin between two samples, and the line between them has to be flat too */
    double widest = HUGE_VAL;
    for (int j = gap.before + i; j <= gap.before + i + 2; j++) {
      widest = std::min(widest, widest_flat(line.line[j], edge.offset[j], sign, room));
    }
    out.append(widest);
  }
  /* without a step before or behind a bend */
  constexpr double kStep = kMostChange * LineSamples::kGap;
  for (int i = 1; i < count; i++) {
    out[i] = std::min(out[i], out[i - 1] + kStep);
  }
  for (int i = count - 2; i >= 0; i--) {
    out[i] = std::min(out[i], out[i + 1] + kStep);
  }
  return out;
}

static void cross_gap(const GapSamples &gap, const Vector<double> &widest, FootSamples &out)
{
  const double from = out.wanted[gap.before], to = out.wanted[gap.behind];
  for (int i = 0; i < int(widest.size()); i++) {
    const int at = gap.before + 1 + i;
    const double u = double(i + 1) / (gap.behind - gap.before);
    out.wanted[at] = std::min(from + (to - from) * (u * u * (3 - 2 * u)), widest[i]);
    out.state[at] = FootState::Found;
    out.height_left[at] = 0;
  }
}

FootSamples find_foot(const LineSamples &line, const EdgeSamples &edge, int side, const SlopeRule &rule,
                      const HeightfieldView &ground, const TileEdge &tile, const Vector<Gap> &gaps)
{
  FootSamples out;
  out.from = line.from;
  const double sign = sign_of(side);
  const int count = line.size();
  out.wanted.resize(count);
  out.state.resize(count);
  out.height_left.resize(count);
  /* Each foot is found on its own and has its own places, so the threads don't matter. A fault is only noted here. The
   * caller looks for the first one along the road. */
  constexpr int kChunk = 64; /* samples */
  topo::for_each_pulled((count + kChunk - 1) / kChunk, [&](int chunk) {
    const int end = std::min((chunk + 1) * kChunk, count);
    for (int i = chunk * kChunk; i < end; i++) {
      const OneFoot foot = find_one(line.line[i], edge.offset[i], edge.height[i], sign, rule, ground);
      out.wanted[i] = foot.width;
      out.state[i] = foot.state;
      out.height_left[i] = foot.height_left;
    }
  });
  Vector<Vector<double>> widest;
  for (const Gap &gap : gaps) {
    const GapSamples in = samples_in(gap, line);
    widest.append(widest_in(in, line, edge, sign, out.wanted));
    cross_gap(in, widest.last(), out);
  }
  out.width = smooth(out.wanted, changes_allowed(line, edge, out.wanted, sign, ground, tile));
  /* a wide slope beside a gap also makes the width in it larger */
  for (int i = 0; i < int(gaps.size()); i++) {
    double *const width = &out.width[samples_in(gaps[i], line).before + 1];
    for (int j = 0; j < int(widest[i].size()); j++) {
      width[j] = std::min(width[j], widest[i][j]);
    }
  }
  return out;
}

double FootSamples::width_at(double s) const
{
  const int last = int(width.size()) - 1;
  const double at = std::clamp((s - from) / LineSamples::kGap, 0.0, double(last));
  const int i = std::min(int(at), last - 1);
  const double t = at - i;
  const double p0 = width[std::max(i - 1, 0)], p1 = width[i], p2 = width[i + 1], p3 = width[std::min(i + 2, last)];
  const double m1 = (p2 - p0) / 2, m2 = (p3 - p1) / 2;
  return p1 + t * (m1 + t * (3 * (p2 - p1) - 2 * m1 - m2 + t * (m1 + m2 - 2 * (p2 - p1))));
}

} // namespace ubertopo::road
