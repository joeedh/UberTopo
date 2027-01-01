/* implicit/lang: `part`, `curve`, `revolve` and `around` (plan 2026-12-31-implicit-reader, step 5).
 *
 * The shapes are compared with calculations that share nothing with the reader: distances to points on a turned
 * outline, a curve from repeated interpolation, and copies that are turned one by one. */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "litestl/tests/test_harness.h"
#include "litestl/util/alloc.h"
#include "ubertopo/implicit/eval/evaluator.h"
#include "ubertopo/implicit/eval/owner.h"
#include "ubertopo/implicit/lang/read.h"
#include "ubertopo/implicit/lang/run.h"

using litestl::test::FailureLog;
using namespace ubertopo::implicit;

test_init;

/* Each log.finish() stands in a test_assert: the test_assert inside of it can set the result of another file of this
 * group, since the linker keeps only one copy of the function. */

namespace {

using std::string;
using std::to_string;

constexpr double kPi = 3.14159265358979323846;

struct Point {
  double x, y, z;
};

/** A number as a program can read it without a change. */
string text_of(double value)
{
  char text[40];
  snprintf(text, sizeof(text), "%.17g", value);
  return text;
}

struct Random {
  std::mt19937_64 bits;

  explicit Random(uint64_t seed) : bits(seed) {}
  double between(double lo, double hi)
  {
    return lo + (hi - lo) * (double(bits() >> 11) * 0x1p-53);
  }
  int below(int count)
  {
    return int(bits() % uint64_t(count));
  }
};

/** Reads a program and calculates its values. False if it is refused, which counts as a failure. */
bool values_of(FailureLog &log, const string &program, const std::vector<Point> &points, std::vector<double> &out)
{
  ModelText text;
  ReadFault fault;
  Model model;
  const bool ok = read_model(program, {}, text, fault) && !model.build(text.formula);
  log.check(ok, [&] {
    fprintf(stderr, "line %d, column %d: %s\n%s", fault.line, fault.column, fault.text.c_str(), program.c_str());
  });
  if (!ok) {
    return false;
  }
  Evaluator evaluator(model);
  out.resize(points.size());
  for (size_t i = 0; i < points.size(); i++) {
    evaluator.values(model.graph(), &points[i].x, &points[i].y, &points[i].z, 1, &out[i]);
  }
  return true;
}

/* ---- revolve ---- */

struct Vertex {
  double r, z;
};
using Outline = std::vector<Vertex>;

double size_of(const Outline &outline)
{
  double size = 0;
  for (const Vertex &v : outline) {
    size = std::max(size, std::max(std::fabs(v.r), std::fabs(v.z)));
  }
  return size;
}

/** The distance to a surface that is made by turning the outline: to points on it, which lie closer and closer together
 * around the nearest one. Edges on the axis make no surface. */
double distance_to_turned(const Outline &outline, const Point &p)
{
  constexpr int kSteps = 48, kTurns = 5;
  const double size = size_of(outline), angle = std::atan2(p.y, p.x);
  double nearest = 1e300;
  for (size_t i = 0; i < outline.size(); i++) {
    const Vertex &a = outline[i], &b = outline[(i + 1) % outline.size()];
    if (std::max(a.r, b.r) <= 1e-9 * size) {
      continue;
    }
    for (int turn = 0; turn < kTurns; turn++) {
      const double c = std::cos(angle + 2 * kPi * turn / kTurns), s = std::sin(angle + 2 * kPi * turn / kTurns);
      double first = 0, last = 1;
      for (int round = 0; round < (turn ? 1 : 7); round++) {
        double best = 1e300, at = 0;
        for (int k = 0; k <= kSteps; k++) {
          const double t = first + (last - first) * k / kSteps;
          const double r = a.r + t * (b.r - a.r), z = a.z + t * (b.z - a.z);
          const double dx = p.x - r * c, dy = p.y - r * s, dz = p.z - z;
          const double d2 = dx * dx + dy * dy + dz * dz;
          if (d2 < best) {
            best = d2;
            at = t;
          }
        }
        nearest = std::min(nearest, best);
        const double step = (last - first) / kSteps;
        first = std::max(0.0, at - step);
        last = std::min(1.0, at + step);
      }
    }
  }
  return std::sqrt(nearest);
}

/** Whether the outline goes around the point: its edges turn by a full angle, seen from there. On the axis, a point
 * right beside it is asked. */
bool inside_turned(const Outline &outline, const Point &p)
{
  const double r = std::max(std::sqrt(p.x * p.x + p.y * p.y), 1e-7 * size_of(outline));
  double sum = 0;
  for (size_t i = 0; i < outline.size(); i++) {
    const Vertex &a = outline[i], &b = outline[(i + 1) % outline.size()];
    const double ar = a.r - r, az = a.z - p.z, br = b.r - r, bz = b.z - p.z;
    sum += std::atan2(ar * bz - az * br, ar * br + az * bz);
  }
  return std::fabs(sum) > kPi;
}

string program_of(const Outline &outline)
{
  string text = "def sdf(p):\n    return revolve(p, [";
  for (const Vertex &v : outline) {
    text += "(" + text_of(v.r) + ", " + text_of(v.z) + "), ";
  }
  return text + "])\n";
}

/** Places where something can go wrong: anywhere around, far away, on the axis and right beside it, near the surface,
 * and at the heights of the vertices. */
std::vector<Point> points_around(const Outline &outline, Random &random, int count)
{
  double lo = 1e300, hi = -1e300, most = 0;
  for (const Vertex &v : outline) {
    lo = std::min(lo, v.z);
    hi = std::max(hi, v.z);
    most = std::max(most, v.r);
  }
  const double tall = hi - lo;
  std::vector<Point> points;
  for (int i = 0; i < count; i++) {
    double r = random.between(0, 1.4 * most), z = random.between(lo - 0.3 * tall, hi + 0.3 * tall);
    const Vertex &a = outline[size_t(random.below(int(outline.size())))];
    const Vertex &b = outline[size_t(&a - outline.data() + 1) % outline.size()];
    switch (i % 7) {
      case 0:
        r = 0;
        break;
      case 1:
        r = most * std::pow(10, random.between(-15, -2));
        break;
      case 2:
        z = a.z;
        break;
      case 3: {
        const double t = random.between(0, 1), off = 1e-3 * most;
        r = std::max(0.0, a.r + t * (b.r - a.r) + random.between(-off, off));
        z = a.z + t * (b.z - a.z) + random.between(-off, off);
        break;
      }
      case 4:
        r *= i % 2 ? 30 : 1;
        z *= i % 2 ? 1 : 30;
        break;
      default:
        break;
    }
    const double angle = random.between(-kPi, kPi);
    points.push_back({r * std::cos(angle), r * std::sin(angle), z});
  }
  return points;
}

struct Worst {
  double value = 0;
};

/** @p outline: what the program's outline means. */
void check_turned(FailureLog &log, const char *name, const string &program, const Outline &outline,
                  const std::vector<Point> &points, Worst &worst)
{
  std::vector<double> values;
  log.count_case();
  if (!values_of(log, program, points, values)) {
    return;
  }
  const double size = size_of(outline);
  for (size_t i = 0; i < points.size(); i++) {
    const double d = distance_to_turned(outline, points[i]);
    const double wanted = inside_turned(outline, points[i]) ? -d : d;
    /* An r near 0 may move by a billionth of the size, and then the sign is open there. */
    const bool open = d < 4e-9 * size;
    const double off = open ? std::fabs(std::fabs(values[i]) - d) : std::fabs(values[i] - wanted);
    const double part = off / std::max(size, d);
    worst.value = std::max(worst.value, part);
    if (!log.check(part <= 2e-9, [&] {
          fprintf(stderr, "%s at %g %g %g: %.12g, not %.12g\n%s", name, points[i].x, points[i].y, points[i].z,
                  values[i], wanted, program.c_str());
        }))
    {
      return;
    }
  }
}

struct NamedOutline {
  const char *name;
  Outline outline;
};

const NamedOutline kOutlines[] = {
    {"cylinder", {{0, 0}, {5, 0}, {5, 8}, {0, 8}}},
    {"two edges on the axis", {{0, 0}, {5, 0}, {5, 8}, {0, 8}, {0, 3}}},
    {"four edges on the axis", {{0, 0}, {5, 0}, {5, 8}, {0, 8}, {0, 6}, {0, 3}, {0, 1}}},
    {"back and forth on the axis", {{0, 0}, {5, 0}, {5, 8}, {0, 8}, {0, 10}, {0, 4}, {0, 6}}},
    {"out and back on the axis", {{0, 2}, {0, 6}, {0, 2}, {4, 0}, {4, 4}}},
    {"cone", {{0, 0}, {4, 0}, {0, 9}}},
    {"cone upside down", {{0, 0}, {4, 9}, {0, 9}}},
    {"two cones", {{0, -3}, {2, 1}, {0, 7}}},
    {"one vertex on the axis", {{0, 0}, {4, 5}, {4, -5}}},
    {"ring", {{5, 1}, {8, 1}, {8, 4}, {5, 4}}},
    {"ring with three edges", {{2, -1}, {6, 0}, {3, 4}}},
    {"hollow with two edges on the axis", {{0, 0}, {6, 0}, {6, 10}, {0, 10}, {0, 7}, {3, 5}, {0, 3}}},
    {"two and three edges on the axis",
     {{0, 0}, {6, 0}, {6, 10}, {0, 10}, {0, 8}, {0, 7}, {3, 5}, {0, 3}, {0, 2}, {0, 1}}},
    {"far below the origin", {{0, -100}, {5, -100}, {5, -92}, {0, -92}, {0, -96}}},
    {"repeated vertices", {{0, 0}, {5, 0}, {5, 0}, {5, 8}, {0, 8}, {0, 8}, {0, 0}}},
    {"almost on the axis", {{4e-9, 0}, {5, 0}, {5, 8}, {-4e-9, 8}, {1e-12, 5}, {-1e-15, 2}}},
    {"small", {{0, 0}, {5e-6, 0}, {5e-6, 8e-6}, {0, 8e-6}, {0, 3e-6}}},
    {"large", {{0, 0}, {5e9, 0}, {5e9, 8e9}, {0, 8e9}, {0, 3e9}}},
};

/** An outline without crossings, some of whose vertices lie on the axis. */
Outline random_outline(Random &random)
{
  const int count = 3 + random.below(12);
  Outline outline;
  const double middle = random.between(0, 6), z = random.between(-20, 20);
  for (int i = 0; i < count; i++) {
    const double angle = 2 * kPi * (i + random.between(0, 0.9)) / count, length = random.between(1.5, 8);
    outline.push_back({std::max(0.0, middle + length * std::cos(angle)), z + length * std::sin(angle)});
  }
  return outline;
}

/** The same outline, which begins at another vertex, and in the other direction. */
Outline changed(const Outline &outline, size_t first, bool backwards)
{
  Outline out;
  for (size_t i = 0; i < outline.size(); i++) {
    out.push_back(outline[(first + (backwards ? outline.size() - i : i)) % outline.size()]);
  }
  return out;
}

void test_revolve()
{
  FailureLog log("revolve");
  Random random(1);
  Worst worst;
  for (const NamedOutline &shape : kOutlines) {
    for (size_t first = 0; first < shape.outline.size(); first++) {
      for (const bool backwards : {false, true}) {
        const Outline outline = changed(shape.outline, first, backwards);
        check_turned(log, shape.name, program_of(outline), outline, points_around(outline, random, 70), worst);
      }
    }
  }
  for (int i = 0; i < 150; i++) {
    const Outline whole = random_outline(random);
    const Outline outline = changed(whole, size_t(random.below(int(whole.size()))), random.below(2));
    check_turned(log, "random", program_of(outline), outline, points_around(outline, random, 70), worst);
  }
  printf("revolve: largest difference %.1e of the size\n", worst.value);
  test_assert(log.finish());
}

/** Half circles that a program calculates. Their ends are on the axis only up to rounding. */
void test_turned_circle()
{
  FailureLog log("ball from sines");
  Random random(2);
  Worst worst;
  const char *const lists[] = {
      "[(6*np.sin(np.pi*i/24), 6*np.cos(np.pi*i/24)) for i in range(25)]",
      "[(6*np.sin(np.pi*i/24), -6*np.cos(np.pi*i/24)) for i in range(25)]",
      "[(6*np.cos(np.pi*(i/24 - 0.5)), 6*np.sin(np.pi*(i/24 - 0.5))) for i in range(25)]",
      "[(6*np.sin(np.pi*i/24), 6*np.cos(np.pi*i/24)) for i in range(25)] + [(0, -3), (0, 2)]",
      "[(0, 1)] + [(6*np.sin(np.pi*i/24), 6*np.cos(np.pi*i/24)) for i in range(25)] + [(0, 0)]",
  };
  Outline outline;
  for (int i = 0; i <= 24; i++) {
    outline.push_back({i % 24 ? 6 * std::sin(kPi * i / 24) : 0, 6 * std::cos(kPi * i / 24)});
  }
  for (const char *list : lists) {
    const string program = string("def sdf(p):\n    return revolve(p, ") + list + ")\n";
    const std::vector<Point> points = points_around(outline, random, 300);
    check_turned(log, "half circle", program, outline, points, worst);

    /* Nothing inside of the ball is near the surface, on the axis neither. */
    std::vector<double> values;
    if (values_of(log, program, {{0, 0, 0}, {0, 0, 3}, {1e-17, 0, -4}, {0, 0, 5.9}, {0, 0, 6.1}}, values)) {
      log.check(values[0] < -5.9 && values[1] < -2.9 && values[2] < -1.9 && values[3] < -0.09 && values[4] > 0.09,
                [&] { fprintf(stderr, "on the axis: %g %g %g", values[0], values[1], values[2]); });
    }
  }
  printf("half circles: largest difference %.1e of the size\n", worst.value);
  test_assert(log.finish());
}

/** The points can be moved and turned before. */
void test_moved_revolve()
{
  FailureLog log("moved revolve");
  Random random(3);
  std::vector<Point> points;
  for (int i = 0; i < 200; i++) {
    points.push_back({random.between(-9, 9), random.between(-9, 9), random.between(-9, 9)});
  }
  std::vector<double> turned, cylinder;
  const string at = "def sdf(p):\n    q = turn(move(p, (1, 2, 3)), 'x', 90)\n    return ";
  log.count_case();
  if (values_of(log, at + "revolve(q, [(0, -2), (3, -2), (3, 2), (0, 2)])\n", points, turned) &&
      values_of(log, at + "cylinder(q, 3, 4)\n", points, cylinder))
  {
    for (size_t i = 0; i < points.size(); i++) {
      log.check(std::fabs(turned[i] - cylinder[i]) < 1e-13, [&] { fprintf(stderr, "%g, %g", turned[i], cylinder[i]); });
    }
  }
  test_assert(log.finish());
}

/* ---- around ---- */

struct Repeated {
  const char *shape; /* of q, in a sector around +x that is 1/12 of a turn wide */
  bool symmetric;    /* in the plane y = 0 */
};

const Repeated kRepeated[] = {
    {"sphere(move(q, (10, 0, 1)), 2)", true},
    {"box(move(q, (9, 0, 0)), 6, 2, 4)", true},
    {"cone(q, (4, 0, -3), (12, 0, 5), 0.5, 2)", true},
    {"sphere(move(q, (10, 1, 0)), 1.2)", false},
    {"cone(q, (6, 1, 0), (12, -1.5, 3), 0.4, 0.9)", false},
    {"box(turn(move(q, (9, -0.5, 0)), 'z', 20), 4, 1, 3)", false},
};

void test_around()
{
  FailureLog log("around");
  Random random(4);
  double worst = 0;
  int inside = 0;
  for (const int count : {1, 2, 3, 4, 5, 7, 8, 12}) {
    std::vector<Point> points = {{0, 0, 0}, {-10, 0, 1}, {-10, -0.0, 1}, {-10, 1e-15, 1}, {-10, -1e-15, 1}, {10, 0, 1}};
    for (int i = 0; i < 400; i++) {
      /* half of them near a copy or on the border between two */
      const double r = random.between(0, 15);
      const double angle = i % 4 == 0 ? kPi * random.below(2 * count) / count : random.between(-kPi, kPi);
      points.push_back({r * std::cos(angle), r * std::sin(angle), random.between(-5, 6)});
    }
    for (const Repeated &one : kRepeated) {
      const string start = "def one(q):\n    return " + string(one.shape) + "\ndef sdf(p):\n    ";
      std::vector<double> repeated, copies;
      log.count_case();
      if (!values_of(log, start + "return one(around(p, " + to_string(count) + "))\n", points, repeated) ||
          !values_of(log, start + "return union(*[one(turn(p, 'z', 360*i/" + to_string(count) + ")) for i in range(" +
                              to_string(count) + ")])\n",
                     points, copies))
      {
        continue;
      }
      for (size_t i = 0; i < points.size(); i++) {
        const double off = std::fabs(repeated[i] - copies[i]);
        inside += copies[i] < 0;
        worst = one.symmetric ? std::max(worst, off) : worst;
        log.check((copies[i] < 0) == (repeated[i] < 0) || off < 1e-12, [&] {
          fprintf(stderr, "%d times %s at %g %g %g: %g, copies: %g", count, one.shape, points[i].x, points[i].y,
                  points[i].z, repeated[i], copies[i]);
        });
        log.check(!one.symmetric || off < 1e-13, [&] {
          fprintf(stderr, "%d times %s at %g %g %g: %.17g, copies: %.17g", count, one.shape, points[i].x, points[i].y,
                  points[i].z, repeated[i], copies[i]);
        });
      }
    }
  }
  /* the copy as it is written, not between two copies */
  std::vector<double> values;
  if (values_of(log, "def sdf(p):\n    return sphere(move(around(p, 8), (30, 0, 0)), 4)\n",
                {{30, 0, 0}, {0, -30, 0}, {30 * std::cos(kPi / 8), 30 * std::sin(kPi / 8), 0}}, values))
  {
    log.check(std::fabs(values[0] + 4) < 1e-13 && std::fabs(values[1] + 4) < 1e-13 && values[2] > 5,
              [&] { fprintf(stderr, "ring of balls: %g %g %g", values[0], values[1], values[2]); });
  }
  log.check(inside > 500, [&] { fprintf(stderr, "only %d points are inside", inside); });
  printf("around: largest difference from copies %.1e, %d values inside\n", worst, inside);
  test_assert(log.finish());
}

/* ---- curve ---- */

/** The value of `result` after a program's lines, as rows of numbers. */
struct Rows {
  std::vector<std::vector<double>> row;
  bool ok = false, arrays = true; /* each element is an array of one dimension, or each is a number */
  string text;                    /* of the fault */
};

Rows result_of(const string &program)
{
  lang::Memory memory;
  litestl::util::Vector<lang::Token> tokens;
  lang::Syntax syntax;
  ReadFault fault;
  lang::Context context(memory, 0, fault);
  lang::Value value;
  Rows out;
  out.ok = lang::tokenize(program, memory, tokens, fault) && lang::parse(tokens, memory, syntax, fault) &&
           lang::run_lines(context, syntax, "result", value) && value.is(lang::Value::Kind::list);
  out.text = fault.text.c_str();
  for (int32_t i = 0; out.ok && i < value.list->count; i++) {
    const lang::Value &item = value.list->items[i];
    const bool array = item.is(lang::Value::Kind::array) && item.array->dimensions == 1;
    out.arrays = i ? out.arrays : array;
    out.ok = array ? out.arrays : !out.arrays && item.is(lang::Value::Kind::number);
    if (array) {
      out.row.emplace_back(item.array->data, item.array->data + item.array->count());
    }
    else if (out.ok) {
      out.row.push_back({item.number});
    }
  }
  return out;
}

/** The same curve from repeated interpolation (Barry and Goldman 1988), at u from 0 to the number of pieces. */
double interpolated(const std::vector<std::vector<double>> &points, size_t axis, double u)
{
  const int last = int(points.size()) - 1, piece = std::min(int(u), last - 1);
  double a[4];
  for (int i = 0; i < 4; i++) {
    a[i] = points[size_t(std::clamp(piece - 1 + i, 0, last))][axis];
  }
  const double t = u - piece; /* the four have the places -1, 0, 1 and 2 */
  const auto mix = [&](double from, double to, double v, double w) {
    return ((to - t) * v + (t - from) * w) / (to - from);
  };
  const double b0 = mix(-1, 0, a[0], a[1]), b1 = mix(0, 1, a[1], a[2]), b2 = mix(1, 2, a[2], a[3]);
  return mix(0, 1, mix(-1, 1, b0, b1), mix(0, 2, b1, b2));
}

void test_curve()
{
  FailureLog log("curve");
  Random random(5);
  double worst = 0;
  for (int round = 0; round < 300; round++) {
    const int count = 2 + random.below(6), columns = 1 + random.below(4), n = 1 + random.below(9);
    std::vector<std::vector<double>> points;
    string list, backwards;
    for (int i = 0; i < count; i++) {
      points.emplace_back();
      string point;
      for (int j = 0; j < columns; j++) {
        points.back().push_back(random.between(-10, 10));
        point += text_of(points.back().back()) + (j + 1 < columns ? ", " : "");
      }
      point = columns > 1 ? "(" + point + ")" : point;
      list += point + ", ";
      backwards = point + ", " + backwards;
    }
    const char *const forms[] = {"[", "]", "(", ")", "np.array([", "])"};
    const int form = 2 * random.below(3);
    const Rows made = result_of("result = curve(" + string(forms[form]) + list + forms[form + 1] + ", " +
                                to_string(n) + ")\n");
    const Rows other = result_of("result = curve([" + backwards + "], n=" + to_string(n) + ")\n");
    log.count_case();
    const size_t size = size_t((count - 1) * n + 1);
    if (!log.check(made.ok && other.ok && made.row.size() == size && other.row.size() == size &&
                       made.arrays == (columns > 1),
                   [&] {
                     fprintf(stderr, "[%s], %d: %d rows. %s", list.c_str(), n, int(made.row.size()), made.text.c_str());
                   }))
    {
      continue;
    }
    for (size_t i = 0; i < size; i++) {
      const size_t piece = std::min(i / size_t(n), size_t(count) - 2);
      bool ok = int(made.row[i].size()) == columns;
      for (int j = 0; ok && j < columns; j++) {
        const double v = made.row[i][size_t(j)], a = points[piece][size_t(j)], b = points[piece + 1][size_t(j)];
        double wanted = interpolated(points, size_t(j), double(i) / n);
        if (columns == 1) {
          wanted = std::clamp(wanted, std::min(a, b), std::max(a, b));
          ok = v >= std::min(a, b) && v <= std::max(a, b);
        }
        /* It goes through the points without rounding. */
        const bool at_point = i % size_t(n) == 0;
        ok = ok && (!at_point || v == points[i / size_t(n)][size_t(j)]);
        worst = std::max(worst, std::fabs(v - wanted));
        ok = ok && std::fabs(v - wanted) < 1e-13 && std::fabs(v - other.row[size - 1 - i][size_t(j)]) < 1e-13;
      }
      log.check(ok, [&] { fprintf(stderr, "[%s], %d: row %d is wrong", list.c_str(), n, int(i)); });
    }
  }

  /* Radii that would dip to -0.22 */
  const Rows radii = result_of("result = curve([14, 7, 0.4, 0], 20)\n");
  int zeros = 0;
  for (const std::vector<double> &r : radii.row) {
    zeros += r[0] == 0;
    log.check(r[0] >= 0 && r[0] <= 14, [&] { fprintf(stderr, "radius %g", r[0]); });
  }
  log.check(radii.ok && radii.row.size() == 61 && zeros > 5, [&] { fprintf(stderr, "%d radii are 0", zeros); });
  printf("curve: largest difference %.1e\n", worst);
  test_assert(log.finish());
}

/** Curves with the shapes that they are for. */
void test_curves_in_shapes()
{
  FailureLog log("curves in shapes");
  std::vector<double> v;
  const char *const limb = "def sdf(p):\n"
                           "    points = [(0, 0, 0), (4, 0, 10), (0, 3, 20), (-5, 3, 24)]\n"
                           "    return sweep(p, curve(points, 6), curve([14, 7, 0.4, 0], 6))\n";
  log.count_case();
  if (values_of(log, limb, {{0, 0, 0}, {0, 0, -14}, {0, 0, -15}, {-5, 3, 24}}, v)) {
    log.check(std::fabs(v[0] + 14) < 0.5 && std::fabs(v[1]) < 1e-12 && std::fabs(v[2] - 1) < 1e-12 &&
                  std::fabs(v[3]) < 1e-12,
              [&] { fprintf(stderr, "limb: %g %g %g %g", v[0], v[1], v[2], v[3]); });
  }
  const char *const bowl =
      "def sdf(p):\n"
      "    side = curve([(6, 0), (14, 4), (18, 12), (18, 20)], 8)\n"
      "    inner = curve([(16.5, 20), (16.5, 12), (12.5, 5.5), (0, 2)], 8)\n"
      "    bowl = part(revolve(p, [(0, 0)] + side + inner), 'bowl', 'clay')\n"
      "    ring = sphere(move(around(p, 12), (18, 0, 16)), 1.5)\n"
      "    return smooth_union(bowl, part(ring, 'balls', 'glaze'), 0.5)\n";
  log.count_case();
  if (values_of(log, bowl, {{0, 0, 1}, {0, 0, 3}, {0, 0, 0}, {0, 17.25, 19}, {0, 0, 19}, {-19, 0, 16}, {0, 0, -5}}, v))
  {
    log.check(std::fabs(v[0] + 1) < 0.1 && v[1] > 0.5 && std::fabs(v[2]) < 1e-12 && v[3] < -0.65 && v[4] > 10 &&
                  v[5] < -0.4 && std::fabs(v[6] - 5) < 1e-12,
              [&] { fprintf(stderr, "bowl: %g %g %g %g %g %g %g", v[0], v[1], v[2], v[3], v[4], v[5], v[6]); });
  }
  test_assert(log.finish());
}

/* ---- part ---- */

/** Balls with radius 1, 2, 3 and so on, each marked. */
const char *const kParts = "names = [('leaf', 'green'), ('stem', 'wood')]\n"
                           "def ball(p, r):\n"
                           "    return sphere(move(p, (10*r, 0, 0)), r)\n"
                           "def sdf(p):\n"
                           "    all = [part(ball(p, 1), 'base', 'steel')]\n"
                           "    for i in range(3):\n"
                           "        all.append(part(ball(p, i + 2), 'limb', 'bark', i))\n"
                           "    for name, material in names:\n"
                           "        all.append(part(ball(p, len(all) + 1), name, material))\n"
                           "    all.append(part(ball(p, 7), 'base', 'steel'))\n"
                           "    all.append(part(ball(p, 8), 'limb', 'bark', 2.0))\n"
                           "    all.append(part(ball(p, 9), 'limb', i=None, material='bark'))\n"
                           "    all.append(part(ball(p, 10), 'limb', 'stone', -1))\n"
                           "    all.append(part(ball(p, 11), 'A-b_c.9', 'x'))\n"
                           "    all.append(part(ball(p, 12), 'base', 'steel', 0))\n"
                           "    unused = part(ball(p, 13), 'unused', 'glass')\n"
                           "    return union(*all)\n";

struct Expected {
  int part;
  const char *name, *material;
};
/** For the radii from 1 on. */
const Expected kExpected[] = {
    {0, "base", "steel"},     {1, "limb[0]", "bark"}, {2, "limb[1]", "bark"},   {3, "limb[2]", "bark"},
    {4, "leaf", "green"},     {5, "stem", "wood"},    {0, "base", "steel"},     {3, "limb[2]", "bark"},
    {6, "limb", "bark"},      {7, "limb[-1]", "stone"}, {8, "A-b_c.9", "x"},    {9, "base[0]", "steel"},
};

void test_parts()
{
  FailureLog log("parts");
  ModelText text;
  ReadFault fault;
  test_assert(read_model(kParts, {}, text, fault));
  const Formula &f = text.formula;
  int marks = 0;
  for (const Formula::Node &node : f.nodes) {
    if (node.op != Op::mark) {
      continue;
    }
    const Formula::Node &ball = f.nodes[node.arg[0]];
    const int number = int(f.numbers[node.first_number]);
    const int radius = ball.op == Op::sphere ? int(f.numbers[ball.first_number]) : 0;
    marks++;
    log.count_case();
    if (!log.check(radius >= 1 && radius <= int(std::size(kExpected)) && number < int(text.parts.size()),
                   [&] { fprintf(stderr, "mark %d around radius %d", number, radius); }))
    {
      continue;
    }
    const Expected &e = kExpected[radius - 1];
    const string name = text.parts[number].name.c_str(), material = text.parts[number].material.c_str();
    log.check(number == e.part && name == e.name && material == e.material, [&] {
      fprintf(stderr, "radius %d: part %d, %s, %s", radius, number, name.c_str(), material.c_str());
    });
  }
  log.check(marks == int(std::size(kExpected)), [&] { fprintf(stderr, "%d marks", marks); });
  /* A part that the result doesn't use keeps its number. */
  log.check(text.parts.size() == 11 && string(text.parts[10].name.c_str()) == "unused",
            [&] { fprintf(stderr, "%d parts", int(text.parts.size())); });

  /* The limits of a name, and a program without parts */
  const string sixty(60, 'n');
  log.check(read_model("def sdf(p):\n    return part(sphere(p, 1), '" + sixty + "', '" + sixty + "', 1000)\n", {}, text,
                       fault) &&
                text.parts.size() == 1 && text.parts[0].name.c_str() == sixty + "[1000]" &&
                text.parts[0].material.c_str() == sixty,
            [&] { fprintf(stderr, "60 letters: %s", fault.text.c_str()); });
  log.check(read_model("def sdf(p):\n    return sphere(p, 1)\n", {}, text, fault) && text.parts.size() == 0,
            [&] { fprintf(stderr, "no parts: %s", fault.text.c_str()); });

  /* The value stays the same, to the last bit. */
  Random random(6);
  std::vector<Point> points;
  for (int i = 0; i < 100; i++) {
    points.push_back({random.between(-3, 3), random.between(-3, 3), random.between(-3, 3)});
  }
  std::vector<double> plain, marked;
  if (values_of(log, "def sdf(p):\n    return box(p, 1, 2, 3) + 0.1*np.sin(p[:, 0])\n", points, plain) &&
      values_of(log, "def sdf(p):\n    return part(part(box(p, 1, 2, 3), 'a', 'b') + 0.1*np.sin(p[:, 0]), 'c', 'd')\n",
                points, marked))
  {
    log.check(plain == marked, [] { fprintf(stderr, "`part` changes the value"); });
  }
  test_assert(log.finish());
}

/* ---- names of the library that a program defines itself ---- */

/** Names can be added to the library later. A program that already has a function with such a name keeps its meaning. */
void test_own_names()
{
  FailureLog log("own functions with names of the library");
  std::vector<double> v;
  log.count_case();
  if (values_of(log,
                "def smooth_intersect(a, b):\n    return a + b\n"
                "def sdf(p):\n    return smooth_intersect(p[:, 0], 5)\n",
                {{2, 0, 0}}, v))
  {
    log.check(v[0] == 7, [&] { fprintf(stderr, "%g instead of 7", v[0]); });
  }
  test_assert(log.finish());
}

/* ---- the owner of a rounded edge ---- */

void test_owner_of_rounded_edge()
{
  FailureLog log("smooth_intersect keeps the parts");
  ModelText text;
  ReadFault fault;
  test_assert(read_model("def sdf(p):\n"
                         "    return smooth_intersect(part(p[:, 0], 'a', 'steel'), part(p[:, 1], 'b', 'wood'), 0.5)\n",
                         {}, text, fault));
  Model model;
  test_assert(!model.build(text.formula));
  /* The larger distance decides, as with `intersect`. */
  const double x[2] = {1, -1}, y[2] = {-1, 1}, z[2] = {0, 0};
  int32_t owners[2] = {-1, -1};
  find_owners(model, x, y, z, 2, owners);
  log.count_case();
  log.check(owners[0] == 0 && owners[1] == 1, [&] { fprintf(stderr, "owners %d and %d", owners[0], owners[1]); });
  test_assert(log.finish());
}

/* ---- errors ---- */

struct Wrong {
  const char *program;
  int line, column;
  const char *text;
};

const Wrong kWrong[] = {
    {"def sdf(p):\n    return part(5, 'a', 'b')\n", 2, 12,
     "`part` needs a distance that depends on p, not the number 5"},
    {"def sdf(p):\n    return part(p, 'a', 'b')\n", 2, 12,
     "`part` needs distances, one number for each point, not an array of shape (n, 3)"},
    {"def sdf(p):\n    return part('a', 'b', sphere(p, 1))\n", 2, 12,
     "`part` needs distances, one number for each point, not the text `a`"},
    {"def sdf(p):\n    return part(sphere(p, 1), 'a')\n", 2, 12,
     "`part` needs `material`. Its arguments are: d, name, material, i"},
    {"def sdf(p):\n    return part(sphere(p, 1), 'a', 'b', 1, 2)\n", 2, 12,
     "`part` got 5 arguments, but has at most 4: d, name, material, i"},
    {"def sdf(p):\n    return part(sphere(p, 1), 3, 'b')\n", 2, 12,
     "`name` has to be a text, as in `'steel'`, not the number 3"},
    {"def sdf(p):\n    return part(sphere(p, 1), 'a', None)\n", 2, 12,
     "`material` has to be a text, as in `'steel'`, not `None`"},
    {"def sdf(p):\n    return part(sphere(p, 1), '', 'b')\n", 2, 12, "`name` is empty"},
    {"def sdf(p):\n    return part(sphere(p, 1), 'my part', 'b')\n", 2, 12,
     "`name` has to begin with a letter, and can only have letters, digits, `_`, `-` and `.`, but is `my part`"},
    {"def sdf(p):\n    return part(sphere(p, 1), 'limb[3]', 'b')\n", 2, 12,
     "`name` has to begin with a letter, and can only have letters, digits, `_`, `-` and `.`, but is `limb[3]`"},
    {"def sdf(p):\n    return part(sphere(p, 1), 'a', '2x4')\n", 2, 12,
     "`material` has to begin with a letter, and can only have letters, digits, `_`, `-` and `.`, but is `2x4`"},
    {"def sdf(p):\n    return part(sphere(p, 1), 'a123456789b123456789c123456789d123456789e123456789f123456789x', "
     "'b')\n",
     2, 12, "`name` has 61 characters, but at most 60 are possible"},
    {"def sdf(p):\n    return part(sphere(p, 1), 'a', 'b', 0.5)\n", 2, 12,
     "`i` has to be a whole number, not 0.5. Write `int(...)` or `//`."},
    {"def sdf(p):\n    return part(sphere(p, 1), 'a', 'b', p[:, 0])\n", 2, 12, "`i` can't depend on p"},
    {"def sdf(p):\n    a = part(sphere(p, 1), 'limb', 'bark', 3)\n    b = part(sphere(p, 2), 'limb', 'moss', 2)\n"
     "    return union(a, b, part(sphere(p, 3), 'limb', 'moss', 3))\n",
     4, 24, "the part `limb[3]` already has the material `bark` in line 2, so it can't have `moss` here"},

    {"a = curve([1], 3)\n", 1, 5, "`curve` needs at least 2 points, but got 1"},
    {"a = curve([], 3)\n", 1, 5, "`curve` needs at least 2 points, but got 0"},
    {"a = curve([1, 2], 0)\n", 1, 5, "`n` has to be at least 1, but is 0"},
    {"a = curve([1, 2], 1.5)\n", 1, 5, "`n` has to be a whole number, not 1.5. Write `int(...)` or `//`."},
    {"a = curve([1, 2])\n", 1, 5, "`curve` needs `n`. Its arguments are: points, n"},
    {"a = curve(3, 2)\n", 1, 5, "`points` has to be a list, not the number 3"},
    {"a = curve([1, 2, 3], 2500)\n", 1, 5, "a list with 5001 elements is too long: at most 5000 are possible"},
    {"a = curve(range(5000), 10**15)\n", 1, 5,
     "a list with 4999000000000000001 elements is too long: at most 5000 are possible"},
    {"a = curve([(1, 2), (3, 4), (5, 6, 7)], 3)\n", 1, 5,
     "the points of `curve` have to be of one kind, but some have 2 and some 3 numbers"},
    {"a = curve([1, (3, 4)], 3)\n", 1, 5,
     "the points of `curve` have to be of one kind, but some have 1 and some 2 numbers"},
    {"a = curve([(1, 2, 3, 4, 5), (1, 2, 3, 4, 5)], 3)\n", 1, 5,
     "the points of `curve` have 2 to 4 coordinates, or are plain numbers, but one has 5"},
    {"a = curve(['a', 'b'], 3)\n", 1, 5,
     "the points of `curve` have to be known numbers, or lists of 2 to 4 known numbers, not the text `a`"},
    {"a = curve([(1, 'b'), (1, 2)], 3)\n", 1, 5, "an array can only have numbers, not the text `b`"},
    {"a = curve([1e200, 1], 3)\n", 1, 5, "`points` is too large: 1e+200"},
    {"def sdf(p):\n    return curve([p[:, 0], 1], 3)[1]\n", 2, 12,
     "the points of `curve` have to be known numbers, or lists of 2 to 4 known numbers, not one number for each point"},
    {"def sdf(p):\n    return curve([(p[:, 0], 1), (1, 2)], 3)[1][0]\n", 2, 12,
     "`points` can't depend on p here. It has to be the same for all points."},

    {"def sdf(p):\n    return revolve(p, [(1, 0), (2, 0), (-0.5, 3)])\n", 2, 12,
     "the outline of `revolve` has the point (-0.5, 3), but its first number is the distance from the axis and can't "
     "be negative"},
    {"def sdf(p):\n    return revolve(p, [(1, 0), (2, 0), (-1e-8, 3)])\n", 2, 12,
     "the outline of `revolve` has the point (-1e-08, 3), but its first number is the distance from the axis and can't "
     "be negative"},
    {"def sdf(p):\n    return revolve(p, [(1, 0), (2, 0), (2, 0), (1, 0)])\n", 2, 12,
     "the outline of `revolve` needs at least 3 different points"},
    {"def sdf(p):\n    return revolve(p, [(0, 0), (0, 5), (0, 0), (2, 3)])\n", 2, 12,
     "the outline of `revolve` needs at least 3 different points"},
    {"def sdf(p):\n    return revolve(p, [])\n", 2, 12, "the outline of `revolve` needs at least 3 different points"},
    {"def sdf(p):\n    return revolve(p, [(0, 0), (0, 5), (0, 7)])\n", 2, 12,
     "all points of the outline of `revolve` are on the axis. It needs points (r, z) with r > 0."},
    {"def sdf(p):\n    return revolve(p, [(1, 0, 0), (2, 0, 0), (2, 3, 0)])\n", 2, 12,
     "`outline` has to be 2 numbers r, z, not a tuple with 3 elements"},
    {"def sdf(p):\n    return revolve(p, [(1, 0), (9e99, 0), (2, 3)])\n", 2, 12,
     "the outline of `revolve` is too large: 9e+99"},
    {"def sdf(p):\n    return revolve(p[:, 0], [(1, 0), (2, 0), (2, 3)])\n", 2, 12,
     "the first argument of `revolve` has to be p, or points made from it with x, y and z, not one number for each "
     "point"},

    {"def sdf(p):\n    return sphere(around(p, 0), 1)\n", 2, 19, "`count` has to be at least 1, but is 0"},
    {"def sdf(p):\n    return sphere(around(p, 2.5), 1)\n", 2, 19,
     "`count` has to be a whole number, not 2.5. Write `int(...)` or `//`."},
    {"def sdf(p):\n    return sphere(around(8, p), 1)\n", 2, 19,
     "the first argument of `around` has to be p, or points made from it with x, y and z, not the number 8"},

    {"def sdf(p):\n    return revolv(p, [(1, 0), (2, 0), (2, 3)])\n", 2, 12,
     "unknown name `revolv`. Did you mean `revolve`?"},
    {"def sdf(p):\n    return sphere(arround(p, 3), 1)\n", 2, 19, "unknown name `arround`. Did you mean `around`?"},
    {"a = np.curve([1, 2], 3)\n", 1, 5, "`np.curve` isn't available. Write `curve` without `np.`."},
};

void test_errors()
{
  FailureLog log("errors of the additions", 60);
  for (const Wrong &wrong : kWrong) {
    string program = wrong.program;
    if (program.find("sdf") == string::npos) {
      program += "def sdf(p):\n    return sphere(p, 1)\n";
    }
    ModelText text;
    ReadFault fault;
    const bool ok = read_model(program, {}, text, fault);
    log.count_case();
    log.check(!ok && fault.line == wrong.line && fault.column == wrong.column &&
                  string(fault.text.c_str()) == wrong.text && text.parts.size() == 0,
              [&] {
                fprintf(stderr, "%s%s line %d, column %d: %s\n  expected line %d, column %d: %s", program.c_str(),
                        ok ? "is read" : "refused", fault.line, fault.column, fault.text.c_str(), wrong.line,
                        wrong.column, wrong.text);
              });
  }
  test_assert(log.finish());
}

/* ---- work that a short text can ask for ---- */

const char *const kHeavy[] = {
    "    for i in range(5000):\n        c = curve(range(5000), 1)\n    return sphere(p, 1)\n",
    "    for i in range(5000):\n        c = curve([(1, 2, 3, 4), (5, 6, 7, 8)], 4999)\n    return sphere(p, 1)\n",
    "    d = sphere(p, 1)\n    for i in range(5000):\n        for j in range(5000):\n"
    "            e = part(d, 'n123456789m123456789', 'n123456789m123456789', i*5000 + j)\n    return d\n",
    "    d = sphere(p, 1)\n    for i in range(5000):\n        for j in range(5000):\n"
    "            e = part(d, 'a', 'b')\n    return d\n",
    "    q = [(1 + i % 2, i) for i in range(4990)]\n    d = p[:, 0]\n    for i in range(5000):\n"
    "        d = union(d, revolve(p, q))\n    return d\n",
    "    q = [((i % 3) % 2, i) for i in range(4990)]\n    d = p[:, 0]\n    for i in range(5000):\n"
    "        d = union(d, revolve(p, q + [(3, i)]))\n    return d\n",
    "    for i in range(5000):\n        p = around(p, i + 1)\n    return sphere(p, 1)\n",
    "    a = []\n    a.append(a)\n    return curve(a, 3)\n",
    "    a = [1]\n    a.append(a)\n    return curve(a, 3)\n",
    "    a = [1]\n    a.append(a)\n    return revolve(p, a)\n",
    "    a = [1]\n    a.append(a)\n    return part(p[:, 0], a, a, a)\n",
};

void test_heavy_work()
{
  FailureLog log("heavy work of the additions");
  double slowest = 0;
  int refused = 0;
  for (const char *body : kHeavy) {
    ModelText text;
    ReadFault fault;
    const auto start = std::chrono::steady_clock::now();
    const bool ok = read_model(string("def sdf(p):\n") + body, {}, text, fault);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    slowest = std::max(slowest, ms);
    refused += !ok;
    log.count_case();
    log.check(ok || (fault.line > 0 && fault.text.size() > 0),
              [&] { fprintf(stderr, "line %d: %s\n%s", fault.line, fault.text.c_str(), body); });
    printf("%.0f ms: %s\n", ms, ok ? "is read" : fault.text.c_str());
  }
  printf("heavy work: %d programs, %d are refused, slowest %.0f ms\n", int(std::size(kHeavy)), refused, slowest);
  test_assert(log.finish());
}

void test_all()
{
  const auto start = std::chrono::steady_clock::now();
  const auto lap = [&](const char *name) {
    printf("%s: %.2f s\n", name,
           std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  };
  test_revolve();
  test_turned_circle();
  test_moved_revolve();
  lap("up to revolve");
  test_around();
  test_curve();
  test_curves_in_shapes();
  lap("up to curve");
  test_parts();
  test_own_names();
  test_owner_of_rounded_edge();
  test_errors();
  test_heavy_work();
  lap("all");
}

} // namespace

int main()
{
  const size_t before = litestl::alloc::getMemorySize();
  test_all();
  test_assert(litestl::alloc::getMemorySize() == before);
  return test_end();
}
