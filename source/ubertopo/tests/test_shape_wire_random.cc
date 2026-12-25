/* shape/: wire.span with random spans, slopes, sags and frames (test_shape_wire.cc has the tests by hand).
 *
 *   test_shape_wire_random          1,500 wires
 *   test_shape_wire_random 100000   that many
 *
 * Each wire is compared with a catenary that the test finds itself, and its body has to pass the full check. */

#include "support/shape_wires.h"

#include <cstdlib>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr double kStep = shape::kStep;

struct Rng : Random {
  using Random::Random;
  /** From 0 to 1. */
  double part()
  {
    return double(next() >> 11) * 0x1p-53;
  }
  double between(double low, double high)
  {
    return low + (high - low) * part();
  }
  /** Each power of ten between the two is as likely as the others. */
  double scaled(double low, double high)
  {
    return low * std::pow(high / low, part());
  }
};

Frame random_frame(Rng &rng, const double at[3])
{
  Frame f = frame_at(at[0], at[1], at[2]);
  for (double &turn : f.turn) {
    turn = rng.between(-1, 1);
  }
  return f;
}

/** A pair whose ends are at least 1 cm apart in plan and at most 8,000 m in all. */
FramePair random_pair(Rng &rng)
{
  const double turn = rng.between(0, 6.283185307179586);
  double along = rng.scaled(0.0101, 7999), up = 0;
  const int kind = rng.below(4);
  if (kind == 1) { /* some slope */
    up = along * rng.between(-1, 1);
  }
  else if (kind == 2) { /* anything up to almost vertical */
    up = rng.scaled(0.001, 7999) * (rng.below(2) ? 1 : -1);
  }
  const double length = std::sqrt(along * along + up * up);
  if (length > 7999) {
    along = std::max(0.0101, along * 7999 / length);
    up *= 7998 / length;
  }
  const double most = rng.below(2) ? 100 : 100000;
  double from[3], to[3];
  for (double &v : from) {
    v = rng.between(-most, most);
  }
  to[0] = from[0] + along * std::cos(turn);
  to[1] = from[1] + along * std::sin(turn);
  to[2] = from[2] + up;
  return {random_frame(rng, from), random_frame(rng, to)};
}

/** What the wires were like. */
struct Tally {
  int made = 0, too_deep = 0, too_steep = 0, lowest_inside = 0;
  double end = 0, curve = 0, sag = 0, steepest = 0;
  /** Of the wires that are too steep: the smallest slope, and the smallest height in metres. */
  double slope = INFINITY, height = INFINITY;
};

/* What the sag of the wire has to be, in steps. */
double wanted_sag(const Hung &w, double span)
{
  const double ratio = span * kStep / w.of_span;
  const double metres = w.of_span == 0 ? w.sag : std::max(w.sag * ratio * ratio, 0.001);
  return std::floor(std::min(metres / kStep, span) + 0.5);
}

void check_wire(const FramePair &pair, const Hung &w, const Placements &wires, int row, Tally &tally)
{
  const double x = pair.to.at[0] - pair.from.at[0], y = pair.to.at[1] - pair.from.at[1];
  const double along = std::floor(std::sqrt(x * x + y * y) / kStep + 0.5);
  const double up = std::floor((pair.to.at[2] - pair.from.at[2]) / kStep + 0.5);
  const double sag = wanted_sag(w, std::sqrt(along * along + up * up));
  const Body &body = body_of(*wires.items, row);
  const WireShape made(body);
  const ReferenceWire wanted(along, up, sag);
  double worst = 0;
  for (int i = 0; i <= 24; i++) {
    double p[3];
    made.at(i / 24.0, p);
    worst = std::max({worst, std::fabs(p[2] / kStep - wanted.height(along * i / 24)), std::fabs(p[1] / kStep),
                      std::fabs(p[0] / kStep - along * i / 24)});
  }
  double middle[3];
  made.at(0.5, middle);
  const double off = std::fabs(up / 2 - middle[2] / kStep - sag), miss = miss_of(wires, row, pair.to.at);
  const bool good = passes_full_check(body) && worst < 0.05 && off < 0.05 && miss < 1e-4;
  if (!good) {
    fprintf(stderr, "%g along, %g up, sag %g steps: curve off by %g, sag by %g steps, end by %g m\n", along, up, sag,
            worst, off, miss);
    UT_CHECK(false);
  }
  tally.made++;
  tally.lowest_inside += wanted.lowest() > 0 && wanted.lowest() < along;
  tally.end = std::max(tally.end, miss);
  tally.curve = std::max(tally.curve, worst);
  tally.sag = std::max(tally.sag, off);
  tally.steepest = std::max(tally.steepest, std::fabs(up) / along);
}

