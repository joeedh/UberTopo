/* implicit/eval: marks, and which part owns a point (plan 2026-12-30-implicit-mesher, step 8).
 *
 * The owners of the scenes are written by hand: what a person would call the surface there. Random graphs are compared
 * with a second implementation, which first turns a graph into a tree without minus signs. */

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>

#include "litestl/tests/test_harness.h"
#include "support/implicit_model.h"
#include "support/implicit_random.h"
#include "ubertopo/implicit/eval/evaluator.h"
#include "ubertopo/implicit/eval/owner.h"

using namespace implicit_test;
using litestl::test::cases;
using litestl::test::FailureLog;
using ubertopo::implicit::Evaluator;
using ubertopo::implicit::find_owners;
using ubertopo::implicit::Graph;
using ubertopo::implicit::Interval;
using ubertopo::implicit::Model;

test_init;

namespace {

constexpr int32_t kNobody = -1;

/* ---- graphs as the language's library builds them ---- */

/** The library of the experiment (codelang.py, and trace.py for the graphs), as far as it combines shapes. */
struct Library {
  static constexpr double kEps = 1e-6; /* cutters grow by twice this */

  Formula f;
  int32_t x, y, z;

  Library() : x(f.add(Op::x)), y(f.add(Op::y)), z(f.add(Op::z)) {}

  int32_t number(double v)
  {
    return f.constant(v);
  }
  int32_t shape(Op op, std::initializer_list<double> at, std::initializer_list<double> size)
  {
    const double *p = at.begin();
    const int32_t a = f.add(Op::sub, x, number(p[0])), b = f.add(Op::sub, y, number(p[1])),
                  c = f.add(Op::sub, z, number(p[2]));
    return shape(op, a, b, c, size);
  }
  int32_t shape(Op op, int32_t a, int32_t b, int32_t c, std::initializer_list<double> size)
  {
    return f.add(op, a, b, c, {size.begin(), size.size()});
  }
  int32_t box(std::initializer_list<double> at, double sx, double sy, double sz)
  {
    return shape(Op::box, at, {sx, sy, sz, 0, 0});
  }
  int32_t ball(std::initializer_list<double> at, double r)
  {
    return shape(Op::sphere, at, {r});
  }
  /** Its axis is y. */
  int32_t bore(double at_x, double r)
  {
    return f.add(Op::sub, f.add(Op::norm2, f.add(Op::sub, x, number(at_x)), z), number(r));
  }

