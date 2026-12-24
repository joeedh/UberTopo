/* shape/: the type `profile`, and the ops profile.make, profile.rect and frame.fit (docs/plans/
 * 2026-12-24-simple-building/ops.md, "Outlines").
 *
 *   test_shape_profile            all tests
 *   test_shape_profile --hashes   prints the hashes that every compiler has to give, after a change
 *   test_shape_profile --times    measures; nothing is compared with a limit */

#include "support/proc_data.h"
#include "support/proc_sizes.h"
#include "support/shape_bench.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::kNearly, shape::kStep, shape::to_steps;

namespace {

using Kind = ValueSlot::Kind;
using Corners = std::vector<CornerEntry>;

const Corners kSquare = {{"a", 0, 0}, {"b", 4, 0}, {"c", 4, 3}, {"d", 0, 3}};

/* profile.make, and frame.fit behind it. The outputs: the profile, the fitted one, its frame. */
struct Outlines : ShapeBench {
  Outlines()
  {
    DefMaker d(*table, "d1");
    const std::string made = d.add("profile.make", {}), fitted = d.add("frame.fit", {{"profile", made}});
    d.out("profile", made);
    d.out("profile", fitted);
    d.out("frame", other_output(fitted, "frame"));
    use_defs(*this, {&d});
  }
  void give(const Corners &corners)
  {
    set("d1", 1, corner_list(corners));
  }
  std::string of(const Corners &corners)
  {
    give(corners);
    run_ok();
    return corners_text(profile(0));
  }
  bool refuses(const Corners &corners, const char *part)
  {
    give(corners);
    return fails(ErrorCode::OpFailed, part);
  }
};

Corners with(Corners a, const Corners &b)
{
  a.insert(a.end(), b.begin(), b.end());
  return a;
}
Corners reversed(Corners a)
{
  std::reverse(a.begin(), a.end());
  return a;
}
Corners turned(Corners corners, double angle, double x, double y)
{
  const double c = std::cos(angle), s = std::sin(angle);
  for (CornerEntry &p : corners) {
    const double px = p.x, py = p.y;
    p.x = c * px - s * py + x;
    p.y = s * px + c * py + y;
  }
  return corners;
}

/* ---- profile.make ---- */

void test_make()
{
  Outlines b;
  UT_CHECK(is_text(b.of(kSquare), "a 0,0 b 4,0 c 4,3 d 0,3"));
  const Profile &p = b.profile(0);
  UT_CHECK(p.size() == 4 && p.rings() == 1 && p.start(1) == 4 && p.next(3) == 0 && p.next(1) == 2);
  /* the outer ring is turned, and keeps its first corner */
  UT_CHECK(is_text(b.of(reversed(kSquare)), "d 0,3 a 0,0 b 4,0 c 4,3"));

  /* holes: turned the other way, by their numbers, wherever their corners are in the list */
  const Corners left = {{"p", 0.5, 0.5, 7}, {"q", 1, 0.5, 7}, {"r", 1, 1, 7}};
  const Corners right = {{"s", 3, 2, 2}, {"t", 3, 2.5, 2}, {"u", 3.5, 2.5, 2}};
  const char *want = "a 0,0 b 4,0 c 4,3 d 0,3 | s 3,2 t 3,2.5 u 3.5,2.5 | p 0.5,0.5 r 1,1 q 1,0.5";
  UT_CHECK(is_text(b.of(with(with(kSquare, left), right)), want));
  UT_CHECK(is_text(b.of(with(with(left, kSquare), right)), want));
  UT_CHECK(b.profile(0).rings() == 3 && b.profile(0).ring(9) == 2 && b.profile(0).next(9) == 7);

  /* -0 and sizes that the predicates don't take */
  UT_CHECK(is_text(b.of({{"a", -0.0, 1e-300}, {"b", 4, -1e-60}, {"c", 4, 3}}), "a 0,0 b 4,0 c 4,3"));

  /* corners straight between others are no fault */
  UT_CHECK(is_text(b.of({{"a", 0, 0}, {"m", 2, 0}, {"b", 4, 0}, {"c", 4, 3}}), "a 0,0 m 2,0 b 4,0 c 4,3"));
  /* 1 cm, also where rounding makes a little less of it */
  UT_CHECK(5.01 - 5.0 < 0.01);
  b.of({{"a", 0, 0}, {"b", 5, 0}, {"c", 5.01, 0}, {"d", 5.01, 3}});
}

void test_refusals()
{
  Outlines b;
  UT_CHECK(b.refuses({}, "profile.make: there are no corners"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1, 0}}, "profile.make: the outer ring has fewer than three corners"));
  UT_CHECK(b.refuses(with(kSquare, {{"p", 1, 1, 1}, {"q", 2, 1, 1}}),
                     "the hole with the corner \"p\" has fewer than three corners"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"", 1, 0}, {"c", 1, 1}}, "profile.make: a corner has an empty key"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"a", 1, 0}, {"c", 1, 1}}, "\"a\""));
  UT_CHECK(b.refuses({{"a", 0, 0, -1}, {"b", 1, 0}, {"c", 1, 1}}, "the corner \"a\" has the ring -1"));
  UT_CHECK(b.refuses({{"a", 0, 0, 1}, {"b", 1, 0, 1}, {"c", 1, 1, 1}}, "no corner has the ring 0"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1e8, 0}, {"c", 1, 1}}, "the corner \"b\" is more than 67108864 m"));
  Corners many;
  for (int i = 0; i <= shape::kMaxCorners; i++) {
    many.push_back({std::to_string(i), double(i), i % 2 * 1.0});
  }
  UT_CHECK(b.refuses(many, "profile.make: there are more than 4096 corners"));

  /* short sides */
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 4, 0}, {"c", 4, 0.009}, {"d", 0, 3}},
                     "the side from \"b\" to \"c\" is 0.009 m long, which is less than 1 cm"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 4, 0}, {"c", 0, 0}}, "the side from \"c\" to \"a\" is 0 m long"));

  /* crossings, and sides that touch or lie on each other */
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 4, 3}, {"c", 4, 0}, {"d", 0, 3}},
                     "the side from \"a\" to \"b\" and the side from \"c\" to \"d\" cross or touch"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 4, 0}, {"c", 4, 3}, {"d", 2, 0}, {"e", 0, 3}}, "cross or touch"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 4, 0}, {"c", 2, 0}, {"d", 2, 3}}, "cross or touch"));
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 1, 0}, {"c", 2, 0}}, "cross or touch"));
  UT_CHECK(b.refuses(with(kSquare, {{"p", 3, 1, 1}, {"q", 5, 1, 1}, {"r", 3, 2, 1}}), "cross or touch"));
  UT_CHECK(b.refuses(with(kSquare, {{"p", 0, 0, 1}, {"q", 2, 1, 1}, {"r", 1, 2, 1}}), "cross or touch"));

  /* a corner 0.03 mm from another wall, which could be rounded onto it */
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 4, 0}, {"c", 4, 3}, {"d", 2, 0.00003}, {"e", 0, 3}},
                     "the corner \"d\" is 3e-05 m from the side from \"a\" to \"b\", which is less than 1 cm"));
  /* a narrow neck between two halls: no side is short, and no corner close to another corner */
  const auto neck = [](double gap) {
    return Corners{{"a", 0, 0}, {"b", 4, 0}, {"c", 5, 1 - gap / 2}, {"d", 6, 0}, {"e", 10, 0},
                   {"f", 10, 2}, {"g", 6, 2}, {"h", 5.2, 1 + gap / 2}, {"i", 4, 2}, {"j", 0, 2}};
  };
  UT_CHECK(b.refuses(neck(-0.3), "cross or touch"));
  UT_CHECK(b.refuses(neck(-0.17), "profile.make: the corner \"c\" is 0.00"));
  UT_CHECK(b.of(neck(-0.1)).size() > 0);
  /* a spike */
  UT_CHECK(b.refuses({{"a", 0, 0}, {"b", 4, 0}, {"c", 0, 0.009}, {"d", -1, 2}}, 
                     "the corner \"a\" is 0.008999"));
  /* a hole close to the wall, and holes close to each other */
  UT_CHECK(b.refuses(with(kSquare, {{"p", 1, 0.009, 1}, {"q", 2, 1, 1}, {"r", 1, 1, 1}}),
                     "the corner \"p\" is 0.009 m from the side from \"a\" to \"b\""));

  /* holes in the wrong place */
  UT_CHECK(b.refuses(with(kSquare, {{"p", 5, 1, 1}, {"q", 6, 1, 1}, {"r", 5, 2, 1}}),
                     "the hole with the corner \"p\" isn't inside the outer ring"));
  UT_CHECK(b.refuses(with(kSquare, {{"p", -1, -1, 1}, {"q", 6, -1, 1}, {"r", 6, 6, 1}, {"s", -1, 6, 1}}),
                     "the hole with the corner \"p\" isn't inside the outer ring"));
  const Corners big = {{"p", 0.5, 0.5, 1}, {"q", 3.5, 0.5, 1}, {"r", 3.5, 2.5, 1}, {"s", 0.5, 2.5, 1}};
  const Corners small = {{"t", 1, 1, 2}, {"u", 2, 1, 2}, {"v", 1, 2, 2}};
  UT_CHECK(b.refuses(with(with(kSquare, big), small),
                     "the hole with the corner \"t\" is inside the hole with the corner \"p\""));
}