/* Some of the bytes of a body changed. */
void check_saved(Rng &rng, const SavedForm &form, const Body &body)
{
  const std::string all = form.bytes(body);
  string why;
  const ObjectPtr again = form.read(all, why);
  UT_CHECK(again && form.hash(*again) == form.hash(body) && form.bytes(*again) == all);
  for (int i = 0; i < 4; i++) {
    std::string other = all;
    for (int n = 1 + rng.below(3); n > 0; n--) {
      other[size_t(rng.below(int(all.size())))] = char(rng.below(256));
    }
    const ObjectPtr changed = other == all ? ObjectPtr() : form.read(other, why);
    UT_CHECK(!changed || (form.bytes(*changed) == other && !(form.hash(*changed) == form.hash(body))));
  }
}

/* Whether the wire hangs lower than a body has room. */
bool is_too_deep(const FramePair &pair, const Hung &w)
{
  const double x = pair.to.at[0] - pair.from.at[0], y = pair.to.at[1] - pair.from.at[1];
  const double along = std::sqrt(x * x + y * y) / kStep, up = (pair.to.at[2] - pair.from.at[2]) / kStep;
  const ReferenceWire r(along, up, wanted_sag(w, std::sqrt(along * along + up * up)));
  return r.depth() > 0x1p26 - 2;
}

/* Whether the wire is so steep that its points can't be calculated within 1 mm. The curve says that itself. */
bool is_too_steep(const FramePair &pair, const Hung &w, Tally &tally)
{
  const double x = pair.to.at[0] - pair.from.at[0], y = pair.to.at[1] - pair.from.at[1];
  const double along = std::floor(std::sqrt(x * x + y * y) / kStep + 0.5);
  const double up = std::floor((pair.to.at[2] - pair.from.at[2]) / kStep + 0.5);
  const double sag = wanted_sag(w, std::sqrt(along * along + up * up));
  const double from[3] = {0, 0, 0}, to[3] = {along, 0, up};
  curves::Catenary3 curve;
  UT_CHECK(!curves::Catenary3::from_sag(from, to, sag, curve));
  if (curve.evaluator()->eval_error() < 8) {
    return false;
  }
  tally.too_steep++;
  tally.slope = std::min(tally.slope, std::fabs(up) / along);
  tally.height = std::min(tally.height, std::fabs(up) * kStep);
  return true;
}

