/* corridor.supports: where the piers of a bridge stand, and how high and wide they are. Their feet are at the lowest
 * ground under them, and their tops are inside the deck. */

#include "ubertopo/gen/road/bridge/bridge_gaps.h"
#include "ubertopo/gen/road/bridge/bridge_ops.h"
#include "ubertopo/gen/road/check_number.h"
#include "ubertopo/proc/nodes/place/placement.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;

/* Inputs. */
constexpr int kCorridor = 0, kTerrain = 1, kMostSpan = 2, kThickness = 3, kLength = 4, kBelow = 5, kGapName = 6;

namespace {

/* All in metres. */
struct PierSettings {
  double most_span = 0, thickness = 0, length = 0, below = 0;
};

struct Pier {
  string key, gap;
  int number = 0;
  double distance = 0, height = 0, width = 0;
  Frame foot;
};

/* A place under the deck where the slab is that high, in steps: its upper and its lower side. */
struct SlabHeights {
  double lowest_top = HUGE_VAL, highest_under = -HUGE_VAL;
};

enum class PierFault { None, NotNeeded, NoRoom };

class PierFinder {
public:
  PierFinder(const Corridor &corridor, const terrain::Terrain &terrain, const PierSettings &settings)
      : corridor_(corridor), frame_(corridor.line), ground_(&terrain.field()), settings_(settings)
  {
  }

  /* The pier at @p s along the line, in steps. */
  PierFault find(double s, Pier &out) const
  {
    constexpr double kMetre = terrain::kSteps;
    const LineSample line = frame_.at(s);
    const double half_length = settings_.length * kMetre / 2;
    double left = 0, right = 0;
    lanes_over(s, line, half_length, right, left);
    const double middle = (left + right) / 2, most_half = (left - right) / 2;
    const Place centre = line.beside(middle);
    double half = most_half;
    SlabHeights slab = slab_over(s, line, half_length, middle, half);
    if (!has_room(slab)) {
      /* narrower, so that the slab above is less steep from one side to the other */
      double fits = kLeastPier * kMetre / 2, not_fits = half;
      if (fits >= not_fits || !has_room(slab_over(s, line, half_length, middle, fits))) {
        return PierFault::NoRoom;
      }
      for (int i = 0; i < 20; i++) {
        const double between = (fits + not_fits) / 2;
        (has_room(slab_over(s, line, half_length, middle, between)) ? fits : not_fits) = between;
      }
      half = fits;
      slab = slab_over(s, line, half_length, middle, half);
    }
    const double ground = lowest_ground(line, centre, half_length, half);
    if (slab.highest_under - ground < kLeastFree * kMetre) {
      return PierFault::NotNeeded;
    }
    const double foot = ground - settings_.below * kMetre, top = (slab.highest_under + slab.lowest_top) / 2;
    const double at[3] = {centre.x / kMetre, centre.y / kMetre, foot / kMetre};
    const double along[3] = {line.tx, line.ty, 0}, up[3] = {0, 0, 1};
    frame_from_directions(at, along, up, out.foot); /* both are level or upright, so nothing can be wrong */
    out.distance = corridor_.distance(s);
    out.height = (top - foot) / kMetre;
    out.width = 2 * half / kMetre;
    return PierFault::None;
  }

private:
  /* The narrowest pier, and how far the deck has to be above the lowest ground for one. In metres. */
  static constexpr double kLeastPier = 0.1, kLeastFree = 0.1;

  const Corridor &corridor_;
  const RoadFrame frame_;
  const curves::HeightfieldView ground_;
  const PierSettings settings_;

  /* How far along the line a pier reaches at @p offset: more than its own length on the inside of a bend. */
  static double reach(const LineSample &line, double half_length, double offset)
  {
    return half_length / std::max(0.05, 1 - line.curvature * offset);
  }

  /* The lanes that are over the whole length of a pier: their edges, as offsets from the line. */
  void lanes_over(double s, const LineSample &line, double half_length, double &right, double &left) const
  {
    /* the ends of a pier are straight, and the lanes aren't */
    const double bent = std::fabs(line.curvature) * half_length * half_length / 2;
    right = -HUGE_VAL;
    left = HUGE_VAL;
    for (const int part : {-1, 0, 1}) {
      const curves::Fn1D &r = corridor_.borders[corridor_.edge(kRight)].offset;
      const curves::Fn1D &l = corridor_.borders[corridor_.edge(kLeft)].offset;
      right = std::max(right, r.eval(s + part * reach(line, half_length, r.eval(s))) + bent);
      left = std::min(left, l.eval(s + part * reach(line, half_length, l.eval(s))) - bent);
    }
  }

  /* The heights of the slab over a pier. The lanes are straight from one border to the next, so their highest and lowest
   * places are at borders or at the pier's sides. */
  SlabHeights slab_over(double s, const LineSample &line, double half_length, double middle, double half) const
  {
    SlabHeights out;
    const double thickness = settings_.thickness * terrain::kSteps, right = middle - half, left = middle + half;
    const auto add = [&](double z) {
      out.lowest_top = std::min(out.lowest_top, z);
      out.highest_under = std::max(out.highest_under, z - thickness);
    };
    for (const int part : {-1, 0, 1}) {
      for (int i = corridor_.edge(kRight); i < corridor_.edge(kLeft); i++) {
        const Border &a = corridor_.borders[i], &b = corridor_.borders[i + 1];
        const double at = s + part * reach(line, half_length, a.offset.eval(s));
        const double from = a.offset.eval(at), to = b.offset.eval(at);
        const double za = a.height.eval(at), zb = b.height.eval(at);
        const double begin = std::max(from, right), end = std::min(to, left);
        if (!(end > begin)) {
          continue;
        }
        add(za + (zb - za) * ((begin - from) / (to - from)));
        add(za + (zb - za) * ((end - from) / (to - from)));
      }
    }
    return out;
  }