/* Against a slow check of its own: random corners, of which a part gives a correct outline. */
void test_random_outlines()
{
  struct Point {
    double x, y;
  };
  const auto distance = [](Point p, Point a, Point b) {
    const double x = b.x - a.x, y = b.y - a.y;
    const double t = std::min(1.0, std::max(0.0, ((p.x - a.x) * x + (p.y - a.y) * y) / (x * x + y * y)));
    return std::hypot(p.x - a.x - t * x, p.y - a.y - t * y);
  };
  const auto side = [](Point a, Point b, Point c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
  Outlines b;
  Random rng(11);
  int good = 0, refused = 0;
  for (int round = 0; round < 3000; round++) {
    const int n = 3 + rng.below(5);
    Corners corners;
    std::vector<Point> p;
    for (int i = 0; i < n; i++) {
      /* whole numbers of 5 mm in a square of 15 cm: exact cases are common, and so are close ones */
      p.push_back({rng.below(30) * 0x1p-8, rng.below(30) * 0x1p-8});
      corners.push_back({std::string(1, char('a' + i)), p[i].x, p[i].y});
    }
    bool fine = true;
    double area = 0;
    for (int i = 0; i < n; i++) {
      const Point a = p[i], c = p[(i + 1) % n];
      area += a.x * c.y - a.y * c.x;
      fine = fine && std::hypot(c.x - a.x, c.y - a.y) >= 0.01;
      for (int j = 0; fine && j < n; j++) {
        if (j != i && j != (i + 1) % n) {
          fine = distance(p[j], a, c) >= 0.01;
        }
        const Point e = p[j], f = p[(j + 1) % n];
        if (j != i && (j + 1) % n != i && j != (i + 1) % n) {
          /* the products are exact for these numbers */
          fine = fine && !(side(a, c, e) * side(a, c, f) < 0 && side(e, f, a) * side(e, f, c) < 0);
        }
      }
    }
    b.give(corners);
    const bool made = b.attempt();
    if (made != fine) {
      fprintf(stderr, "  round %d: %s\n", round, made ? "made" : b.r.error.describe().c_str());
    }
    UT_CHECK(made == fine);
    if (made) {
      double again = 0;
      const Profile &q = b.profile(0);
      for (int i = 0; i < q.size(); i++) {
        again += q.x(i) * q.y(q.next(i)) - q.y(i) * q.x(q.next(i));
      }
      UT_CHECK(again == std::fabs(area) && q.key(0) == "a");
    }
    (made ? good : refused)++;
  }
  printf("  profile.make: %d random outlines made, %d refused\n", good, refused);
  UT_CHECK(good > 300 && refused > 300);
}

/* ---- profile.rect, ids and draw keys ---- */

void test_rect()
{
  const auto rect = [](double width, double depth) {
    DefMaker d(shape_table(), "d1");
    d.out("profile", d.add("profile.rect", {{"width", number(width)}, {"depth", number(depth)}}));
    return ShapeBench(d);
  };
  ShapeBench b = rect(12, 8.5);
  b.run_ok();
  UT_CHECK(is_text(corners_text(b.profile(0)), "a 0,0 b 12,0 c 12,8.5 d 0,8.5"));
  UT_CHECK(rect(0.005, 8).fails(ErrorCode::OpFailed, "profile.rect: width is 0.005, but has to be at least 0.01 m"));
  UT_CHECK(rect(8, -3).fails(ErrorCode::OpFailed, "profile.rect: depth is -3, but has to be at least 0.01 m"));
  UT_CHECK(rect(1e9, 3).fails(ErrorCode::OpFailed, "profile.rect: the corner \"b\" is more than"));
  ShapeBench small = rect(0.01, 0.01);
  small.run_ok();

  /* both ops give a corner the draw key of its key, and frame.fit keeps it and the id */
  DefMaker d(shape_table(), "d1");
  const std::string made = d.add("profile.make", {{"corners", corner_list(reversed(kSquare))}});
  const std::string fitted = d.add("frame.fit", {{"profile", made}});
  d.out("profile", made);
  d.out("profile", fitted);
  d.out("profile", d.add("profile.rect", {{"width", number(4)}, {"depth", number(3)}}));
  ShapeBench two;
  use_two_depths(two, d, {"profile", "profile", "profile"});
  two.run_ok();
  std::map<std::string, Hash128> keys;
  std::set<PersistentId> ids;
  for (int output = 0; output < 6; output++) {
    const Profile &p = two.profile(output);
    UT_CHECK(p.size() == 4);
    for (int i = 0; i < p.size(); i++) {
      const auto at = keys.insert({std::string(p.key(i)), p.draw_key(i)}).first;
      UT_CHECK(at->second == p.draw_key(i) && p.draw_key(i) == shape::corner_draw_key(p.key(i)));
      ids.insert(p.id(i));
    }
  }
  UT_CHECK(keys.size() == 4 && ids.size() == 4 * 2 * 2);
  for (int output = 0; output < 3; output++) {
    UT_CHECK(same_but_ids(two.profile(output).corners(), two.profile(output + 3).corners()));
  }
  UT_CHECK(two.profile(0).corners().ids()->hash() == two.profile(1).corners().ids()->hash());
}

/* An entry's id follows from its key: another order, and other corners, don't change it. */
void test_ids()
{
  Outlines b;
  b.of(kSquare);
  std::map<std::string, PersistentId> before;
  for (int i = 0; i < 4; i++) {
    before[std::string(b.profile(0).key(i))] = b.profile(0).id(i);
  }
  b.of({{"new", 2, -1}, {"b", 5, 0}, {"c", 4, 3}, {"d", 0, 3}, {"a", 0, 0}});
  const Profile &p = b.profile(0);
  for (int i = 0; i < 5; i++) {
    const auto at = before.find(std::string(p.key(i)));
    UT_CHECK(at == before.end() ? p.key(i) == "new" : at->second == p.id(i));
  }
}

/* ---- frame.fit ---- */

/* Each corner has to come back to where it was, through the frame. */
bool comes_back(const Profile &from, const Profile &fitted, const Frame &frame, double error)
{
  const FrameMatrix m = matrix_of(frame);
  bool good = from.size() == fitted.size();
  for (int i = 0; good && i < from.size(); i++) {
    const double p[3] = {fitted.x(i), fitted.y(i), 0};
    double out[3];
    m.point(p, out);
    good = std::fabs(out[0] - from.x(i)) < error && std::fabs(out[1] - from.y(i)) < error && out[2] == 0 &&
           from.id(i) == fitted.id(i) && from.key(i) == fitted.key(i) && from.ring(i) == fitted.ring(i);
  }
  return good;
}

void test_fit()
{
  Outlines b;
  /* along x already, but not at the origin */
  b.of({{"a", 10, 20}, {"b", 14, 20}, {"c", 14, 23}, {"d", 10, 23}});
  UT_CHECK(is_text(corners_text(b.profile(1)), "a 0,0 b 4,0 c 4,3 d 0,3"));
  UT_CHECK(b.frame(2).at[0] == 10 && b.frame(2).at[1] == 20 && b.frame(2).turn[0] == 1 && b.frame(2).turn[3] == 0);
  /* the longest side stands upright: an exact quarter turn */
  b.of({{"a", 0, 0}, {"b", 3, 0}, {"c", 3, 4}, {"d", 0, 4}});
  UT_CHECK(is_text(corners_text(b.profile(1)), "a 0,3 b 0,0 c 4,0 d 4,3"));
  UT_CHECK(b.frame(2).turn[0] == 1 && b.frame(2).turn[3] == 1);
  UT_CHECK(comes_back(b.profile(0), b.profile(1), b.frame(2), 1e-300));
  /* a square: the smallest key decides, wherever it is in the ring */
  b.of({{"d", 0, 0}, {"c", 2, 0}, {"b", 2, 2}, {"a", 0, 2}});
  UT_CHECK(is_text(corners_text(b.profile(1)), "d 2,0 c 2,2 b 0,2 a 0,0"));
  /* the sides of holes don't count */
  b.of({{"p", 0, 0}, {"q", 5, 0}, {"r", 5, 5}, {"s", 0, 5}, {"a", 0.5, 0.5, 1}, {"b", 1, 0.5, 1}, {"c", 1, 1, 1}});
  UT_CHECK(is_text(corners_text(b.profile(1)), "p 0,0 q 5,0 r 5,5 s 0,5 | a 0.5,0.5 c 1,1 b 1,0.5"));

  /* a side that is longer by more than a tenth of a step counts, one that is longer by less doesn't */
  for (const double more : {0.9, 1.1}) {
    b.of({{"a", 0, 0}, {"b", 4, 0}, {"c", 4 + more * kNearly, 3}, {"d", 0, 3}});
    UT_CHECK(b.profile(1).x(more < 1 ? 0 : 2) == 0 && b.profile(1).y(more < 1 ? 0 : 2) == 0);
    UT_CHECK(b.frame(2).turn[0] == (more < 1 ? 1 : 0));
    /* the coordinate is joined with the one beside it, or not */
    UT_CHECK((b.profile(1).x(1) == b.profile(1).x(2)) == (more < 1));
  }
  /* many corners that each lie close to the next: none moves by a tenth of a step */
  Corners slope = {{"a", 0, 0}, {"b", 10, 0}};
  for (int i = 0; i < 40; i++) {
    slope.push_back({"c" + std::to_string(i), 10 - i * 0.2, 5 + i * 0.4 * kNearly});
  }
  b.of(slope);
  std::set<double> heights;
  for (int i = 0; i < b.profile(1).size(); i++) {
    UT_CHECK(std::fabs(b.profile(1).y(i) - b.profile(0).y(i)) < kNearly);
    heights.insert(b.profile(1).y(i));
  }
  UT_CHECK(heights.size() == 15);
}

/* A rectangle at every angle comes out along the axes, the same way round, and on the same steps. The two dimensions
 * are half steps in every other case: which step such a corner goes to is open, but both ends of a wall go to one. */
void test_turned_rectangles()
{
  Outlines b;
  Random rng(23);
  int half_steps = 0, flipped = 0;
  double worst = 0;
  for (int round = 0; round < 10000; round++) {
    const int64_t w = 40000 + rng.below(200000), d = 20000 + rng.below(20000);
    const double half = round % 2 ? 0.5 : 0;
    const double width = (double(w) + half) * kStep, depth = (double(d) + half) * kStep;
    const double angle = rng.below(1 << 30) * (6.283185307179586 / (1 << 30));
    const Corners flat = {{"a", 0, 0}, {"b", width, 0}, {"c", width, depth}, {"d", 0, depth}};
    b.give(turned(flat, angle, rng.below(2000000) * 0.001 - 1000, rng.below(2000000) * 0.001 - 1000));
    b.run_ok();
    const Profile &p = b.profile(1);
    flipped += !(p.x(0) == 0 && p.y(0) == 0);
    UT_CHECK(p.x(0) == 0 && p.y(0) == 0 && p.y(1) == 0 && p.x(3) == 0 && p.x(1) == p.x(2) && p.y(2) == p.y(3));
    const int64_t x = to_steps(p.x(1)), y = to_steps(p.y(2));
    if (round % 2) {
      UT_CHECK((x == w || x == w + 1) && (y == d || y == d + 1));
      half_steps += (x == w) + (y == d); /* rounding took it below the half */
    }
    else {
      UT_CHECK(x == w && y == d);
    }
    UT_CHECK(comes_back(b.profile(0), p, b.frame(2), kNearly));
    worst = std::max({worst, std::fabs(p.x(1) - width), std::fabs(p.y(2) - depth)});
  }
  printf("  frame.fit: 10000 turned rectangles, %d flipped, largest error %.1e m; %d of 10000 half steps went down\n",
         flipped, worst, half_steps);
  UT_CHECK(half_steps > 1000 && half_steps < 9000 && worst < kNearly / 100);
}

/* An L with a courtyard: every wall lies along an axis, whatever the angle. */
void test_turned_plan()
{
  const Corners plan = {{"a", 0, 0}, {"b", 12.3, 0}, {"c", 12.3, 4.1}, {"d", 5.7, 4.1}, {"e", 5.7, 9.2}, {"f", 0, 9.2},
                        {"p", 1, 1, 1}, {"q", 3.3, 1, 1}, {"r", 3.3, 2.2, 1}, {"s", 1, 2.2, 1}};
  Outlines b;
  b.of(plan);
  const std::string flat = corners_text(b.profile(1));
  std::vector<int64_t> want;
  for (int i = 0; i < 10; i++) {
    want.push_back(to_steps(b.profile(1).x(i)));
    want.push_back(to_steps(b.profile(1).y(i)));
  }
  for (int round = 0; round < 1000; round++) {
    b.of(turned(plan, round * 0.0063, 5000.123, -7000.456));
    const Profile &p = b.profile(1);
    for (int i = 0; i < p.size(); i++) {
      const int j = p.next(i);
      UT_CHECK((p.x(i) == p.x(j)) != (p.y(i) == p.y(j)));
      UT_CHECK(to_steps(p.x(i)) == want[2 * i] && to_steps(p.y(i)) == want[2 * i + 1]);
    }
  }
}

/* ---- Units ---- */

void test_steps()
{
  UT_CHECK(to_steps(0) == 0 && to_steps(kStep) == 1 && to_steps(-kStep) == -1 && to_steps(1) == 8192);
  UT_CHECK(to_steps(0.5 * kStep) == 1 && to_steps(0.49 * kStep) == 0);
  /* half steps go up below 0 too */
  UT_CHECK(to_steps(-0.5 * kStep) == 0 && to_steps(-1.5 * kStep) == -1 && to_steps(-0.51 * kStep) == -1);
}

/* ---- The saved form ---- */

const Corners kWithHole = with(kSquare, {{"p", 1, 1, 1}, {"q", 2, 1, 1}, {"r", 1, 2, 1}});

ShapeBench feedback()
{
  DefMaker d(shape_table(), "d1");
  const std::string made = d.add("profile.make", {{"corners", corner_list(turned(kWithHole, 0.3, 100, 200))}});
  const std::string fitted = d.add("frame.fit", {{"profile", made}});
  const std::string read = d.add("feedback.read.profile", {{"initial", made}});
  d.add("feedback.write.profile", {{"pair", other_output(read, "pair")}, {"value", fitted}});
  d.out("profile", read);
  d.out("profile", fitted);
  return ShapeBench(d);
}

void test_saved()
{
  ShapeBench b = feedback();
  b.run_ok();
  const string saved = write_state(*b.table, b.state);
  State state;
  Error error;
  UT_CHECK(b.state.entries.size() == 1 && read_state(view(saved), *b.table, b.limits, state, error));
  UT_CHECK(hash_state(state) == hash_state(b.state) && write_state(*b.table, state) == saved);
  const Hash128 fitted = b.r.outputs[1].hash();
  b.state = state;
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() == fitted && b.r.dropped.size() == 0);

  const TypeFns &fns = b.table->type(b.table->find_type(shape::kProfileType))->fns;
  UT_CHECK(fns.complete());
  const ReadContext context{*b.table, Limits().max_depth};
  string bytes, why;
  const Profile &p = b.profile(1);
  fns.write(p, bytes);
  const std::string all(bytes.c_str(), bytes.size());
  const ObjectPtr again = fns.read(context, all, why);
  UT_CHECK(again && corners_text(static_cast<const Profile &>(*again)) == corners_text(p));
  /* no beginning of it is a profile, and a changed byte is refused or gives another value */
  for (size_t size = 0; size < all.size(); size++) {
    UT_CHECK(!fns.read(context, std::string_view(all).substr(0, size), why) && why.size() > 0);
  }
  UT_CHECK(!fns.read(context, all + '\0', why));
  const auto hash = [&](const Object &v) {
    Hasher128 h(ident::tag::TestOnly);
    fns.hash(v, h);
    return h.finish();
  };
  int read = 0;
  for (size_t at = 0; at < all.size(); at++) {
    for (const int flip : {1, 128}) {
      std::string other = all;
      other[at] = char(other[at] ^ flip);
      const ObjectPtr v = fns.read(context, other, why);
      if (v) {
        string back;
        fns.write(*v, back);
        UT_CHECK(std::string(back.c_str(), back.size()) == other && !(hash(*v) == hash(p)));
        read++;
      }
    }
  }
  UT_CHECK(read > 0);

  /* what other tables of rows get */
  const auto refused = [&](const std::vector<shape::Corner> &corners, const char *part) {
    Vector<shape::Corner> list;
    for (const shape::Corner &c : corners) {
      list.append(c);
    }
    string text;
    fns.write(Profile(list), text);
    const bool good = !fns.read(context, view(text), why) && std::string(why.c_str()).find(part) != std::string::npos;
    if (!good) {
      fprintf(stderr, "  got: %s\n  wanted: %s\n", why.c_str(), part);
    }
    return good;
  };
  const auto corner = [](const char *key, double x, double y, int64_t ring = 0) {
    return shape::Corner{string(key), ident::derive(ident::tag::TestOnly, key, x, y), x, y, ring};
  };
  UT_CHECK(refused({}, "a profile has no corners"));
  UT_CHECK(refused({corner("a", 0, 0), corner("b", 0, 1), corner("c", 1, 0)}, "runs the wrong way"));
  UT_CHECK(refused({corner("a", 0, 0), corner("b", 1, 0), corner("c", 1, 1, 2)}, "aren't numbered"));
  UT_CHECK(refused({corner("a", 0, 0, 1), corner("b", 1, 0, 1), corner("c", 1, 1, 1)}, "aren't numbered"));
  UT_CHECK(refused({corner("a", 0, 0), corner("a", 1, 0), corner("c", 1, 1)}, "two corners have the key \"a\""));
  UT_CHECK(refused({corner("", 0, 0), corner("b", 1, 0), corner("c", 1, 1)}, "empty key"));
  UT_CHECK(refused({corner("a", -0.0, 0), corner("b", 1, 0), corner("c", 1, 1)}, "one form"));
  UT_CHECK(refused({corner("a", 0, 0), corner("b", 1e60, 0), corner("c", 1, 1)}, "from the origin"));
  UT_CHECK(refused({corner("a", 0, 0), corner("b", 1, 0), corner("c", 1, 0.004)}, "0.004 m long"));

  /* a table of another kind, and one with other draw keys */
  Rows rows;
  rows.add(ident::derive(ident::tag::TestOnly, 1), {});
  string text;
  coll_fns().write(Collection(std::move(rows)), text);
  UT_CHECK(!fns.read(context, view(text), why) && view(why) == "a profile has other columns than key, ring, x and y");
}