  int32_t negative(int32_t a)
  {
    return f.add(Op::mul, number(-1), a);
  }
  int32_t unite(int32_t a, int32_t b)
  {
    return f.add(Op::min, a, b);
  }
  int32_t intersect(int32_t a, int32_t b)
  {
    return f.add(Op::max, a, b);
  }
  int32_t cut(int32_t d, int32_t tool)
  {
    return f.add(Op::max, d, f.add(Op::sub, number(2 * kEps), tool));
  }
  int32_t smooth_union(int32_t a, int32_t b, int32_t k)
  {
    return f.add(Op::smooth_union, a, b, k);
  }
  int32_t smooth_cut(int32_t d, int32_t tool, double k)
  {
    return negative(smooth_union(negative(d), f.add(Op::sub, tool, number(2 * kEps)), number(k)));
  }
  int32_t fade(std::initializer_list<double> point, double k, double radius)
  {
    const double *p = point.begin();
    const int32_t d = f.add(Op::norm3, f.add(Op::sub, x, number(p[0])), f.add(Op::sub, y, number(p[1])),
                            f.add(Op::sub, z, number(p[2])));
    const int32_t past = f.add(Op::max, f.add(Op::sub, d, number(radius)), number(0));
    const int32_t rest = f.add(Op::sub, number(1), f.add(Op::mul, past, number(1 / k)));
    return f.add(Op::mul, number(k), f.add(Op::min, f.add(Op::max, rest, number(0)), number(1)));
  }
  int32_t part(int32_t d, int32_t number)
  {
    return f.mark(d, number);
  }
};

struct Expected {
  double at[3];
  int32_t owner;
  bool mixed = false;
};

/** The owners at points on the surface of the formula, all at once and one by one. */
void check_scene(const char *name, const Library &scene, std::initializer_list<Expected> expected)
{
  Model model;
  const auto error = model.build(scene.f);
  if (error) {
    fprintf(stderr, "%s: %s\n", name, error.message);
  }
  test_assert(!error);
  Evaluator evaluator(model);
  Points points;
  for (const Expected &e : expected) {
    points.add(e.at[0], e.at[1], e.at[2]);
  }
  Vector<int32_t> owner;
  owner.resize(expected.size());
  const int first = find_owners(model, points.x.data(), points.y.data(), points.z.data(), points.count(), owner.data());
  int first_mixed = -1, i = 0;
  for (const Expected &e : expected) {
    double value;
    int32_t alone;
    evaluator.values(model.graph(), e.at, e.at + 1, e.at + 2, 1, &value);
    const int mixed = find_owners(model, e.at, e.at + 1, e.at + 2, 1, &alone);
    const bool ok = std::fabs(value) < 1e-5 && owner[i] == e.owner && alone == e.owner && mixed == (e.mixed ? 0 : -1);
    if (!ok) {
      fprintf(stderr, "%s, point %d: owner %d, alone %d, not %d. mixed %d. The value is %g\n", name, i, owner[i], alone,
              e.owner, mixed == 0, value);
    }
    test_assert(ok);
    if (e.mixed && first_mixed < 0) {
      first_mixed = i;
    }
    i++;
  }
  test_assert(first == first_mixed);
}

/* The parts of the scenes. One has the number 0, which isn't "nobody". */
constexpr int32_t kWall = 0, kPost = 1, kBore = 2, kWhole = 3, kTool = 4, kOther = 2147483647;

/** A wall from -5 to 5, -1 to 1 and -3 to 3. */
int32_t wall(Library &l)
{
  return l.part(l.box({0, 0, 0}, 10, 2, 6), kWall);
}

void test_unions()
{
  {
    Library l;
    l.unite(wall(l), l.part(l.box({0, 0, 5}, 1, 1, 6), kPost));
    check_scene("union", l, {{{4, 1, 0}, kWall}, {{0.5, 0, 6}, kPost}, {{5, 0, 0}, kWall}, {{0, 0, 8}, kPost}});
  }
  {
    Library l;
    l.unite(l.box({0, 0, 5}, 1, 1, 6), wall(l));
    check_scene("union with a shape without a mark", l, {{{4, 1, 0}, kWall}, {{0.5, 0, 6}, kNobody}});
  }
  {
    Library l;
    l.part(l.unite(wall(l), l.box({0, 0, 5}, 1, 1, 6)), kWhole);
    check_scene("a name for the whole", l, {{{4, 1, 0}, kWall}, {{0.5, 0, 6}, kWhole}});
  }
  {
    Library l;
    l.smooth_union(wall(l), l.part(l.box({0, 0, 5}, 1, 1, 6), kPost), l.fade({0, 0, 3}, 0.5, 2));
    /* In the blend, the distances from the two are 0.08 and 0.18. It belongs to the nearer one. */
    check_scene("blend", l,
                {{{4, 1, 0}, kWall}, {{0.5, 0, 6}, kPost}, {{0.68, 0, 3.08}, kWall}, {{0.58, 0, 3.18}, kPost}});
  }
  {
    /* -max(-wall, -post) */
    Library l;
    const int32_t a = l.negative(wall(l)), b = l.negative(l.box({0, 0, 5}, 1, 1, 6));
    l.negative(l.intersect(a, b));
    check_scene("union by minus signs", l, {{{4, 1, 0}, kWall}, {{0.5, 0, 6}, kNobody}});
  }
}

void test_cuts()
{
  for (const bool smooth : {false, true}) {
    const char *name = smooth ? "smooth cut" : "cut";
    const auto cut = [&](Library &l, int32_t d, int32_t tool) { return smooth ? l.smooth_cut(d, tool, 0.25) : l.cut(d, tool); };
    {
      Library l;
      cut(l, wall(l), l.bore(0, 1));
      check_scene(name, l, {{{3, 1, 0}, kWall}, {{1, 0, 0}, kWall}, {{0, 0.5, -1}, kWall}});
    }
    {
      Library l;
      cut(l, wall(l), l.part(l.bore(0, 1), kBore));
      check_scene(name, l, {{{3, 1, 0}, kWall}, {{1, 0, 0}, kBore}, {{0, 0.5, -1}, kBore}});
    }
    {
      Library l;
      cut(l, l.box({0, 0, 0}, 10, 2, 6), l.part(l.bore(0, 1), kBore));
      check_scene(name, l, {{{3, 1, 0}, kNobody}, {{1, 0, 0}, kBore}});
    }
    {
      /* Two tools, one with a mark. The slot's surface near the bore belongs to the wall too. */
      Library l;
      cut(l, wall(l), l.unite(l.part(l.bore(0, 1), kBore), l.box({3, 0, 0}, 1, 4, 1)));
      check_scene(name, l, {{{4, 1, 0}, kWall}, {{1, 0, 0}, kBore}, {{2.5, 0, 0.25}, kWall}, {{3.5, 0, 0}, kWall}});
    }
    {
      /* The same with one cut after the other. */
      Library l;
      cut(l, cut(l, wall(l), l.part(l.bore(0, 1), kBore)), l.box({2, 0, 0}, 1, 4, 1));
      check_scene(name, l, {{{4, 1, 0}, kWall}, {{0, 0, 1}, kBore}, {{1.5, 0, 0}, kWall}, {{2.5, 0, 0}, kWall}});
    }
    {
      /* The bore has a mark and is itself cut by a rib without one, which stays in the wall. */
      Library l;
      cut(l, wall(l), cut(l, l.part(l.bore(0, 2), kBore), l.box({0, 0, 0}, 1, 4, 10)));
      check_scene(name, l, {{{4, 1, 0}, kWall}, {{2, 0, 0}, kBore}, {{0.5, 0, 0}, kWall}, {{-0.5, 0, 0.5}, kWall}});
    }
    {
      /* The rib has a mark, and the bore doesn't. */
      Library l;
      cut(l, wall(l), cut(l, l.bore(0, 2), l.part(l.box({0, 0, 0}, 1, 4, 10), kPost)));
      check_scene(name, l, {{{4, 1, 0}, kWall}, {{2, 0, 0}, kWall}, {{0.5, 0, 0}, kPost}});
    }
    {
      /* A name for all tools together. */
      Library l;
      const int32_t tools = l.unite(l.part(l.bore(0, 1), kBore), l.box({3, 0, 0}, 1, 4, 1));
      cut(l, wall(l), l.part(tools, kTool));
      check_scene(name, l, {{{4, 1, 0}, kWall}, {{1, 0, 0}, kBore}, {{3.5, 0, 0}, kTool}});
    }
    {
      /* A name for the finished thing. */
      Library l;
      const int32_t raw = l.box({0, 0, 0}, 10, 2, 6);
      const int32_t body = l.part(cut(l, raw, l.part(l.bore(0, 1), kBore)), kWhole);
      cut(l, body, l.box({2, 0, 0}, 1, 4, 1));
      check_scene(name, l, {{{4, 1, 0}, kWhole}, {{1, 0, 0}, kBore}, {{1.5, 0, 0}, kWhole}});
    }
    {
      /* A union that is cut: the surface of the cut belongs to the part that was there. */
      Library l;
      cut(l, l.unite(wall(l), l.part(l.box({0, 0, 5}, 2, 2, 6), kPost)), l.bore(0, 0.5));
      check_scene(name, l, {{{0.5, 0, 0}, kWall}});
      Library m;
      cut(m, m.unite(wall(m), m.part(m.box({0, 0, 6}, 4, 2, 6), kPost)), m.ball({0, 0, 6}, 0.5));
      check_scene(name, m, {{{0, 0, 6.5}, kPost}, {{0.5, 0, 6}, kPost}, {{4, 1, 0}, kWall}});
      Library n; /* the post has no mark */
      cut(n, n.unite(wall(n), n.box({0, 0, 6}, 4, 2, 6)), n.ball({0, 0, 6}, 0.5));
      check_scene(name, n, {{{0, 0, 6.5}, kNobody}, {{4, 1, 0}, kWall}});
    }
  }
}

void test_intersections()
{
  {
    Library l;
    l.intersect(wall(l), l.ball({0, 0, 0}, 2));
    check_scene("intersection", l, {{{0, 1, 0}, kWall}, {{2, 0, 0}, kWall}});
  }
  {
    Library l;
    l.intersect(wall(l), l.part(l.ball({0, 0, 0}, 2), kPost));
    check_scene("intersection of two parts", l, {{{0, 1, 0}, kWall}, {{2, 0, 0}, kPost}});
  }
  {
    /* The tool is a bore that ends at a plane without a mark. */
    Library l;
    l.cut(wall(l), l.intersect(l.part(l.bore(0, 1), kBore), l.y));
    check_scene("cut by an intersection", l, {{{1, -0.5, 0}, kBore}, {{0.5, 0, 0}, kWall}, {{4, 1, 0}, kWall}});
  }
  {
    /* A plane without a mark next to a bore with one: the wall was cut, not the bore. */
    Library l;
    l.intersect(l.cut(wall(l), l.part(l.bore(0, 1), kBore)), l.y);
    check_scene("section beside a bore", l, {{{1.1, 0, 0}, kWall}, {{4, 0, 0}, kWall}, {{1, -0.5, 0}, kBore}});
  }
}

/** All ways to write a minus sign. */
void test_minus_signs()
{
  for (int kind = 0; kind < 6; kind++) {
    Library l;
    const auto negative = [&](int32_t a) {
      switch (kind) {
        case 0:
          return l.f.add(Op::mul, l.number(-1), a);
        case 1:
          return l.f.add(Op::mul, a, l.number(-1));
        case 2:
          return l.f.add(Op::sub, l.number(0), a);
        case 3:
          return l.f.add(Op::div, a, l.number(-1));
        case 4: /* three */
          return l.negative(l.f.add(Op::sub, l.number(0), l.negative(a)));
        default: /* a mark and other calculations in between, but none on the way to the wall */
          return l.f.add(Op::mul, l.f.add(Op::add, l.f.add(Op::mul, a, l.number(2)), l.number(0)), l.number(-0.5));
      }
    };
    const int32_t body = wall(l);
    const int32_t tool = l.unite(l.part(l.bore(0, 1), kBore), l.box({3, 0, 0}, 1, 4, 1));
    negative(l.unite(negative(body), tool));
    check_scene("minus signs", l, {{{4, 1, 0}, kWall}, {{1, 0, 0}, kBore}, {{2.5, 0, 0.25}, kWall}, {{3.5, 0, 0}, kWall}});
  }
  /* These aren't minus signs. */
  Library l;
  const int32_t d = l.unite(wall(l), l.box({0, 0, 5}, 1, 1, 6));
  l.f.add(Op::mul, l.f.add(Op::sub, d, l.number(0)), l.number(2));
  check_scene("no minus signs", l, {{{4, 1, 0}, kWall}, {{0.5, 0, 6}, kNobody}});
}

void test_other_calculations()
{
  {
    Library l;
    l.f.add(Op::add, l.f.add(Op::mul, l.number(0.1), l.f.add(Op::sin, l.x)), wall(l));
    check_scene("formula on one part", l, {{{0, 1, 0}, kWall}});
  }
  for (const Op op : {Op::floor, Op::log, Op::pow}) {
    /* 0 on the surface, and it grows with the distance, so a cut stays a cut */
    Library l;
    const int32_t d = l.cut(wall(l), l.bore(0, 1));
    if (op == Op::floor) {
      l.f.add(op, l.f.add(Op::add, d, l.number(0.5)));
    }
    else {
      const int32_t more = l.f.add(Op::add, d, l.number(1));
      op == Op::log ? l.f.add(op, more) : l.f.add(Op::sub, l.f.pow(more, 2.5), l.number(1));
    }
    check_scene("function of a cut", l, {{{4, 1, 0}, kWall}, {{1, 0, 0}, kWall}, {{0, 0, 1}, kWall}});
  }
  {
    /* half of each, and the first counts */
    Library l;
    const int32_t half = l.number(0.5);
    const int32_t a = l.f.add(Op::mul, half, wall(l)), b = l.f.add(Op::mul, half, l.part(l.ball({0, 0, 0}, 1), kPost));
    l.f.add(Op::add, a, b);
    check_scene("two parts mixed", l, {{{0, 1, 0}, kWall, true}});
  }
  {
    Library l;
    const int32_t d = wall(l), half = l.number(0.5);
    l.f.add(Op::add, l.f.add(Op::mul, half, d), l.f.add(Op::mul, half, d));
    check_scene("one part mixed with itself", l, {{{0, 1, 0}, kWall}});
  }
  {
    /* The mixture is a tool, and matters only on its own surface. */
    Library l;
    const int32_t half = l.number(0.5);
    const int32_t a = l.f.add(Op::mul, half, l.part(l.bore(0, 1), kBore));
    const int32_t b = l.f.add(Op::mul, half, l.part(l.bore(0, 1), kTool));
    const int32_t mixed = l.f.add(Op::add, a, b);
    l.cut(wall(l), mixed);
    check_scene("a mixed tool", l, {{{4, 1, 0}, kWall}, {{1, 0, 0}, kBore, true}, {{0, 0, 1}, kBore, true}});
    l.smooth_cut(wall(l), l.part(l.f.add(Op::add, a, b), kOther), 0.25);
    check_scene("a mixed tool with a name", l, {{{4, 1, 0}, kWall}, {{1, 0, 0}, kBore, true}});
  }
  {
    Library l;
    const int32_t left = l.f.add(Op::less, l.x, l.number(0));
    l.f.add(Op::where, left, wall(l), l.part(l.ball({0, 0, 0}, 2), kOther));
    check_scene("where", l, {{{-3, 1, 0}, kWall}, {{0, 0, 2}, kOther}, {{2, 0, 0}, kOther}});
  }
  {
    /* The size of a blend can't own anything. */
    Library l;
    const int32_t size = l.f.add(Op::abs, l.part(l.ball({0, 0, 0}, 1), kOther));
    l.smooth_union(l.box({0, 0, 0}, 10, 2, 6), l.ball({20, 0, 0}, 1), size);
    check_scene("the size of a blend", l, {{{3, 1, 0}, kNobody}});
  }
  {
    /* A mark that the root doesn't use. */
    Library l;
    const int32_t body = l.box({0, 0, 0}, 10, 2, 6);
    l.part(body, kWall);
    l.f.root = body;
    check_scene("unused mark", l, {{{3, 1, 0}, kNobody}});
    const int32_t unused = l.part(l.y, kWall);
    l.f.add(Op::where, l.f.add(Op::less, unused, l.number(-100)), l.number(0), body);
    check_scene("mark in a condition", l, {{{3, 1, 0}, kNobody}});
  }
}

/** Of equal values the first operand counts, also where the calculation of the value takes the second. */
void test_ties()
{
  const double p[3] = {3, 1, 0};
  for (int order = 0; order < 2; order++) {
    const int32_t first = order ? kPost : kWall, second = order ? kWall : kPost;
    {
      Library l;
      const int32_t d = l.box({0, 0, 0}, 10, 2, 6);
      l.unite(l.part(d, first), l.part(d, second));
      check_scene("equal values in a union", l, {{{p[0], p[1], p[2]}, first}});
    }
    {
      Library l;
      const int32_t d = l.box({0, 0, 0}, 10, 2, 6);
      l.intersect(l.part(d, first), l.part(d, second));
      check_scene("equal values in an intersection", l, {{{p[0], p[1], p[2]}, first}});
    }
    {
      Library l;
      const int32_t d = l.box({0, 0, 0}, 10, 2, 6);
      l.smooth_union(l.part(d, first), l.part(d, second), l.number(0));
      check_scene("equal values in a blend", l, {{{p[0], p[1], p[2]}, first}});
    }
    {
      Library l; /* 0 and -0 */
      const int32_t zero = l.part(l.number(0), first), other = l.part(l.f.add(Op::mul, l.number(0), l.number(-1)), second);
      order ? l.unite(zero, other) : l.intersect(zero, other);
      check_scene("0 and -0", l, {{{p[0], p[1], p[2]}, first}});
    }
  }
}

/** Those of the plan's review (finding 1), with the values at one point given: a leaf is x plus a number, and x is 0. */
void test_review_cases()
{
  const auto run = [](const char *name, int32_t expected, auto make) {
    Library l;
    const auto leaf = [&](double value) { return l.f.add(Op::add, l.x, l.number(value)); };
    const int32_t body = l.part(leaf(-1), kWall);
    make(l, leaf, body);
    check_scene(name, l, {{{0, 0, 0}, expected}});
  };
  const auto blend_cut = [](Library &l, int32_t d, int32_t tool) {
    l.negative(l.smooth_union(l.negative(d), tool, l.number(0)));
  };
  run("review 1", kWall, [&](Library &l, auto leaf, int32_t body) { blend_cut(l, body, leaf(0)); });
  run("review 2", kWall, [](Library &l, auto leaf, int32_t body) { l.intersect(body, l.negative(leaf(0))); });
  run("review 3", kWall, [](Library &l, auto leaf, int32_t body) {
    l.intersect(body, l.negative(l.unite(l.part(leaf(1), kBore), leaf(0))));
  });
  run("review 4", kWall,
      [&](Library &l, auto leaf, int32_t body) { blend_cut(l, body, l.unite(l.part(leaf(1), kBore), leaf(0))); });
  run("review 5", kWall, [](Library &l, auto leaf, int32_t body) {
    l.intersect(body, l.negative(l.intersect(l.part(leaf(-1), kBore), leaf(0))));
  });
  run("review 6", kBore,
      [](Library &l, auto leaf, int32_t body) { l.intersect(body, l.negative(l.part(leaf(0), kBore))); });
  run("review 7", kNobody, [](Library &l, auto leaf, int32_t) {
    l.negative(l.intersect(l.negative(l.part(leaf(1), kWall)), l.negative(leaf(0))));
  });
  run("review 8", kWall, [](Library &l, auto leaf, int32_t body) { l.intersect(body, leaf(0)); });
}

/** Points on a cut that isn't in the graph: the part that was cut there, and never a tool. */
void test_cut_off()
{
  Library l;
  l.intersect(wall(l), l.negative(l.part(l.box({0, 0, 0}, 1, 4, 1), kBore)));
  Model model;
  test_assert(!model.build(l.f));
  const double x[3] = {0.5, 0.5, 2}, y[3] = {0, 0, 0}, z[3] = {0, 0, 0};
  const uint8_t cut_off[3] = {1, 0, 1};
  int32_t owner[3];
  test_assert(find_owners(model, x, y, z, 3, owner, cut_off) == -1);
  test_assert(owner[0] == kWall && owner[1] == kBore && owner[2] == kWall);
}

/* ---- shared nodes and large graphs ---- */

/** Each level uses the one before it twice, so there are 2^200 ways from the root to the first node. */
void test_shared_nodes()
{
  constexpr int kLevels = 200;
  {
    /* max(d, -d): the same marks with and without a minus sign */
    Library l;
    int32_t d = l.unite(l.box({0, 0, 0}, 10, 2, 6), l.part(l.ball({40, 0, 0}, 1), kPost));
    for (int i = 0; i < kLevels; i++) {
      d = l.intersect(d, l.negative(d));
    }
    l.part(d, kWhole);
    check_scene("shared under both signs", l, {{{3, 1, 0}, kWhole}, {{41, 0, 0}, kPost}});
  }
  {
    /* The bore's surface at every level, and in the end a plane beside it, for which all levels are asked again. */
    Library l;
    int32_t d = l.cut(wall(l), l.part(l.bore(0, 1), kBore));
    for (int i = 0; i < kLevels; i++) {
      d = l.f.add(Op::add, l.f.add(Op::mul, l.number(0.5), d), l.f.add(Op::mul, d, l.number(0.5)));
    }
    l.intersect(d, l.y);
    check_scene("shared in calculations", l, {{{1, -0.5, 0}, kBore}, {{4, -1, 0}, kWall}, {{1.1, 0, 0}, kWall}});
  }
}

/** So many nodes that a batch holds fewer points than the evaluator could take. */
void test_many_parts()
{
  constexpr int kBalls = 1500;
  Library l;
  int32_t d = -1;
  for (int i = 0; i < kBalls; i++) {
    const int32_t ball = l.part(l.shape(Op::sphere, l.f.add(Op::sub, l.x, l.number(i)), l.y, l.z, {0.25}), i);
    d = i ? l.unite(d, ball) : ball;
  }
  Model model;
  test_assert(!model.build(l.f));
  test_assert(l.f.nodes.size() > 4 * kBalls);
  Points points;
  for (int i = 0; i < kBalls; i++) {
    points.add((i * 7) % kBalls, 0.25, 0);
  }
  Vector<int32_t> owner;
  owner.resize(kBalls);
  test_assert(find_owners(model, points.x.data(), points.y.data(), points.z.data(), kBalls, owner.data()) == -1);
  int wrong = 0;
  for (int i = 0; i < kBalls; i++) {
    wrong += owner[i] != (i * 7) % kBalls;
  }
  test_assert(wrong == 0);
}

/* ---- the text of a graph ---- */

void test_text()
{
  const std::string text = "x\ny\nz\nsphere 0 1 2 1 0x1p+0\nmark 3 7\nconst 2\nmax 4 5\n";
  detail::Words words(text);
  Formula f;
  for (int i = 0; i < 7; i++) {
    test_assert(detail::read_node(words, f));
  }
  test_assert(words.word().empty());
  test_assert(f.nodes[4].op == Op::mark && f.nodes[4].arg[0] == 3 && f.numbers[f.nodes[4].first_number] == 7);
  f.root = 4;
  Model model;
  test_assert(!model.build(f));
  const double x = 1, y = 0, z = 0;
  int32_t owner;
  test_assert(find_owners(model, &x, &y, &z, 1, &owner) == -1 && owner == 7);
}

/* ---- marks change no value ---- */

bool same(double a, double b)
{
  return memcmp(&a, &b, sizeof(a)) == 0;
}

/** A copy in which some nodes have marks. @p place gets the new number of each node. */
Formula with_marks(Random &r, const Formula &from, Vector<int32_t> &place)
{
  Formula f;
  for (const Formula::Node &node : from.nodes) {
    int32_t arg[3];
    for (int j = 0; j < 3; j++) {
      arg[j] = node.arg[j] < 0 ? -1 : place[node.arg[j]];
    }
    int32_t at = f.add(node.op, arg[0], arg[1], arg[2],
                       {from.numbers.data() + node.first_number, size_t(node.number_count)});
    if (node.op != Op::constant && !is_condition(node.op) && r.one_in(3)) {
      at = f.mark(at, int32_t(r.below(100)));
    }
    place.append(at);
  }
  f.root = place[from.root];
  return f;
}

void test_values_stay()
{
  FailureLog log("marks and values");
  Random r(31);
  for (int64_t i = 0; i < cases(400); i++) {
    const Formula plain = random_formula(r, 12 + int(r.below(30)));
    Vector<int32_t> place;
    const Formula marked = with_marks(r, plain, place);
    Model a, b;
    test_assert(!a.build(plain) && !b.build(marked));
    Evaluator evaluate_a(a), evaluate_b(b);
    Vector<double> special;
    for (int j = 0; j < 4; j++) {
      const Box box = random_box(r, special);
      Points points;
      add_points(r, box, special, 16, points);
      const int n = points.count();
      const size_t nodes_a = a.graph().nodes.size(), nodes_b = b.graph().nodes.size();
      Vector<double> u, v;
      u.resize(nodes_a * n);
      v.resize(nodes_b * n);
      evaluate_a.all_values(a.graph(), points.x.data(), points.y.data(), points.z.data(), n, u.data());
      evaluate_b.all_values(b.graph(), points.x.data(), points.y.data(), points.z.data(), n, v.data());
      evaluate_a.bound(a.graph(), box);
      evaluate_b.bound(b.graph(), box);
      bool ok = true;
      log.count_case();
      for (size_t node = 0; node < nodes_a; node++) {
        const Interval p = evaluate_a.intervals()[node], q = evaluate_b.intervals()[size_t(place[node])];
        ok &= same(p.lo, q.lo) && same(p.hi, q.hi);
        ok &= memcmp(&u[node * n], &v[size_t(place[node]) * n], sizeof(double) * n) == 0;
      }
      log.check(ok, [&] { fprintf(stderr, "graph %d: a mark changes a value or an interval", int(i)); });
      /* the shorter graphs are the same, and have no marks */
      Graph short_a, short_b;
      evaluate_a.shorten(short_a);
      evaluate_b.shorten(short_b);
      ok = short_a.nodes.size() == short_b.nodes.size() && short_a.parts.size() == short_b.parts.size();
      for (size_t node = 0; ok && node < short_a.nodes.size(); node++) {
        const auto &p = short_a.nodes[node], &q = short_b.nodes[node];
        ok = p.op == q.op && p.op != Op::mark && std::equal(p.arg, p.arg + 3, q.arg) && same(p.value, q.value);
      }
      log.check(ok, [&] { fprintf(stderr, "graph %d: a mark changes the shorter graph", int(i)); });
    }
  }
  test_assert(log.finish());
}

/* ---- a second implementation ---- */

/** The graph from the root as a tree, with every minus sign moved down to the leaves: -min(a, b) is max(-a, -b), and
 * so on. Then each combination simply is a union or an intersection, and a mark simply belongs to a tool or not. It has
 * a node for each way through the graph. */
class Tree {
public:
  static constexpr int kMost = 20000;