void test_random(uint64_t seed, int count)
{
  Rng rng(seed);
  WireBench b;
  const SavedForm form(shape::kBodyType, wire_table());
  Tally tally;
  for (int done = 0; done < count;) {
    Hung w;
    w.radius = rng.scaled(1e-4, 1);
    PairTable pairs;
    double shortest = 8000;
    for (int i = 1 + rng.below(12); i > 0; i--) {
      const FramePair pair = random_pair(rng);
      double sum = 0;
      for (int c = 0; c < 3; c++) {
        sum += (pair.to.at[c] - pair.from.at[c]) * (pair.to.at[c] - pair.from.at[c]);
      }
      shortest = std::min(shortest, std::sqrt(sum));
      pairs.rows.push_back(pair);
    }
    if (rng.below(2)) {
      w.of_span = rng.scaled(0.01, 8000);
      w.sag = std::min(w.of_span, rng.scaled(0.001, w.of_span * 1.2));
    }
    else {
      /* now and then as large as the shortest span */
      w.sag = std::max(0.001, std::min(shortest * 0.99999, rng.scaled(0.001, shortest * 1.2)));
    }
    /* those without room are tried alone */
    for (int i = int(pairs.rows.size()) - 1; i >= 0; i--) {
      if (is_too_deep(pairs.rows[size_t(i)], w)) {
        UT_CHECK(b.refuses({{pairs.rows[size_t(i)]}}, w, "but a body only has room for 8192 m"));
        pairs.rows.erase(pairs.rows.begin() + i);
        tally.too_deep++;
      }
      else if (is_too_steep(pairs.rows[size_t(i)], w, tally)) {
        UT_CHECK(b.refuses({{pairs.rows[size_t(i)]}}, w,
                           "it is so steep, with so much sag, that its points can't be calculated to 1 mm"));
        pairs.rows.erase(pairs.rows.begin() + i);
      }
    }
    const Collection &made = b.of(pairs, w);
    const Placements wires = placements_of(made, PlacementRows::Instances);
    UT_CHECK(made.size() == int(pairs.rows.size()));
    for (int row = 0; row < made.size(); row++) {
      check_wire(pairs.rows[size_t(row)], w, wires, row, tally);
    }
    if (made.size() > 0) {
      check_saved(rng, form, body_of(made, rng.below(made.size())));
    }
    done += int(made.size()) + 1;
  }
  printf("%d wires, %d with their lowest point between the ends, %d refused as too deep, up to %.3g times as high as "
         "long\n  the end is off by %.3g mm at most, the curve by %.3g steps, the sag by %.3g steps\n",
         tally.made, tally.lowest_inside, tally.too_deep, tally.steepest, tally.end * 1000, tally.curve, tally.sag);
  if (tally.too_steep > 0) {
    printf("  %d refused as too steep: at least %.3g times as high as long and %.4g m high\n", tally.too_steep,
           tally.slope, tally.height);
  }
}

/* A line of poles in all directions. One pole moves, and only the wires that hang from it change. */
void test_moved_poles(uint64_t seed, int count)
{
  Rng rng(seed);
  WireBench b;
  for (int round = 0; round < count; round++) {
    std::vector<Frame> poles;
    const int size = 3 + rng.below(20);
    double at[3] = {0, 0, 0};
    for (int i = 0; i < size; i++) {
      poles.push_back(random_frame(rng, at));
      at[0] += rng.between(5, 60);
      at[1] += rng.between(-40, 40);
      at[2] += rng.between(-5, 5);
    }
    const auto line = [&] {
      PairTable pairs;
      for (int i = 0; i + 1 < size; i++) {
        pairs.rows.push_back({poles[size_t(i)], poles[size_t(i + 1)]});
      }
      return pairs;
    };
    const Collection before = b.of(line(), {0.5, 0.01, 40});
    const int moved = rng.below(size);
    poles[size_t(moved)].at[rng.below(3)] += rng.between(0.01, 2);
    const Collection &after = b.of(line(), {0.5, 0.01, 40});
    UT_CHECK(before.ids()->hash() == after.ids()->hash() && before.draw_keys()->hash() == after.draw_keys()->hash());
    for (int i = 0; i + 1 < size; i++) {
      const bool same_wire = prototype_in(*before.find(kPrototypeColumn), i).hash() ==
                             prototype_in(*after.find(kPrototypeColumn), i).hash();
      const bool same_frame =
          frame_text(frame_in(*before.find(kFrameColumn), i)) == frame_text(frame_in(*after.find(kFrameColumn), i));
      UT_CHECK((same_wire && same_frame) == (i != moved && i + 1 != moved));
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  const int count = argc > 1 ? std::max(1, atoi(argv[1])) : 1500;
  test_random(20261224, count);
  test_moved_poles(5, std::max(1, count / 100));
  return ut_test_end();
}
