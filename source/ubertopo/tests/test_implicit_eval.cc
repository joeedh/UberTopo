/* implicit/eval: values, intervals and shorter graphs (plan 2026-12-30-implicit-evaluator, checks 1 to 5).
 *
 * The 12 models come from the experiment with modeling languages. Their reference values and counts of cubes were
 * calculated by a Python version that was checked by itself.
 *
 *   test_implicit_eval [--speed]    --speed: also rough times, which depend on the machine */

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <memory>

#include "litestl/tests/test_harness.h"
#include "support/implicit_model.h"
#include "support/implicit_random.h"
#include "ubertopo/implicit/eval/evaluator.h"

using namespace implicit_test;
using litestl::test::cases;
using litestl::test::FailureLog;
using ubertopo::implicit::check;
using ubertopo::implicit::cube_box;
using ubertopo::implicit::Evaluator;
using ubertopo::implicit::Graph;
using ubertopo::implicit::GraphNode;
using ubertopo::implicit::Interval;
using ubertopo::implicit::Model;

test_init;

namespace {

/** Bounds need this much around a cube, because slopes are differences to points 1e-4 h beside a corner. */
constexpr double kMargin = 2e-4;
constexpr double kStep = 1e-4;

struct Loaded {
  ModelFile file;
  Model model;
};

/** Equal bits, or both not a number. */
bool same(double a, double b)
{
  return memcmp(&a, &b, sizeof(a)) == 0 || (a != a && b != b);
}

/** Whether @p v may be a value where the interval is @p in. */
bool allowed(const Interval &in, double v)
{
  return !in.bounded() || (v >= in.lo && v <= in.hi); /* false for not-a-number */
}

void print_box(const Box &b)
{
  fprintf(stderr, "box [%a %a] [%a %a] [%a %a]", b.lo[0], b.hi[0], b.lo[1], b.hi[1], b.lo[2], b.hi[2]);
}

/* ---- check 1 ---- */

void test_reference_values(const Loaded &m)
{
  FailureLog log("reference values");
  Evaluator evaluator(m.model);
  const int n = int(m.file.x.size());
  Vector<double> v;
  v.resize(size_t(n));
  evaluator.values(m.model.graph(), m.file.x.data(), m.file.y.data(), m.file.z.data(), n, v.data());
  double worst = 0;
  for (int i = 0; i < n; i++) {
    const double off = std::fabs(v[i] - m.file.value[i]) / m.file.size();
    worst = std::max(worst, off);
    log.count_case();
    log.check(off <= 1e-9, [&] { fprintf(stderr, "%s point %d: %g, not %g", m.file.name.c_str(), i, v[i], m.file.value[i]); });
  }
  printf("%s: largest difference %.1e of the model's size\n", m.file.name.c_str(), worst);
  test_assert(log.finish());
}

/* ---- check 2 ---- */

/** Bounds all nodes of @p model in the box and compares them with values at points of the box. */
void check_intervals(FailureLog &log, Evaluator &evaluator, const Graph &graph, const Box &box, const Points &points,
                     const char *what)
{
  evaluator.bound(graph, box);
  const int n = points.count(), nodes = int(graph.nodes.size());
  Vector<double> v;
  v.resize<false>(size_t(n) * nodes);
  evaluator.all_values(graph, points.x.data(), points.y.data(), points.z.data(), n, v.data());
  for (int i = 0; i < nodes; i++) {
    const Interval in = evaluator.intervals()[size_t(i)];
    log.count_case();
    for (int j = 0; j < n; j++) {
      const double a = v[i * n + j];
      if (!allowed(in, a)) {
        log.fail([&] {
          fprintf(stderr, "%s node %d (%s): %a isn't in [%a, %a], at %a %a %a, ", what, i,
                  std::string(op_name(graph.nodes[i].op)).c_str(), a, in.lo, in.hi, points.x[j], points.y[j],
                  points.z[j]);
          print_box(box);
        });
        break;
      }
    }
  }
}

/** One operation of the coordinates. Its constants, which are special places for boxes, go to @p special. */
Formula single(Random &r, Op op, Vector<double> &special)
{
  Formula f;
  const int32_t x = f.add(Op::x), y = f.add(Op::y), z = f.add(Op::z);
  const int32_t arg[3] = {x, y, z};
  switch (op) {
    case Op::mod: {
      const double q = r.one_in(4) ? r.magnitude(-3, 0) : r.between(0.1, 3);
      for (int i = -3; i <= 3; i++) {
        special.append(i * q);
      }
      f.add(op, x, f.constant(q));
      return f;
    }
    case Op::both:
    case Op::either: {
      const int32_t a = f.add(Op::less, x, y);
      f.add(op, a, f.add(Op::less_equal, z, x));
      return f;
    }
    case Op::where: {
      const int32_t a = f.add(r.coin() ? Op::less : Op::less_equal, x, r.coin() ? f.constant(0) : y);
      f.add(op, a, y, z);
      return f;
    }
    case Op::smooth_union: {
      const double k = r.one_in(5) ? 0 : r.between(0, 1);
      special.append(k);
      f.add(op, x, y, r.coin() ? f.constant(k) : z);
      return f;
    }
    case Op::mark:
      f.mark(x, 3);
      return f;
    case Op::mul:
      f.add(op, x, r.coin() ? x : y);
      return f;
    case Op::floor:
      for (int i = -3; i <= 3; i++) {
        special.append(i);
      }
      f.add(op, r.coin() ? x : f.add(Op::mul, x, f.constant(r.magnitude(0, 20))));
      return f;
    case Op::log:
      special.append(1);
      f.add(op, x);
      return f;
    case Op::pow:
      special.append(1);
      f.pow(r.coin() ? x : f.add(Op::abs, x), r.one_in(3) ? r.magnitude(-3, 2) : r.between(0.3, 4));
      return f;
    case Op::sin:
    case Op::cos:
      for (int i = -4; i <= 4; i++) {
        special.append(i * 1.5707963267948966);
      }
      f.add(op, f.add(Op::mul, x, f.constant(r.one_in(4) ? r.magnitude(0, 6.5) : 1)));
      return f;
    default:
      break;
  }
  if (is_shape(op)) {
    const Vector<double> v = random_shape(r, op);
    for (const double a : v) {
      special.append(a);
      special.append(a / 2);
    }
    f.add(op, x, y, z, {v.data(), v.size()});
    return f;
  }
  const int n = argument_count(op);
  f.add(op, n > 0 ? arg[0] : -1, n > 1 ? arg[1] : -1, n > 2 ? arg[2] : -1);
  return f;
}

void test_single_operations()
{
  FailureLog log("operations");
  Random r(11);
  for (int op = int(Op::add); op <= int(Op::extrude); op++) {
    const int rounds = int(cases(ubertopo::implicit::is_shape(Op(op)) ? 60 : 20));
    int bounded = 0, all = 0;
    for (int i = 0; i < rounds; i++) {
      Vector<double> special;
      const Formula f = single(r, Op(op), special);
      Model model;
      test_assert(!model.build(f));
      Evaluator evaluator(model);
      for (int j = 0; j < 60; j++) {
        const Box box = random_box(r, special);
        Points points;
        add_points(r, box, special, 24, points);
        check_intervals(log, evaluator, model.graph(), box, points, "single");
        bounded += evaluator.intervals()[size_t(f.root)].bounded();
        all++;
      }
    }
    /* Only these may give up, and none of them often. */
    const bool may_give_up = Op(op) == Op::div || Op(op) == Op::sqrt || Op(op) == Op::sin || Op(op) == Op::cos ||
                             Op(op) == Op::log || Op(op) == Op::pow;
    test_assert(bounded > all / 4 && (may_give_up || bounded == all));
  }
  test_assert(log.finish());
}

/** Nothing may be decided by a node that could give not-a-number. */
void test_not_a_number()
{
  const Box box{{-1, 1, 1}, {1, 2, 2}};
  for (const int kind : {0, 1, 2, 3, 4}) {
    Formula f;
    const int32_t x = f.add(Op::x), y = f.add(Op::y);
    const int32_t bad = kind == 0   ? f.add(Op::sqrt, x)
                        : kind == 1 ? f.add(Op::div, y, x)
                        : kind == 3 ? f.add(Op::log, x)
                        : kind == 4 ? f.pow(x, 2)
                                    : f.add(Op::sin, f.add(Op::mul, y, f.constant(1e7)));
    const int32_t wave = f.add(Op::cos, bad);
    const int32_t least = f.add(Op::min, wave, f.constant(-5));  /* would be -5 if cos were in [-1, 1] */
    const int32_t most = f.add(Op::max, least, f.constant(100)); /* and this 100 */
    f.add(Op::smooth_union, most, f.constant(-300), f.constant(1));
    Model model;
    test_assert(!model.build(f));
    Evaluator evaluator(model);
    test_assert(evaluator.bound(model.graph(), box).has_zero());
    for (int32_t i = bad; i <= f.root; i++) {
      test_assert(evaluator.intervals()[size_t(i)].bounded() == (f.nodes[i].op == Op::constant));
    }
    Graph child;
    evaluator.shorten(child);
    test_assert(child.nodes.size() == size_t(f.root + 1) - (kind == 1 ? 0 : 1));
  }
}

/* ---- check 3 ---- */

/** Cubes at the axis, on the back side of the angle, at borders of sectors, near the surface and anywhere. */
void test_model_intervals(const Loaded &m, Random &r)
{
  FailureLog log("intervals of models");
  Evaluator evaluator(m.model);
  const int rounds = int(cases(7));
  const Vector<double> special;
  for (double half = 16; half > 0.01; half /= half > 0.3 ? 2 : 12) {
    const double s = half * m.file.cell;
    for (int i = 0; i < 6 * rounds; i++) {
      double c[3];
      for (int j = 0; j < 3; j++) {
        c[j] = r.between(m.file.lo[j], m.file.hi[j]);
      }
      const int kind = i % 6;
      if (kind == 0) {
        c[0] = s * r.between(-2, 2);
      }
      if (kind <= 1) {
        c[1] = s * r.between(-2, 2);
      }
      if (kind == 1) {
        c[0] = -std::fabs(c[0]);
      }
      if (kind == 2) {
        const double a = double(r.below(32)) * 3.141592653589793 / 16, d = r.between(0, m.file.hi[0]);
        c[0] = d * std::cos(a) + s * r.between(-1, 1);
        c[1] = d * std::sin(a) + s * r.between(-1, 1);
      }
      if (kind == 3 || kind == 4) {
        const int k = 150 + int(r.below(100)); /* reference points next to the surface */
        c[0] = m.file.x[k];
        c[1] = m.file.y[k];
        c[2] = m.file.z[k];
      }
      const Box box{{c[0] - s, c[1] - s, c[2] - s}, {c[0] + s, c[1] + s, c[2] + s}};
      Points points;
      add_points(r, box, special, 24, points);
      check_intervals(log, evaluator, m.model.graph(), box, points, m.file.name.c_str());
    }
  }
  test_assert(log.finish());
}

/* ---- check 4 ---- */

/** @p graph is @p whole for a box around the points: both must give the same bits, in batches of any size. */
void check_same_bits(FailureLog &log, Evaluator &evaluator, const Graph &whole, const Graph &graph, const Points &points,
                     const char *what, bool small_batches)
{
  const int n = points.count();
  Vector<double> a, b, c;
  a.resize<false>(size_t(n));
  b.resize<false>(size_t(n));
  c.resize<false>(size_t(n));
  evaluator.values(whole, points.x.data(), points.y.data(), points.z.data(), n, a.data());
  const auto compare = [&](const Vector<double> &v, int batch) {
    log.count_case();
    for (int i = 0; i < n; i++) {
      if (!same(a[i], v[i])) {
        log.fail([&] {
          fprintf(stderr, "%s: %a in a graph of %d nodes and %d parts, not %a, batches of %d, at %a %a %a, ", what, v[i],
                  int(graph.nodes.size()), int(graph.parts.size()), a[i], batch, points.x[i], points.y[i], points.z[i]);
          print_box(graph.box);
        });
        break;
      }
    }
  };
  evaluator.values(graph, points.x.data(), points.y.data(), points.z.data(), n, b.data());
  compare(b, Evaluator::kBatch);
  for (const int batch : {1, 7}) {
    for (int i = 0; small_batches && i < n; i += batch) {
      evaluator.values(graph, points.x.data() + i, points.y.data() + i, points.z.data() + i, std::min(batch, n - i),
                       c.data() + i);
    }
    if (small_batches) {
      compare(c, batch);
    }
  }
}

void test_random_graphs(int64_t rounds, uint64_t seed)
{
  FailureLog bits("bits of random graphs"), log("intervals of random graphs");
  Random r(seed);
  int64_t nodes_before = 0, nodes_after = 0;
  for (int64_t i = 0; i < rounds; i++) {
    const Formula f = random_formula(r, 12 + int(r.below(30)));
    Model model;
    const auto error = model.build(f);
    if (!bits.check(!error, [&] { fprintf(stderr, "graph %d: %s", int(i), error.message); })) {
      continue;
    }
    Vector<double> special;
    for (const double v : f.numbers) {
      special.append(v);
    }
    Evaluator evaluator(model);
    Graph graphs[4];
    for (int j = 0; j < 5; j++) {
      /* boxes in boxes, each with the graph of the one around it */
      Box box = random_box(r, special);
      const Graph *graph = &model.graph();
      for (Graph &child : graphs) {
        Points points;
        add_points(r, box, special, 16, points);
        check_intervals(log, evaluator, *graph, box, points, "random");
        evaluator.shorten(child);
        test_assert(child.slot_count <= model.graph().slot_count);
        check_same_bits(bits, evaluator, model.graph(), child, points, "random", j == 0);
        nodes_before += int64_t(f.nodes.size());
        nodes_after += int64_t(child.nodes.size());
        graph = &child;
        box = random_part(r, box);
      }
    }
  }
  printf("random graphs: %.0f %% of the nodes are left\n", 100.0 * double(nodes_after) / double(nodes_before));
  test_assert(nodes_after < nodes_before * 6 / 10);
  bits.finish();
  test_assert(log.finish());
}

/** The corners of a block, and the points beside them where the differences for slopes are taken. */
void add_block(const SampleGrid &grid, const int32_t (&first)[3], int32_t cells, Random &r, int count, Points &points)
{
  for (int i = 0; i < count; i++) {
    double p[3];
    for (int j = 0; j < 3; j++) {
      p[j] = grid.origin[j] + (first[j] + int32_t(r.below(uint64_t(cells) + 1))) * grid.cell;
    }
    points.add(p[0], p[1], p[2]);
    const int axis = int(r.below(3));
    p[axis] += (r.coin() ? kStep : -kStep) * grid.cell;
    points.add(p[0], p[1], p[2]);
    points.add(grid.origin[0] + (first[0] + cells * r.unit()) * grid.cell,
               grid.origin[1] + (first[1] + cells * r.unit()) * grid.cell,
               grid.origin[2] + (first[2] + cells * r.unit()) * grid.cell);
  }
}

/** From random cubes of 32 cells down to blocks of 4 that aren't skipped. */
void test_model_bits(const Loaded &m, Random &r)
{
  FailureLog log("bits of models");
  const SampleGrid grid = sample_grid(m.file, 1);
  Evaluator evaluator(m.model);
  Graph graphs[4];
  const double margin = kMargin * grid.cell;
  int blocks = 0;
  double share = 0;
  for (int tries = 0; tries < 3000 && blocks < int(cases(40)); tries++) {
    int32_t first[3];
    for (int j = 0; j < 3; j++) {
      first[j] = 32 * int32_t(r.below(uint64_t((grid.cells[j] + 31) / 32)));
    }
    const Graph *graph = &m.model.graph();
    int level = 0;
    for (int32_t cells = 32; cells >= 4; cells /= 2, level++) {
      if (cells < 32) {
        for (int j = 0; j < 3; j++) {
          first[j] += r.coin() ? cells : 0;
        }
      }
      if (!evaluator.bound(*graph, cube_box(grid.origin, grid.cell, first, cells, margin)).has_zero()) {
        break;
      }
      evaluator.shorten(graphs[level]);
      graph = &graphs[level];
      Points points;
      add_block(grid, first, cells, r, blocks < 2 ? 200 : 25, points); /* 200: more points than one batch holds */
      check_same_bits(log, evaluator, m.model.graph(), *graph, points, m.file.name.c_str(), cells == 4);
      if (cells == 4) {
        blocks++;
        share += double(graph->nodes.size() + graph->parts.size()) /
                 double(m.model.graph().nodes.size() + m.model.graph().parts.size());
      }
    }
  }
  printf("%s: %d blocks, %.0f %% of the nodes and parts are left\n", m.file.name.c_str(), blocks, 100 * share / blocks);
  test_assert(blocks >= std::min(int(cases(40)), 20));
  test_assert(share / blocks < 0.5);
  test_assert(log.finish());
}

/** The box lies between two parts of a sweep or an outline, on its diagonal. The part that is farther from the middle by
 * up to twice the box's radius is still the nearest one at a corner. */
void test_parts_on_both_sides()
{
  FailureLog log("parts on both sides");
  Random r(8);
  int farther_wins = 0;
  for (int i = 0; i < int(cases(400)); i++) {
    const bool sweep = r.coin();
    const double h[3] = {r.between(0.05, 0.3), r.between(0.05, 0.3), r.between(0.05, 0.3)};
    const double radius = std::sqrt(h[0] * h[0] + h[1] * h[1] + (sweep ? h[2] * h[2] : 0));
    const double u[3] = {h[0] / radius, h[1] / radius, sweep ? h[2] / radius : 0};
    const double w[2] = {-u[1], u[0]};
    const double a = r.between(1, 1.5), b = a + radius * r.between(0, 2.2);
    Vector<double> numbers;
    if (sweep) {
      const double ra = r.between(0, 0.3), rb = r.between(0, 0.3);
      const auto add = [&](double along, double across, double size) {
        numbers.append(along * u[0] + across * w[0]);
        numbers.append(along * u[1] + across * w[1]);
        numbers.append(along * u[2]);
        numbers.append(size);
      };
      add(-a - ra, 0, ra);
      add(-10, 0, 0.1);
      add(-10, 10, 0.1);
      add(10, 10, 0.1);
      add(10, 0, 0.1);
      add(b + rb, 0, rb);
    }
    else {
      const double outline[][2] = {{-a, 4}, {-a, -4}, {b, -4}, {b, 4}, {b + 3, 4}, {b + 3, -6}, {-a - 3, -6}, {-a - 3, 4}};
      numbers.append(2);
      for (const auto &v : outline) {
        numbers.append(v[0] * u[0] + v[1] * w[0]);
        numbers.append(v[0] * u[1] + v[1] * w[1]);
      }
    }
    Formula f;
    const int32_t x = f.add(Op::x), y = f.add(Op::y), z = f.add(Op::z);
    f.add(sweep ? Op::sweep : Op::extrude, x, y, z, {numbers.data(), numbers.size()});
    Model model;
    test_assert(!model.build(f));
    const double middle = sweep ? 0 : 1;
    const Box box{{-h[0], -h[1], middle - h[2]}, {h[0], h[1], middle + h[2]}};
    Points points;
    for (int corner = 0; corner < 8; corner++) {
      points.add(corner & 1 ? h[0] : -h[0], corner & 2 ? h[1] : -h[1], corner & 4 ? box.hi[2] : box.lo[2]);
    }
    Evaluator evaluator(model);
    evaluator.bound(model.graph(), box);
    Graph child;
    evaluator.shorten(child);
    test_assert(child.parts.size() < model.graph().parts.size());
    check_same_bits(log, evaluator, model.graph(), child, points, "parts on both sides", false);
    double v;
    evaluator.values(model.graph(), &points.x[7], &points.y[7], &points.z[7], 1, &v);
    farther_wins += b - a > radius && std::fabs(v - (b - radius)) < 1e-9;
  }
  test_assert(farther_wins > int(cases(400)) / 4);
  test_assert(log.finish());
}

/** An extrude whose y is exp() of a distance. A distance's interval comes from the middle of the box, so that of a flat
 * part of the box reaches beyond that of the whole box, and the middle of y's interval is then where the shorter outline
 * has lost edges. */
void test_interval_beyond_parent()
{
  FailureLog log("interval beyond the parent's");
  const double numbers[] = {100, -50, -50, 50, -50, 50, 5.7, 50, 50, -50, 50, -50, 5.7};
  Formula f;
  const int32_t x = f.add(Op::x), y = f.add(Op::y), z = f.add(Op::z);
  const int32_t away = f.constant(1000 * std::sqrt(0.5));
  const double r = 1000;
  /* close to (y + z) / sqrt(2) */
  const int32_t d = f.add(Op::sphere, x, f.add(Op::add, y, away), f.add(Op::add, z, away), {&r, 1});
  f.add(Op::extrude, f.constant(0), f.add(Op::exp, d), f.constant(50), numbers);
  Model model;
  test_assert(!model.build(f));
  Evaluator evaluator(model);
  evaluator.bound(model.graph(), {{-1, -1, -1}, {1, 1, 1}});
  Graph child;
  evaluator.shorten(child);
  test_assert(child.parts.size() < model.graph().parts.size());
  const Box part{{-1, 0.999, 0.999}, {1, 1, 1}};
  Points points;
  points.add(0, 1, 1);
  points.add(-1, 0.999, 1);
  check_intervals(log, evaluator, child, part, points, "part of the box");
  test_assert(log.finish());
}

/** An outline with a vertex 5e-5 cells above a block. The points for slopes at the top of the block are above it, where
 * other edges decide what is inside. */
void test_corner_in_margin()
{
  FailureLog log("vertex in the margin");
  const double numbers[] = {20, -1, -9, 10, -9, 10, 4 + 5e-5, 10, 9, -1, 9};
  Formula f;
  const int32_t x = f.add(Op::x), y = f.add(Op::y), z = f.add(Op::z);
  f.add(Op::extrude, x, y, z, numbers);
  Model model;
  test_assert(!model.build(f));
  Evaluator evaluator(model);
  const int32_t first[3] = {0, 0, 8};
  const Box box = cube_box({0, 0, 0}, 1, first, 4, kMargin);
  test_assert(evaluator.bound(model.graph(), box).has_zero());
  Graph child;
  evaluator.shorten(child);
  Points points;
  for (int i = 0; i <= 4; i++) {
    points.add(i, 4, 10);
    points.add(i, 4 + kStep, 10);
    points.add(i, 4 - kStep, 10);
  }
  check_same_bits(log, evaluator, model.graph(), child, points, "vertex in the margin", true);
  double v;
  evaluator.values(child, &points.x[0], &points.y[1], &points.z[0], 1, &v);
  test_assert(std::fabs(v + 1) < 1e-12); /* 1 inside of the edge at x = -1 */
  test_assert(log.finish());
}

/* ---- floor, log and pow ---- */

/** @p op of x. @p exponent is only for pow. */
struct OfX {
  Model model;
  Evaluator evaluator;