  explicit Tree(const Formula &f) : f_(f)
  {
    root_ = grow(f.root, false);
  }
  bool complete() const
  {
    return int(nodes_.size()) < kMost;
  }
  struct Owner {
    int32_t part = kNobody;
    bool mixed = false;
  };
  /** @p values: of all nodes of the graph at one point. */
  Owner owner(const double *values)
  {
    values_ = values;
    return surface(root_);
  }

  /* what the random graphs reached */
  int64_t cuts = 0, ties = 0;

private:
  enum Kind { Union, Intersection, Either, Mix, Name };
  struct Node {
    Kind kind;
    int32_t from; /* the node of the graph */
    double sign;
    Vector<int32_t> children;
  };

  int32_t grow(int32_t at, bool minus)
  {
    const Formula::Node &from = f_.nodes[at];
    Node node{Mix, at, minus ? -1.0 : 1.0, {}};
    if (int(nodes_.size()) >= kMost) {
      return 0;
    }
    const auto child = [&](int argument, bool turned = false) {
      node.children.append(grow(from.arg[argument], minus != turned));
    };
    const auto is_negative = [&](int argument) {
      const Formula::Node &other = f_.nodes[from.arg[argument]];
      return other.op == Op::constant && f_.numbers[other.first_number] < 0;
    };
    switch (from.op) {
      case Op::min:
      case Op::smooth_union:
        node.kind = minus ? Intersection : Union;
        child(0);
        child(1);
        break;
      case Op::max:
        node.kind = minus ? Union : Intersection;
        child(0);
        child(1);
        break;
      case Op::where:
        node.kind = Either;
        child(1);
        child(2);
        break;
      case Op::mark:
        node.kind = Name;
        child(0);
        break;
      case Op::sub:
        child(0);
        child(1, true);
        break;
      case Op::mul:
        child(0, is_negative(1));
        child(1, is_negative(0));
        break;
      case Op::div:
        child(0, is_negative(1));
        child(1);
        break;
      default:
        for (int i = 0; i < argument_count(from.op); i++) {
          child(i);
        }
        break;
    }
    nodes_.append(std::move(node));
    return int32_t(nodes_.size()) - 1;
  }

