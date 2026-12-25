/* shape/: face.openings on random buildings, against the full check of body.finish, which finds every face that crosses
 * or touches another one (docs/plans/2026-12-24-simple-building/proof.md, "Other tests").
 *
 *   test_shape_openings_random                    a small number of buildings
 *   test_shape_openings_random --cases N [SEED]   N buildings, with counts
 *   test_shape_openings_random --case SEED        one building, with what is in it
 *
 * Whatever the op accepts has to pass. What it refuses is cut without its checks, and the test counts how much of that
 * the full check would have accepted. */

#include "support/shape_openings.h"
#include "support/splitmix64.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

class Random {
public:
  explicit Random(uint64_t seed) : rng_(seed) {}
  double unit()
  {
    return double(rng_.next() >> 11) * 0x1p-53;
  }
  double in(double low, double high)
  {
    return low + (high - low) * unit();
  }
  int below(int n)
  {
    return int(unit() * n);
  }
  bool chance(double p)
  {
    return unit() < p;
  }

private:
  litestl::test::SplitMix64 rng_;
};

/* ---- Buildings ---- */

bool is_profile(const Outline &outline)
{
  Vector<shape::Corner> corners;
  for (const OutlineCorner &c : outline) {
    corners.append(shape::Corner{c.key.c_str(), test_id("corner", c.key.c_str()), c.x, c.y, c.ring});
  }
  string why;
  return bool(shape::make_profile(std::move(corners), why));
}

Outline random_outline(Random &r)
{
  Outline out;
  const double w = r.in(3, 20), h = r.in(3, 15);
  switch (r.below(5)) {
  case 0:
    out = {{"a", 0, 0}, {"b", w, 0}, {"c", w, h}, {"d", 0, h}};
    break;
  case 1: {
    /* an L whose arms may be narrow */
    const double x = r.in(0.4, w - 0.4), y = r.in(0.4, h - 0.4);
    out = {{"a", 0, 0}, {"b", w, 0}, {"c", w, y}, {"d", x, y}, {"e", x, h}, {"f", 0, h}};
    break;
  }
  case 2: {
    const double x = r.in(0.3, w / 2 - 0.3), X = r.in(w / 2 + 0.3, w - 0.3);
    const double y = r.in(0.3, h / 2 - 0.3), Y = r.in(h / 2 + 0.3, h - 0.3);
    out = {{"a", 0, 0},    {"b", w, 0},    {"c", w, h},    {"d", 0, h},
           {"p", x, y, 1}, {"q", x, Y, 1}, {"r", X, Y, 1}, {"s", X, y, 1}};
    break;
  }
  default: {
    /* corners at growing angles and any distance, so with sharp ones among them */
    do {
      out.clear();
      const int corners = 3 + r.below(6);
      for (int i = 0; i < corners; i++) {
        const double angle = (i + r.in(-0.4, 0.4)) * 6.283185307179586 / corners, far = r.in(1.5, 10);
        out.push_back({std::string(1, char('a' + i)), far * std::cos(angle), far * std::sin(angle)});
      }
    } while (!is_profile(out));
    break;
  }
  }
  return r.chance(0.5) ? turned(out, r.in(0, 6.3)) : out;
}

/* Openings in some of the walls of the shape `s`. Most are in order, and some are too close to something. */
OpeningTable random_openings(Random &r, const Shape &s, double wrong)
{
  OpeningTable out;
  out.kinds = r.chance(0.8);
  for (int face = 0; face < s.faces().size(); face++) {
    shape::WallFrame wall;
    /* rarely in a wall that has holes, and in the panes and reveals of a first call */
    const bool is_new = s.loops()->loops_of(face) == 1 && s.thickness(face) == 0 && s.face_class(face) != "reveal";
    const double chance = !is_new ? 0.03 : s.face_class(face) == "wall" ? 0.6 : 0.2;
    if (!r.chance(chance) || !shape::find_wall(s, face, wall)) {
      continue;
    }
    const double length = wall.length * shape::kStep, height = (wall.high - wall.low) * shape::kStep;
    const int bays = 1 + r.below(length > 6 ? 5 : 2);
    for (int bay = 0; bay < bays; bay++) {
      const double from = length * bay / bays + 0.0201, to = length * (bay + 1) / bays - 0.0201;
      if (to - from < 0.05 || height < 0.1) {
        continue;
      }
      double left = r.in(from, to - 0.02), right = r.in(left + 0.015, to);
      double low = r.chance(0.2) ? 0.02 : r.in(0.02, height * 0.6), high = r.in(low + 0.015, height - 0.02);
      if (r.chance(wrong)) {
        /* about 2 cm away from an edge, or anywhere */
        switch (r.below(4)) {
        case 0:
          left = r.in(-0.02, 0.05);
          break;
        case 1:
          high = height - r.in(-0.02, 0.05);
          break;
        case 2:
          low = r.in(-0.02, 0.05);
          break;
        default:
          left = r.in(0, length);
          right = left + r.in(0.02, length / 2);
        }
      }
      if (!(right - left > 0.011 && high - low > 0.011)) {
        continue;
      }
      out.rows.push_back({"", (left + right) / 2, low, right - left, high - low, r.chance(0.2) ? "door" : "",
                          r.chance(0.1), "", face});
    }
  }
  return out;
}

double random_depth(Random &r)
{
  const double p = r.unit();
  return p < 0.2 ? 0 : p < 0.7 ? r.in(0.01, 0.3) : p < 0.95 ? r.in(0.3, 1.5) : r.in(1.5, 15);
}