  explicit OfX(Op op, double exponent = 0) : evaluator(built(model, op, exponent)) {}

  double value(double x)
  {
    const double other = 0;
    double v;
    evaluator.values(model.graph(), &x, &other, &other, 1, &v);
    return v;
  }
  Interval interval(double lo, double hi)
  {
    return evaluator.bound(model.graph(), {{lo, 0, 0}, {hi, 0, 0}});
  }

private:
  static const Model &built(Model &model, Op op, double exponent)
  {
    Formula f;
    const int32_t x = f.add(Op::x);
    op == Op::pow ? f.pow(x, exponent) : f.add(op, x);
    test_assert(!model.build(f));
    return model;
  }
};

constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kLargest = std::numeric_limits<double>::max(), kSmallest = 5e-324;

void test_floor()
{
  OfX floor(Op::floor);
  const double known[][2] = {{0.0, 0.0},                 {-0.0, -0.0},
                             {0.3, 0},                   {-0.3, -1},
                             {2, 2},                     {-2, -2},
                             {kSmallest, 0},             {-kSmallest, -1},
                             {0x1p52 - 0.5, 0x1p52 - 1}, {-0x1p52 + 0.5, -0x1p52},
                             {kLargest, kLargest},       {-kLargest, -kLargest},
                             {kInfinity, kInfinity},     {-kInfinity, -kInfinity},
                             {NAN, NAN}};
  for (const auto &[x, expected] : known) {
    test_assert(same(floor.value(x), expected));
  }
  const auto is = [&](double lo, double hi, double floor_lo, double floor_hi) {
    const Interval v = floor.interval(lo, hi);
    return v.lo == floor_lo && v.hi == floor_hi;
  };
  test_assert(is(0.2, 0.8, 0, 0) && is(-0.5, 2.7, -1, 2) && is(-0.0, 1, 0, 1) && is(-3, -2.5, -3, -3));
  test_assert(!floor.interval(0, kInfinity).bounded());
}

void test_log()
{
  OfX log(Op::log);
  test_assert(same(log.value(1), 0.0) && log.value(0) == -kInfinity && log.value(-0.0) == -kInfinity);
  test_assert(std::isnan(log.value(-kSmallest)) && std::isnan(log.value(-1)) && std::isnan(log.value(NAN)));
  test_assert(log.value(kInfinity) == kInfinity);
  test_assert(std::fabs(log.value(2) - 0.6931471805599453) < 1e-15);
  test_assert(std::fabs(log.value(kSmallest) + 744.4400719213812) < 1e-12);
  test_assert(std::fabs(log.value(kLargest) - 709.782712893384) < 1e-12);

  for (const double lo : {0.0, -0.0, -kSmallest, -1.0}) {
    const Interval v = log.interval(lo, 1);
    test_assert(v.lo == -kInfinity && v.hi == kInfinity);
  }
  test_assert(log.interval(kSmallest, kLargest).bounded());
  const Interval v = log.interval(0.5, 2);
  test_assert(v.lo < -0.6931471805599453 && v.lo > -0.69314718056 && v.hi > 0.6931471805599453 && v.hi < 0.69314718056);
  test_assert(log.interval(1.001, 2).lo > 0 && log.interval(0.5, 0.999).hi < 0);
}

void test_pow()
{
  for (const double exponent : {kSmallest, 0.01, 0.5, 1.0, 2.0, 2.5, 1e3, kLargest}) {
    OfX pow(Op::pow, exponent);
    test_assert(same(pow.value(0), 0.0) && same(pow.value(-0.0), 0.0) && pow.value(1) == 1);
    test_assert(std::isnan(pow.value(-kSmallest)) && std::isnan(pow.value(-2)) && std::isnan(pow.value(NAN)));
    test_assert(pow.value(kInfinity) == kInfinity);
    /* 0 is as good as any other place, but nothing is known below it */
    const Interval v = pow.interval(0, 1);
    test_assert(v.lo == 0 && v.hi >= 1 && v.hi < 1 + 1e-11);
    test_assert(pow.interval(-0.0, 1).bounded() && pow.interval(0, 0).hi < 1e-299);
    test_assert(!pow.interval(-kSmallest, 1).bounded() && !pow.interval(-2, -1).bounded());
  }
  OfX square(Op::pow, 2), root(Op::pow, 0.5);
  test_assert(square.value(1e-200) == 0 && square.value(1e200) == kInfinity);
  test_assert(square.interval(1e-200, 1e-190).bounded() && !square.interval(1, 1e200).bounded());
  FailureLog log("pow");
  Random r(17);
  for (int i = 0; i < int(cases(4000)); i++) {
    const double a = r.magnitude(-140, 150); /* the square is far above the least error */
    for (OfX *pow : {&square, &root}) {
      const double exact = pow == &square ? a * a : std::sqrt(a);
      const Interval v = pow->interval(a, a);
      log.count_case();
      log.check(std::fabs(pow->value(a) - exact) <= 6e-13 * exact, [&] { fprintf(stderr, "value at %a", a); });
      log.check(v.lo < exact && v.hi > exact && v.hi - v.lo < 1e-11 * exact,
                [&] { fprintf(stderr, "interval at %a", a); });
    }
  }
  test_assert(log.finish());
}

/** Zeros, infinities and the like give the same bits alone and between others. */
void test_special_values()
{
  FailureLog log("special values");
  Points points;
  for (int i = 0; i < 3; i++) {
    for (const double x : {0.0, kSmallest, 0.3, 1.0, 2.5, 0x1p52 - 0.5, kLargest, kInfinity, double(NAN)}) {
      points.add(x, 0, 0);
      points.add(-x, 0, 0);
    }
  }
  for (const Op op : {Op::floor, Op::log, Op::pow}) {
    OfX f(op, 2.5);
    check_same_bits(log, f.evaluator, f.model.graph(), f.model.graph(), points, "special values", true);
  }
  test_assert(log.finish());
}

/** Blocks that touch the planes through the middle of a superellipsoid. */
void test_superellipsoid()
{
  Formula f;
  const auto term = [&](Op axis, double size) {
    return f.pow(f.add(Op::abs, f.add(Op::div, f.add(axis), f.constant(size))), 2.5);
  };
  const int32_t x = term(Op::x, 1), y = term(Op::y, 2), z = term(Op::z, 3);
  f.add(Op::sub, f.add(Op::add, f.add(Op::add, x, y), z), f.constant(1));
  Model model;
  test_assert(!model.build(f));
  Evaluator evaluator(model);
  test_assert(evaluator.bound(model.graph(), {{0, 0, 0}, {0.5, 0.5, 0.5}}).hi < 0);
  test_assert(evaluator.bound(model.graph(), {{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}}).hi < 0);
  test_assert(evaluator.bound(model.graph(), {{0, 0, 3.1}, {0.5, 0.5, 3.5}}).lo > 0);
  test_assert(evaluator.bound(model.graph(), {{0, 0, 2.9}, {0.5, 0.5, 3.1}}).has_zero());
}

/* ---- check 5 ---- */

/** Divides cubes of 32 cells as the Python version does, all with the whole graph and without a margin. */
void test_cube_counts(const Loaded &m)
{
  const SampleGrid grid = sample_grid(m.file, 1);
  Evaluator evaluator(m.model);
  Vector<int32_t> cubes, next; /* three numbers for each */
  for (int32_t i = 0; i < grid.cells[0]; i += 32) {
    for (int32_t j = 0; j < grid.cells[1]; j += 32) {
      for (int32_t k = 0; k < grid.cells[2]; k += 32) {
        cubes.append(i);
        cubes.append(j);
        cubes.append(k);
      }
    }
  }
  /* The sanitizers' builds are far slower and leave out the last level, which has most of the cubes. */
  const int32_t last = litestl::test::scale_div() > 1 ? 8 : 4;
  printf("%s:", m.file.name.c_str());
  for (const CubeLevel &expected : m.file.levels) {
    const int32_t cells = expected.cells;
    if (cells < last) {
      break;
    }
    int64_t kept = 0;
    next.clear();
    for (int i = 0; i < int(cubes.size()); i += 3) {
      const int32_t first[3] = {cubes[i], cubes[i + 1], cubes[i + 2]};
      if (!evaluator.bound(m.model.graph(), cube_box(grid.origin, grid.cell, first, cells, 0)).has_zero()) {
        continue;
      }
      kept++;
      for (int part = 0; part < 8; part++) {
        const int32_t half = cells / 2;
        const int32_t p[3] = {first[0] + (part & 4 ? half : 0), first[1] + (part & 2 ? half : 0),
                              first[2] + (part & 1 ? half : 0)};
        if (p[0] < grid.cells[0] && p[1] < grid.cells[1] && p[2] < grid.cells[2]) {
          next.append(p[0]);
          next.append(p[1]);
          next.append(p[2]);
        }
      }
    }
    const int64_t count = int64_t(cubes.size()) / 3;
    printf(" %d:%lld:%lld", cells, (long long)count, (long long)kept);
    if (count != expected.cubes || kept != expected.kept) {
      printf(" (Python: %lld:%lld)", (long long)expected.cubes, (long long)expected.kept);
    }
    test_assert(count == expected.cubes);
    test_assert(kept == expected.kept);
    std::swap(cubes, next);
  }
  printf("\n");
}

/* ---- the check of the input ---- */

void test_input_check()
{
  const auto refused = [](auto make) {
    Formula f;
    const int32_t x = f.add(Op::x), y = f.add(Op::y), z = f.add(Op::z);
    make(f, x, y, z);
    Model model;
    return bool(model.build(f)) && model.graph().nodes.size() == 0;
  };
  const auto shape = [&](Op op, const Vector<double> &v) {
    return refused([&](Formula &f, int32_t x, int32_t y, int32_t z) { f.add(op, x, y, z, {v.data(), v.size()}); });
  };
  test_assert(!refused([](Formula &f, int32_t x, int32_t y, int32_t) { f.add(Op::add, x, y); }));
  test_assert(bool(check(Formula())));
  test_assert(refused([](Formula &f, int32_t x, int32_t, int32_t) { f.add(Op::add, x); }));
  test_assert(refused([](Formula &f, int32_t x, int32_t y, int32_t) { f.add(Op::abs, x, y); }));
  test_assert(refused([](Formula &f, int32_t x, int32_t, int32_t) { f.add(Op::add, x, 3); }));
  test_assert(refused([](Formula &f, int32_t, int32_t, int32_t) { f.root = 3; }));
  test_assert(refused([](Formula &f, int32_t, int32_t, int32_t) { f.constant(NAN); }));
  test_assert(refused([](Formula &f, int32_t x, int32_t, int32_t) { f.add(Op(200), x); }));
  /* conditions */
  test_assert(refused([](Formula &f, int32_t x, int32_t y, int32_t z) { f.add(Op::where, x, y, z); }));
  test_assert(refused([](Formula &f, int32_t x, int32_t y, int32_t) { f.add(Op::both, f.add(Op::less, x, y), x); }));
  test_assert(!refused([](Formula &f, int32_t x, int32_t y, int32_t z) { f.add(Op::where, f.add(Op::less, x, y), y, z); }));
  /* mod */
  test_assert(refused([](Formula &f, int32_t x, int32_t y, int32_t) { f.add(Op::mod, x, y); }));
  test_assert(refused([](Formula &f, int32_t x, int32_t, int32_t) { f.add(Op::mod, x, f.constant(0)); }));
  test_assert(!refused([](Formula &f, int32_t x, int32_t, int32_t) { f.add(Op::mod, x, f.constant(2)); }));
  /* functions with and without a number */
  const auto pow = [&](litestl::util::span<const double> v) {
    return refused([&](Formula &f, int32_t x, int32_t, int32_t) { f.add(Op::pow, x, -1, -1, v); });
  };
  for (const double exponent : {0.0, -0.0, -1.0, -kInfinity, kInfinity, double(NAN)}) {
    test_assert(pow({&exponent, 1}));
  }
  for (const double exponent : {kSmallest, 1.0, 2.5, kLargest}) {
    test_assert(!pow({&exponent, 1}));
  }
  const double two[2] = {2, 2};
  test_assert(pow({}) && pow(two));
  test_assert(refused([](Formula &f, int32_t, int32_t, int32_t) { f.pow(-1, 2); }));
  for (const Op op : {Op::floor, Op::log}) {
    test_assert(!refused([&](Formula &f, int32_t x, int32_t, int32_t) { f.add(op, x); }));
    test_assert(refused([&](Formula &f, int32_t x, int32_t, int32_t) { f.add(op, x, -1, -1, {two, 1}); }));
    test_assert(refused([&](Formula &f, int32_t x, int32_t y, int32_t) { f.add(op, x, y); }));
  }
  /* marks */
  for (const double part : {-1.0, 0.5, 2147483648.0, double(NAN)}) {
    test_assert(refused([&](Formula &f, int32_t x, int32_t, int32_t) { f.add(Op::mark, x, -1, -1, {&part, 1}); }));
  }
  test_assert(refused([](Formula &f, int32_t x, int32_t, int32_t) { f.add(Op::mark, x); }));
  test_assert(!refused([](Formula &f, int32_t x, int32_t, int32_t) { f.mark(x, 2147483647); }));
  /* shapes */
  test_assert(shape(Op::sphere, {}) && shape(Op::sphere, {1, 2}) && shape(Op::sphere, {INFINITY}));
  test_assert(shape(Op::ellipsoid, {1, 0, 1}) && !shape(Op::ellipsoid, {1, 1, 1}));
  test_assert(shape(Op::sweep, {0, 0, 0, 1}) && !shape(Op::sweep, {0, 0, 0, 1, 0, 0, 0, 1}));
  test_assert(!shape(Op::extrude, {1, 0, 0, 1, 0, 0, 1}));
  test_assert(shape(Op::extrude, {1, 0, 0, 1, 0, 1, 0, 0, 1}));
  test_assert(shape(Op::extrude, {1, 0, 0, 1, 0, 0, 1, 0, 0})); /* the first vertex again at the end */
  Op op;
  for (const char *name : {"asin", "acos", "ceil", "sign", "Log", ""}) {
    test_assert(!op_from_name(name, op));
  }
  for (int i = 0; i < ubertopo::implicit::kOpCount; i++) {
    test_assert(op_from_name(op_name(Op(i)), op) && op == Op(i));
  }
}

/** The three in the text of a graph. */
void test_text()
{
  const std::string text = "x\npow 0 2.5\nlog 1\nfloor 2\n";
  detail::Words words(text);
  Formula f;
  for (int i = 0; i < 4; i++) {
    test_assert(detail::read_node(words, f));
  }
  test_assert(words.word().empty());
  test_assert(f.nodes[1].op == Op::pow && f.nodes[2].op == Op::log && f.nodes[3].op == Op::floor);
  Model model;
  test_assert(!model.build(f) && model.graph().nodes[1].value == 2.5);
  Evaluator evaluator(model);
  const double x = 3;
  double v;
  evaluator.values(model.graph(), &x, &x, &x, 1, &v);
  test_assert(v == 2); /* 2.5 log(3) = 2.75 */
}

/* ---- rough times ---- */

double seconds()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void print_speed(const Loaded &m)
{
  Random r(3);
  Points points;
  for (int i = 0; i < 512; i++) {
    points.add(r.between(m.file.lo[0], m.file.hi[0]), r.between(m.file.lo[1], m.file.hi[1]),
               r.between(m.file.lo[2], m.file.hi[2]));
  }
  Evaluator evaluator(m.model);
  double v[512], sample[2], sink = 0;
  int at = 0;
  for (const int batch : {512, 125}) {
    double least = 1e9;
    for (int i = 0; i < 60; i++) {
      const double start = seconds();
      evaluator.values(m.model.graph(), points.x.data(), points.y.data(), points.z.data(), batch, v);
      least = std::min(least, seconds() - start);
      sink += v[0];
    }
    sample[at++] = least / batch * 1e9;
  }
  const SampleGrid grid = sample_grid(m.file, 1);
  double bound = 1e9, both = 1e9;
  Graph child;
  for (int i = 0; i < 20; i++) {
    double a = seconds();
    for (int j = 0; j < 100; j++) {
      const int32_t first[3] = {32 * (j % 4), 32 * (j / 4 % 4), 32 * (j / 16)};
      sink += evaluator.bound(m.model.graph(), cube_box(grid.origin, grid.cell, first, 32, 0)).lo > 0;
    }
    bound = std::min(bound, seconds() - a);
    a = seconds();
    for (int j = 0; j < 100; j++) {
      const int32_t first[3] = {32 * (j % 4), 32 * (j / 4 % 4), 32 * (j / 16)};
      evaluator.bound(m.model.graph(), cube_box(grid.origin, grid.cell, first, 32, 0));
      evaluator.shorten(child);
    }
    both = std::min(both, seconds() - a);
  }
  printf("%s: whole graph %.0f ns for each point (%.0f in batches of 125), bound %.1f us, with shorten %.1f us%s\n",
         m.file.name.c_str(), sample[0], sample[1], bound * 1e4, both * 1e4, sink == 0.5 ? " " : "");
}

} // namespace

int main(int argc, char **argv)
{
  const bool speed = argc > 1 && std::string_view(argv[1]) == "--speed";
  double start = seconds();
  const auto done = [&](const char *what) {
    printf("%s: %.2f s\n", what, seconds() - start);
    start = seconds();
  };
  test_input_check();
  test_text();
  test_not_a_number();
  test_single_operations();
  test_floor();
  test_log();
  test_pow();
  test_special_values();
  test_superellipsoid();
  done("operations");
  test_random_graphs(cases(250), 21);
  test_parts_on_both_sides();
  test_interval_beyond_parent();
  test_corner_in_margin();
  done("random graphs");

  Random r(5);
  for (const char *name : kModelNames) {
    Loaded m;
    const bool read = read_model(UT_IMPLICIT_DATA_DIR, name, m.file);
    test_assert(read);
    const auto error = m.model.build(m.file.formula);
    test_assert(!error);
    if (!read || error) {
      continue;
    }
    test_reference_values(m);
    test_model_intervals(m, r);
    test_model_bits(m, r);
    test_cube_counts(m);
    if (speed) {
      print_speed(m);
    }
  }
  done("models");
  return test_end();
}