  double value(int32_t t) const
  {
    return nodes_[t].sign * values_[nodes_[t].from];
  }
  /** The child that decides the value, 0 or 1. */
  int decides(const Node &node)
  {
    if (node.kind == Either) {
      return values_[f_.nodes[node.from].arg[0]] == 1 ? 0 : 1;
    }
    const double a = value(node.children[0]), b = value(node.children[1]);
    ties += a == b;
    return a == b ? 0 : (a > b) == (node.kind == Intersection) ? 0 : 1;
  }
  int32_t part(const Node &node) const
  {
    return int32_t(f_.numbers[f_.nodes[node.from].first_number]);
  }
  template <typename F> static Owner mix(const Node &node, F f)
  {
    Owner result;
    for (const int32_t child : node.children) {
      const Owner more = f(child);
      if (result.part == kNobody) {
        result = more;
      }
      else if (more.part != kNobody && (more.part != result.part || more.mixed)) {
        result.mixed = true;
      }
    }
    return result;
  }

  /** Who a surface through this point is named after. */
  Owner surface(int32_t t)
  {
    const Node &node = nodes_[t];
    if (node.kind == Mix) {
      return mix(node, [&](int32_t child) { return surface(child); });
    }
    if (node.kind == Name) {
      const Owner inner = surface(node.children[0]);
      return inner.part == kNobody ? Owner{part(node)} : inner;
    }
    const int which = decides(node);
    Owner result = surface(node.children[which]);
    if (result.part == kNobody && node.kind == Intersection) {
      result = material(node.children[1 - which]);
      cuts += result.part != kNobody;
    }
    return result;
  }