struct Case {
  CutPlan plan;
  /** Whether an opening has no pane. */
  bool open = false;
};

/* The second table is made for the shape that the first one gave, as far as that could be cut. */
Case random_case(uint64_t seed)
{
  Random r(seed);
  Case out;
  Building &b = out.plan.building;
  b.outline = random_outline(r);
  const int storeys = 1 + r.below(3);
  for (int i = 0; i < storeys; i++) {
    b.storeys.push_back({i, r.in(2.2, 4)});
  }
  b.base = r.chance(0.3) ? r.in(-3, 3) : 0;
  b.parapet = r.chance(0.4) ? r.in(0.3, 1.2) : 0;
  const double wrong = r.chance(0.3) ? 0.2 : 0;
  const int cuts = r.chance(0.4) ? 2 : 1;
  for (int i = 0; i < cuts; i++) {
    CutBench before(out.plan, false);
    if (!before.attempt()) {
      break;
    }
    out.plan.cuts.push_back({random_openings(r, before.shape(0), wrong), random_depth(r)});
    for (const OpeningEntry &e : out.plan.cuts.back().table.rows) {
      out.open = out.open || (e.open && out.plan.cuts.back().table.kinds);
    }
  }
  return out;
}

/* ---- Counting ---- */

enum Reason { kEdge, kClose, kMeet, kReasons };
constexpr const char *kReasonNames[kReasons] = {"too close to an edge", "too close to a hole of the wall",
                                                "meets another face or opening"};

struct Counts {
  int cases = 0, openings = 0, accepted = 0, with_open = 0, two_calls = 0, bent = 0;
  int refused[kReasons] = {}, too_strict[kReasons] = {}, strict_with_open = 0;
};

int reason_of(const std::string &message)
{
  const char *const parts[kReasons] = {" edge: ", "0.02 m between them", "that meet"};
  for (int i = 0; i < kReasons; i++) {
    if (message.find(parts[i]) != std::string::npos) {
      return i;
    }
  }
  return -1;
}

void print_case(const Case &c)
{
  for (const OutlineCorner &p : c.plan.building.outline) {
    fprintf(stderr, "    %s %.17g,%.17g ring %d\n", p.key.c_str(), p.x, p.y, int(p.ring));
  }
  for (const CutStep &cut : c.plan.cuts) {
    fprintf(stderr, "    depth %.17g\n", cut.depth);
    for (const OpeningEntry &e : cut.table.rows) {
      fprintf(stderr, "      face %d: x %.17g, y %.17g, %.17g by %.17g%s\n", e.face, e.x, e.y, e.width, e.height,
              e.open && cut.table.kinds ? ", open" : "");
    }
  }
}

void run_case(uint64_t seed, Counts &n, bool print)
{
  const Case c = random_case(seed);
  n.cases++;
  CutBench b(c.plan);
  const bool ok = b.attempt();
  const std::string error = ok ? "" : b.r.error.describe().c_str();
  if (print) {
    fprintf(stderr, "  case %llu: %s\n", (unsigned long long)seed, ok ? "accepted" : error.c_str());
    print_case(c);
  }
  if (ok) {
    n.accepted++;
    n.with_open += c.open;
    n.two_calls += c.plan.cuts.size() == 2;
    n.bent += b.whole_number(2) > 0;
    for (const CutStep &cut : c.plan.cuts) {
      n.openings += int(cut.table.rows.size());
    }
    return;
  }
  const int reason = reason_of(error);
  if (error.find("face.openings: ") == std::string::npos || reason < 0) {
    fprintf(stderr, "case %llu: %s\n", (unsigned long long)seed, error.c_str());
    UT_CHECK(false);
    return;
  }
  n.refused[reason]++;
  CutBench without(c.plan, true, false);
  if (without.attempt()) {
    n.too_strict[reason]++;
    if (reason == kMeet) {
      n.strict_with_open += c.open;
      printf("  refused without need, case %llu: %s\n", (unsigned long long)seed, error.c_str());
    }
  }
}

void print_counts(const Counts &n)
{
  printf("%d buildings: %d accepted with %d openings (%d with an open one, %d with two calls, %d with bent faces)\n",
         n.cases, n.accepted, n.openings, n.with_open, n.two_calls, n.bent);
  for (int i = 0; i < kReasons; i++) {
    printf("  refused, %-32s %7d, of which the full check accepts %d\n", kReasonNames[i], n.refused[i],
           n.too_strict[i]);
  }
  printf("  of the last kind, %d have an open opening\n", n.strict_with_open);
}

} // namespace

int main(int argc, char **argv)
{
  Counts n;
  if (argc == 3 && !strcmp(argv[1], "--case")) {
    run_case(strtoull(argv[2], nullptr, 10), n, true);
    print_counts(n);
    return ut_test_end();
  }
  const bool many = argc >= 3 && !strcmp(argv[1], "--cases");
  const int cases = many ? atoi(argv[2]) : 400;
  const uint64_t seed = argc >= 4 ? strtoull(argv[3], nullptr, 10) : 1;
  for (int i = 0; i < cases && failures() < 10; i++) {
    run_case(seed + uint64_t(i), n, false);
  }
  print_counts(n);
  UT_CHECK(n.accepted > cases / 4 && n.refused[kEdge] > 0 && n.refused[kClose] > 0 && n.refused[kMeet] > 0);
  UT_CHECK(n.too_strict[kMeet] * 50 < n.refused[kMeet]);
  return ut_test_end();
}