Corners circle(int corners)
{
  Corners out;
  for (int i = 0; i < corners; i++) {
    const double angle = i * (6.283185307179586 / corners);
    out.push_back({"corner " + std::to_string(i), 100 * std::cos(angle), 100 * std::sin(angle)});
  }
  return out;
}

void test_size()
{
  Outlines b;
  b.of(circle(2000));
  UT_CHECK(good_size("two profiles of 2000 corners", measure(b)));
  Outlines small;
  small.of(kSquare);
  UT_CHECK(good_size("two profiles of 4 corners", measure(small)));
}

void test_table()
{
  OpTable bare;
  string why;
  UT_CHECK(!shape::add_profile_ops(bare, why) &&
           view(why) == "the ops on profiles need the types coll and frame in the table first");
  for (const char *name : {"profile.make", "profile.rect", "frame.fit"}) {
    UT_CHECK(shape_table().op(shape_table().find_op(name))->tier == OpTier::Exact);
  }
}

/* profile.make and frame.fit together, without the cache. */
void print_times()
{
  for (const int corners : {4, 100, 1000, 4096}) {
    Outlines b;
    b.give(corners == 4 ? kSquare : circle(corners));
    const double ms = median_ms(9, [&] {
      b.cache.clear();
      b.run_ok();
    });
    printf("  %5d corners: %8.3f ms\n", corners, ms);
  }
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "660088819a3df581e9975b068262d3dd",
};