  /* Whether the top of a pier fits between the two sides of the slab, a tenth of the thickness from both. */
  bool has_room(const SlabHeights &slab) const
  {
    return slab.lowest_top - slab.highest_under >= 0.2 * settings_.thickness * terrain::kSteps;
  }

  double lowest_ground(const LineSample &line, Place centre, double half_length, double half_width) const
  {
    constexpr double kMostStep = terrain::kSteps / 4;
    const auto steps = [](double length) { return std::clamp(int(std::ceil(length / kMostStep)), 1, 400); };
    const int rows = steps(2 * half_length), columns = steps(2 * half_width);
    double lowest = HUGE_VAL;
    for (int i = 0; i <= rows; i++) {
      for (int j = 0; j <= columns; j++) {
        const double u = half_length * (2.0 * i / rows - 1), v = half_width * (2.0 * j / columns - 1);
        lowest = std::min(lowest, ground_.height(centre.x + u * line.tx - v * line.ty,
                                                 centre.y + u * line.ty + v * line.tx));
      }
    }
    return lowest;
  }
};

} // namespace

/* How many piers divide a gap into equal spans of at most @p most_span metres. */
static double piers_in(const BridgeGap &it, double most_span)
{
  return std::max(0.0, std::ceil(it.length() / terrain::kSteps / most_span - 1e-6) - 1);
}

static void fail_no_room(OpCall &call, const Pier &pier, double thickness)
{
  string message = op_says(call) + "the pier ";
  append_excerpt(message, view(pier.key));
  append(message, ": the road is so steep there that the top of a pier doesn't fit into a deck with a thickness of ");
  append_float(message, thickness);
  append(message, " m. Make the pier shorter along the road, or the deck thicker");
  call.fail(std::move(message), kLength);
}

static void give_piers(OpCall &call, const Vector<Pier> &piers)
{
  const int count = int(piers.size());
  Rows ids(count);
  CellsBuilder frames(CellType::Frame, count), keys(CellType::String, count), gaps(CellType::String, count),
      numbers(CellType::Int, count), distances(CellType::Float, count), heights(CellType::Float, count),
      widths(CellType::Float, count);
  for (const Pier &pier : piers) {
    /* from the gap and the number and not from the key, as a gap may be called `a/1` */
    ids.add(call.make_id(view(pier.gap), pier.number),
            ident::derive(ident::tag::ProcDraw, "pier", view(pier.gap), pier.number));
    add_frame(frames, pier.foot);
    keys.add_text(view(pier.key));
    gaps.add_text(view(pier.gap));
    numbers.add_int(pier.number);
    distances.add_float(pier.distance);
    heights.add_float(pier.height);
    widths.add_float(pier.width);
  }
  string why;
  Collection out(std::move(ids));
  out.set(kFrameColumn, frames.finish(why));
  out.set("number", numbers.finish(why));
  out.set("distance", distances.finish(why));
  out.set("height", heights.finish(why));
  out.set("width", widths.finish(why));
  CellsPtr key = keys.finish(why), gap = gaps.finish(why);
  if (!key || !gap) {
    return call.fail(op_says(call) + why, kCorridor); /* very long keys */
  }
  out.set("key", std::move(key));
  out.set("gap", std::move(gap));
  call.give(0, make_object(std::move(out)));
}

void corridor_supports(OpCall &call)
{
  if (!check_number(call, kMostSpan, "the largest span", 1, 1000, " m") ||
      !check_number(call, kThickness, "the thickness of the deck", 0.1, 10, " m") ||
      !check_number(call, kLength, "the length of a pier", 0.05, 20, " m") ||
      !check_number(call, kBelow, "the depth of the foot in the ground", 0, 100, " m"))
  {
    return;
  }
  const Corridor &corridor = call.object<Corridor>(kCorridor);
  if (!(call.input(kTerrain).content_hash() == corridor.terrain)) {
    return call.fail(op_says(call) + "`terrain` is another one than corridor.fit got", kTerrain);
  }
  const PierSettings settings{call.number(kMostSpan), call.number(kThickness), call.number(kLength),
                              call.number(kBelow)};
  Vector<BridgeGap> gaps;
  if (!find_bridge_gaps(call, kGapName, corridor, gaps)) {
    return;
  }
  double most = 0;
  for (const BridgeGap &it : gaps) {
    most += piers_in(it, settings.most_span);
  }
  if (!check_row_count(call, int64_t(most))) {
    return;
  }
  const PierFinder finder(corridor, call.object<terrain::Terrain>(kTerrain), settings);
  Vector<Pier> piers;
  for (const BridgeGap &it : gaps) {
    const int count = int(piers_in(it, settings.most_span));
    for (int i = 1; i <= count; i++) {
      Pier pier;
      pier.gap = it.gap.key;
      pier.key = it.gap.key;
      append(pier.key, "/");
      append_int(pier.key, i);
      pier.number = i;
      const PierFault fault = finder.find(it.gap.from + it.length() * i / (count + 1), pier);
      if (fault == PierFault::NoRoom) {
        return fail_no_room(call, pier, settings.thickness);
      }
      if (fault == PierFault::None) {
        piers.append(std::move(pier));
      }
    }
  }
  give_piers(call, piers);
}

} // namespace ubertopo::road
