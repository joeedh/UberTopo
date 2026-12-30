/* shape/: roof.pitched on random rectangles, against the full check of body.finish, which finds every face that crosses
 * or touches another one (docs/plans/2026-12-24-simple-building/ops.md).
 *
 *   test_shape_roof_random                    a small number of buildings
 *   test_shape_roof_random --cases N [SEED]   N buildings, with counts
 *   test_shape_roof_random --case SEED        one building, with what is in it
 *
 * Whatever the ops accept has to pass, and no face of it is bent if the rectangle is along the axes. Other outlines are
 * in test_shape_roof_outlines.cc. */

#include "support/shape_random.h"
#include "support/shape_roofs.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::kStep;

namespace {

/* ---- Buildings ---- */

struct Case {
  RoofPlan plan;
  double width, depth;
  /** Whether the rectangle isn't along the axes when it gets its roof. */
  bool slanted = false;
  /** Whether an opening after the roof is in the attic. */
  bool attic_cut = false;
};

/* The sides, in all proportions: some are equal, and some differ by a few steps or by about 1 cm. */
void random_sides(ShapeRandom &r, double &width, double &depth)
{
  width = r.chance(0.05) ? r.in(0.05, 1) : r.in(2, 20);
  switch (r.below(4)) {
  case 0:
    depth = r.chance(0.5) ? width : width + r.below(7) * kStep;
    break;
  case 1:
    depth = width + r.in(-0.03, 0.03);
    break;
  default:
    depth = r.in(2, 20);
  }
  if (r.chance(0.3)) {
    /* on the grid, so often an odd number of steps */
    width = std::round(width / kStep) * kStep;
    depth = std::round(depth / kStep) * kStep;
  }
}

CutStep random_cut(ShapeRandom &r, const RoofPlan &p)
{
  RoofBench b(p, false);
  if (!b.attempt()) {
    return {};
  }
  const double wrong = r.chance(0.1) ? 0.1 : 0;
  return {random_openings(r, b.shape(0), wrong), random_depth(r)};
}

Case random_case(uint64_t seed)
{
  ShapeRandom r(seed);
  Case out;
  RoofPlan &p = out.plan;
  random_sides(r, out.width, out.depth);
  const double w = out.width, h = out.depth;
  Outline &outline = p.building.outline;
  outline = {{"a", 0, 0}, {"b", w, 0}, {"c", w, h}, {"d", 0, h}};
  std::rotate(outline.begin(), outline.begin() + r.below(4), outline.end());
  const double x = r.chance(0.5) ? r.in(-500, 500) : 0, y = r.chance(0.5) ? r.in(-500, 500) : 0;
  for (OutlineCorner &c : outline) {
    c.x += x;
    c.y += y;
  }
  if (r.chance(0.5)) {
    outline = turned(outline, r.in(0, 6.3));
    p.fit = !r.chance(0.05);
    out.slanted = !p.fit;
  }
  const int storeys = 1 + r.below(4);
  for (int i = 0; i < storeys; i++) {
    p.building.storeys.push_back({i, r.in(2.2, 4)});
  }
  p.building.base = r.chance(0.3) ? r.in(-3, 3) : 0;
  p.kind = Roof(r.below(3));
  /* from nearly flat to very steep */
  p.pitch = r.chance(0.8) ? r.in(0.2, 2) : std::exp(r.in(std::log(1e-4), std::log(1e3)));
  p.roof = false;
  const int when = r.below(4); /* openings: none, before, after, both */
  if (when & 1) {
    p.before.push_back(random_cut(r, p));
  }
  p.roof = true;
  if (when & 2) {
    p.after.push_back(random_cut(r, p));
    RoofPlan bare = p;
    bare.after.clear();
    RoofBench b(bare, false);
    if (b.attempt()) {
      for (const OpeningEntry &e : p.after[0].table.rows) {
        out.attic_cut = out.attic_cut || b.shape(0).face_class(e.face) == "gable";
      }
    }
  }
  return out;
}

/* ---- Checks ---- */

/* The attic's volume against a formula. Each length may be off by about a step. */
bool good_volume(const Case &c, const Shape &s)
{
  const int attic = find_space(s, "attic");
  if (attic < 0) {
    return false;
  }
  const double narrow = std::min(c.width, c.depth), wide = std::max(c.width, c.depth);
  const double rise = c.plan.pitch * narrow * (c.plan.kind == kShed ? 1 : 0.5);
  const double want = c.plan.kind == kHip ? narrow * rise * (3 * wide - narrow) / 6 : narrow * rise * wide / 2;
  const double most = 4 * kStep * (narrow * wide + rise * (narrow + wide)) * (1 + c.plan.pitch) + 1e-6 * want;
  return near(space_volume(s, attic), want, most);
}

enum Reason { kSlanted, kFlat, kHigh, kOpening, kReasons };
constexpr const char *kReasonNames[kReasons] = {"a shed roof on a slanted rectangle", "too flat", "too high",
                                                "an opening"};

struct Counts {
  int cases = 0, accepted = 0, openings = 0, attic_cuts = 0, fitted = 0, apexes = 0, bent = 0;
  int kinds[3] = {}, cut_before = 0, cut_after = 0;
  int refused[kReasons] = {};
};

int reason_of(const std::string &message)
{
  const char *const parts[kReasons] = {"roof.pitched: the face \"roof\"", "m above the eaves", "m above 0",
                                       "face.openings: "};
  for (int i = 0; i < kReasons; i++) {
    if (message.find(parts[i]) != std::string::npos) {
      return i;
    }
  }
  return -1;
}

void print_case(const Case &c)
{
  const RoofPlan &p = c.plan;
  fprintf(stderr, "    kind %d, pitch %.17g, base %.17g, %.17g by %.17g%s\n", int(p.kind), p.pitch, p.building.base,
          c.width, c.depth, p.fit ? ", through frame.fit" : "");
  for (const OutlineCorner &q : p.building.outline) {
    fprintf(stderr, "    %s %.17g,%.17g\n", q.key.c_str(), q.x, q.y);
  }
  for (const auto *steps : {&p.before, &p.after}) {
    for (const CutStep &cut : *steps) {
      fprintf(stderr, "    %s the roof, depth %.17g\n", steps == &p.before ? "before" : "after", cut.depth);
      for (const OpeningEntry &e : cut.table.rows) {
        fprintf(stderr, "      face %d: x %.17g, y %.17g, %.17g by %.17g%s\n", e.face, e.x, e.y, e.width, e.height,
                e.open && cut.table.kinds ? ", open" : "");
      }
    }
  }
}

void run_case(uint64_t seed, Counts &n, bool print)
{
  const Case c = random_case(seed);
  const RoofPlan &p = c.plan;
  const int before = failures();
  n.cases++;
  RoofBench b(p);
  const bool ok = b.attempt();
  const std::string error = ok ? "" : b.r.error.describe().c_str();
  if (ok) {
    n.accepted++;
    n.kinds[p.kind]++;
    n.fitted += p.fit;
    n.attic_cuts += c.attic_cut;
    n.cut_before += p.before.size() && p.before[0].table.rows.size();
    n.cut_after += p.after.size() && p.after[0].table.rows.size();
    for (const auto *steps : {&p.before, &p.after}) {
      for (const CutStep &cut : *steps) {
        n.openings += int(cut.table.rows.size());
      }
    }
    n.bent += b.bent() > 0;
    UT_CHECK(c.slanted || b.bent() == 0);
    /* a slanted square has no gables, whatever its kind is */
    const bool square = c.slanted && p.kind == kGable && std::fabs(c.width - c.depth) < 0.1;
    UT_CHECK(c.attic_cut || square || good_volume(c, b.made()));
    if (p.kind == kHip) {
      n.apexes += b.made().places()->size() == b.block().places()->size() + 1 && p.after.empty();
    }
  }
  else {
    const int reason = reason_of(error);
    UT_CHECK(reason >= 0);
    UT_CHECK(reason != kSlanted || (c.slanted && p.kind == kShed));
    n.refused[reason < 0 ? 0 : reason]++;
  }
  if (print || failures() != before) {
    fprintf(stderr, "  case %llu: %s\n", (unsigned long long)seed, ok ? "accepted" : error.c_str());
    print_case(c);
  }
}

void print_counts(const Counts &n)
{
  printf("%d buildings: %d accepted (%d gable, %d hip, %d shed), %d with bent faces\n", n.cases, n.accepted,
         n.kinds[kGable], n.kinds[kHip], n.kinds[kShed], n.bent);
  printf("  %d openings, in %d buildings before the roof and in %d after it, in %d of them in the attic\n", n.openings,
         n.cut_before, n.cut_after, n.attic_cuts);
  printf("  %d through frame.fit, at least %d pyramids\n", n.fitted, n.apexes);
  for (int i = 0; i < kReasons; i++) {
    printf("  refused, %-34s %6d\n", kReasonNames[i], n.refused[i]);
  }
}

} // namespace

int main(int argc, char **argv)
{
  Counts n;
  if (argc == 3 && !strcmp(argv[1], "--case")) {
    run_case(strtoull(argv[2], nullptr, 10), n, true);
    return ut_test_end();
  }
  const bool many = argc >= 3 && !strcmp(argv[1], "--cases");
  const int cases = many ? atoi(argv[2]) : 400;
  const uint64_t seed = argc >= 4 ? strtoull(argv[3], nullptr, 10) : 1;
  for (int i = 0; i < cases && failures() < 10; i++) {
    run_case(seed + uint64_t(i), n, false);
  }
  print_counts(n);
  UT_CHECK(n.accepted > cases / 2 && n.cut_before > 0 && n.cut_after > 0 && n.attic_cuts > 0 && n.apexes > 0);
  for (int i = 0; i < 3; i++) {
    UT_CHECK(n.kinds[i] > cases / 10);
  }
  return ut_test_end();
}