  /** Whose material is here. Tools have none. */
  Owner material(int32_t t)
  {
    const Node &node = nodes_[t];
    if (node.kind == Mix) {
      return mix(node, [&](int32_t child) { return material(child); });
    }
    if (node.kind == Name) {
      const Owner inner = material(node.children[0]);
      return inner.part == kNobody && node.sign > 0 ? Owner{part(node)} : inner;
    }
    const int which = decides(node);
    Owner result = material(node.children[which]);
    if (result.part == kNobody && node.kind == Intersection) {
      result = material(node.children[1 - which]);
    }
    return result;
  }

  const Formula &f_;
  Vector<Node> nodes_;
  int32_t root_ = 0;
  const double *values_ = nullptr;
};

/** Combinations of boxes, balls and planes with whole numbers, so that many values are equal at points of a grid. */
Formula random_combination(Random &r, int size)
{
  Library l;
  Vector<int32_t> d;
  const auto whole = [&](int a, int b) { return double(a + int(r.below(uint64_t(b - a + 1)))); };
  const auto leaf = [&] {
    int32_t node;
    switch (r.below(3)) {
      case 0:
        node = l.box({whole(-2, 2), whole(-2, 2), whole(-2, 2)}, whole(1, 4), whole(1, 4), whole(1, 4));
        break;
      case 1:
        node = l.ball({whole(-2, 2), whole(-2, 2), 0}, whole(1, 3));
        break;
      default:
        node = l.f.add(Op::sub, r.coin() ? l.x : l.y, l.number(whole(-2, 2)));
        break;
    }
    return r.one_in(3) ? l.part(node, int32_t(r.below(6))) : node;
  };
  for (int i = 0; i < 3; i++) {
    d.append(leaf());
  }
  const auto pick = [&] { return r.one_in(5) ? leaf() : d[int(d.size()) - 1 - int(r.below(std::min<uint64_t>(d.size(), 6)))]; };
  for (int i = 0; i < size; i++) {
    const int32_t a = pick(), b = pick();
    int32_t node;
    switch (r.below(14)) {
      case 0:
        node = l.unite(a, b);
        break;
      case 1:
        node = l.intersect(a, b);
        break;
      case 2:
      case 3:
        node = l.cut(a, b);
        break;
      case 4:
        node = l.smooth_union(a, b, l.number(whole(0, 1)));
        break;
      case 5:
        node = l.smooth_cut(a, b, whole(0, 1));
        break;
      case 6:
        node = l.f.add(Op::where, l.f.add(Op::less, l.x, l.number(whole(-1, 1))), a, b);
        break;
      case 7:
        node = r.coin() ? l.negative(a) : l.f.add(Op::mul, a, l.number(whole(-2, 1)));
        break;
      case 8:
        node = l.f.add(Op::div, a, r.coin() ? l.number(-1) : l.number(2));
        break;
      case 9:
        node = r.coin() ? l.f.add(Op::add, a, b) : l.f.add(Op::sub, a, b);
        break;
      case 10:
        node = r.coin() ? l.f.add(Op::abs, a) : l.f.add(Op::mul, a, b);
        break;
      case 11:
        node = l.shape(Op::box, a, b, l.z, {2, 2, 2, 0, 0});
        break;
      default:
        node = l.part(a, int32_t(r.below(6)));
        break;
    }
    d.append(node);
  }
  return l.f;
}

void test_random()
{
  FailureLog log("random owners");
  Random r(8);
  int64_t compared = 0, owned = 0, mixed = 0, cuts = 0, ties = 0, too_large = 0;
  for (int64_t i = 0; i < cases(15000); i++) {
    const Formula f = random_combination(r, 3 + int(r.below(18)));
    Tree tree(f);
    if (!tree.complete()) {
      too_large++;
      continue;
    }
    Model model;
    test_assert(!model.build(f));
    Points points;
    const int count = i % 100 == 0 ? 1100 : 60; /* at times more than two batches */
    for (int j = 0; j < count; j++) {
      const double step = r.coin() ? 1 : 0.5; /* most points are on a grid */
      const auto coordinate = [&] { return r.one_in(6) ? r.between(-4, 4) : step * double(int(r.below(17)) - 8); };
      const double x = coordinate(), y = coordinate();
      points.add(x, y, coordinate());
    }
    Evaluator evaluator(model);
    const size_t nodes = f.nodes.size();
    Vector<double> values, at_point;
    values.resize(nodes * count);
    at_point.resize(nodes);
    evaluator.all_values(model.graph(), points.x.data(), points.y.data(), points.z.data(), count, values.data());
    Vector<int32_t> owner;
    owner.resize(size_t(count));
    const int first = find_owners(model, points.x.data(), points.y.data(), points.z.data(), count, owner.data());
    int first_mixed = -1;
    for (int j = 0; j < count; j++) {
      bool finite = true;
      for (size_t node = 0; node < nodes; node++) {
        at_point[node] = values[node * count + j];
        finite &= std::isfinite(at_point[node]);
      }
      test_assert(finite);
      const Tree::Owner expected = tree.owner(at_point.data());
      if (expected.mixed && first_mixed < 0) {
        first_mixed = j;
      }
      compared++;
      log.count_case();
      owned += expected.part != kNobody;
      mixed += expected.mixed;
      log.check(owner[j] == expected.part, [&] {
        fprintf(stderr, "graph %d of %d nodes, point %g %g %g: %d, not %d", int(i), int(nodes), points.x[j], points.y[j],
                points.z[j], owner[j], expected.part);
      });
    }
    log.check(first == first_mixed, [&] { fprintf(stderr, "graph %d: mixed at %d, not %d", int(i), first, first_mixed); });
    cuts += tree.cuts;
    ties += tree.ties;
  }
  test_assert(log.finish());
  printf("random graphs: %lld points, %lld with an owner, %lld mixed, %lld named after what was cut, %lld equal values, "
         "%lld graphs too large\n",
         (long long)compared, (long long)owned, (long long)mixed, (long long)cuts, (long long)ties, (long long)too_large);
  test_assert(owned > compared / 3 && owned < compared * 9 / 10);
  test_assert(mixed > compared / 100 && cuts > compared / 50 && ties > compared / 20);
}

} // namespace

int main()
{
  test_unions();
  test_cuts();
  test_intersections();
  test_minus_signs();
  test_other_calculations();
  test_ties();
  test_review_cases();
  test_cut_off();
  test_shared_nodes();
  test_many_parts();
  test_text();
  test_values_stay();
  test_random();
  return test_end();
}