/* Outlines at angles that need no sine: turned by a Pythagorean triple. The outputs of the graph, then its state. */
std::vector<std::string> all_hashes()
{
  Hasher128 h(ident::tag::TestOnly);
  Outlines b;
  Random rng(77);
  for (int round = 0; round < 500; round++) {
    const double m = 2 + rng.below(50), n = 1 + rng.below(int(m) - 1), size = m * m + n * n;
    const double c = (m * m - n * n) / size, s = 2 * m * n / size;
    Corners corners = kWithHole;
    for (CornerEntry &p : corners) {
      const double x = p.x + 0.1 * p.y, y = p.y;
      p.x = c * x - s * y + m;
      p.y = s * x + c * y - n;
    }
    b.of(corners);
    for (const Datum &v : b.r.outputs) {
      h.h128(v.hash());
    }
  }
  std::vector<std::string> out;
  string text;
  append_hash(text, h.finish());
  out.push_back(text.c_str());
  return out;
}

void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  UT_CHECK(got.size() == std::size(kHashes));
  for (size_t i = 0; i < got.size() && i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_make();
  test_refusals();
  test_random_outlines();
  test_rect();
  test_ids();
  test_fit();
  test_turned_rectangles();
  test_turned_plan();
  test_steps();
  test_saved();
  test_size();
  test_table();
  test_hashes();
  return ut_test_end();
}
