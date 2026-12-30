/* ut_bench_implicit: how long all evaluations take that a mesher needs for the 12 models of implicit surfaces
 * (docs/plans/2026-12-30-implicit-evaluator.md, "What is timed", and checks 6 and 7). Not in ctest.
 *
 *   ut_bench_implicit [options]
 *     --models q1C,q3D   default: all
 *     --divide 2         cells of the experiment's size divided by this (1)
 *     --block 8          cells along a block's edge, 4 or 8 (4)
 *     --threads 1        (4)
 *     --repeats 3        runs for each model (5). They are repeated up to twice if median and best differ by over 20 %
 *     --full-grid        also: time for the corners of the full grid with the whole graph, estimated from some blocks
 *     --compare-threads  only: 1 thread and --threads give the same counts and checksum (check 7)
 *     --check-skipped    only: samples every skipped cube with half the cell's step and the whole graph (check 6)
 *     --data <folder>    of the models' text files
 *
 * The mesher itself doesn't exist yet. Its evaluations are those of the experiment's prototype (mesher2.py):
 * - the corners of the blocks that are left after dividing,
 * - for each cell near the surface 13 values: 6 differences around a corner, and one point in each of 3 edges, 3 faces
 *   and the cell,
 * - for each cell whose corners have different signs 65 values at points in it, for the search for zeros on edges.
 * Placing vertices, making triangles, joining and rounding them aren't timed.
 *
 * The four parts are thread time: they are summed over the threads, and include waiting for a processor. */

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "support/implicit_model.h"
#include "ubertopo/implicit/eval/evaluator.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <ctime>
#endif

using namespace implicit_test;
using ubertopo::implicit::cube_box;
using ubertopo::implicit::Evaluator;
using ubertopo::implicit::Graph;
using ubertopo::implicit::Interval;
using ubertopo::implicit::Model;

namespace {

constexpr int kTaskCells = 32;
constexpr int kLevels = 4;          /* cubes of 32, 16, 8 and 4 cells */
constexpr int kMostBlock = 8;       /* cells along a block's edge */
constexpr double kMargin = 2e-4;    /* around each cube, in cells */
constexpr double kStep = 1e-4;      /* of the differences for slopes, in cells */
constexpr double kNear = 1.5;       /* the prototype's `slack` */
constexpr int kDifferences = 6;     /* values for each cell near the surface */
constexpr int kFreeVertices = 7;    /* the same */
constexpr int kRootValues = 65;     /* for each cell with different signs */
constexpr double kMostSpread = 1.2; /* median / best above which the runs are repeated */

/* ---- clocks ---- */

double seconds()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/** Processor time of all threads of this process. Windows counts it in steps of up to 16 ms. */
double processor_seconds()
{
#ifdef _WIN32
  FILETIME created, ended, kernel, user;
  GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
  const auto number = [](FILETIME t) { return double(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime) * 1e-7; };
  return number(kernel) + number(user);
#else
  return double(std::clock()) / CLOCKS_PER_SEC;
#endif
}

/** Processor time that all programs used since the machine started, or 0 if it isn't known. */
double machine_seconds()
{
#ifdef _WIN32
  FILETIME idle, kernel, user;
  GetSystemTimes(&idle, &kernel, &user);
  const auto number = [](FILETIME t) { return double(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime) * 1e-7; };
  return number(kernel) + number(user) - number(idle); /* kernel time includes idle time */
#else
  return 0;
#endif
}

/* ---- checksum ---- */

uint64_t mixed(uint64_t a)
{
  a = (a ^ a >> 30) * 0xbf58476d1ce4e5b9u;
  a = (a ^ a >> 27) * 0x94d049bb133111ebu;
  return a ^ a >> 31;
}

/** Of numbers in a fixed order. Those of blocks are added up, so the order of the blocks doesn't matter. */
struct Checksum {
  uint64_t state = 0;

  void add(uint64_t bits)
  {
    state = (std::rotl(state, 23) ^ bits) * 0x9e3779b97f4a7c15u;
  }
  void add(const double *v, int count)
  {
    for (int i = 0; i < count; i++) {
      add(std::bit_cast<uint64_t>(v[i]));
    }
  }
};

Checksum checksum_of_cube(const int32_t (&first)[3], int level)
{
  return {mixed(uint64_t(first[0]) << 42 | uint64_t(first[1]) << 22 | uint64_t(first[2]) << 2 | uint64_t(level))};
}

/* ---- dividing ---- */

struct Counts {
  int64_t cubes[kLevels] = {}; /* bounded, for each size from 32 */
  int64_t kept[kLevels] = {};
  int64_t corners = 0;
  int64_t near_cells = 0; /* those that the prototype would mesh */
  int64_t sign_cells = 0; /* those with different signs at their corners */
  int64_t slope_values = 0;
  int64_t root_values = 0;

  bool operator==(const Counts &) const = default;
  void add(const Counts &c)
  {
    for (int i = 0; i < kLevels; i++) {
      cubes[i] += c.cubes[i];
      kept[i] += c.kept[i];
    }
    corners += c.corners;
    near_cells += c.near_cells;
    sign_cells += c.sign_cells;
    slope_values += c.slope_values;
    root_values += c.root_values;
  }
  int64_t all_cubes() const
  {
    return cubes[0] + cubes[1] + cubes[2] + cubes[3];
  }
  int64_t values() const
  {
    return corners + slope_values + root_values;
  }
};

struct Work {
  const Model &model;
  SampleGrid grid;
  int block; /* cells */

  int tasks(int axis) const
  {
    return (grid.cells[axis] + kTaskCells - 1) / kTaskCells;
  }
  int tasks() const
  {
    return tasks(0) * tasks(1) * tasks(2);
  }
  double coordinate(int axis, double i) const
  {
    return grid.origin[axis] + i * grid.cell;
  }
};

/** Divides cubes of 32 cells down to blocks. One for each thread. */
class Divider {
public:
  explicit Divider(const Work &work) : work(work), evaluator(work.model) {}

  /** Calls skip(first cell, cells, interval) for each cube without surface, and block(first cell, graph) for each block
   * that is left. */
  template <typename Skip, typename Block> void task(int index, Skip &&skip, Block &&block)
  {
    const int b = work.tasks(1), c = work.tasks(2);
    const int32_t first[3] = {index / (b * c) * kTaskCells, index / c % b * kTaskCells, index % c * kTaskCells};
    cube(work.model.graph(), 0, first, skip, block);
  }

  const Work &work;
  Evaluator evaluator;
  Counts counts;
  uint64_t checksum = 0;

private:
  template <typename Skip, typename Block>
  void cube(const Graph &graph, int level, const int32_t (&first)[3], Skip &skip, Block &block)
  {
    const int32_t cells = kTaskCells >> level;
    const SampleGrid &grid = work.grid;
    const auto box = cube_box(grid.origin, grid.cell, first, cells, kMargin * grid.cell);
    const Interval interval = evaluator.bound(graph, box);
    Checksum sum = checksum_of_cube(first, level);
    sum.add(&interval.lo, 1);
    sum.add(&interval.hi, 1);
    checksum += mixed(sum.state);
    counts.cubes[level]++;
    if (!interval.has_zero()) {
      skip(first, cells, interval);
      return;
    }
    counts.kept[level]++;
    Graph &shorter = graphs_[level];
    evaluator.shorten(shorter);
    if (cells == work.block) {
      block(first, shorter);
      return;
    }
    const int32_t half = cells / 2;
    for (int part = 0; part < 8; part++) {
      const int32_t p[3] = {first[0] + (part & 4 ? half : 0), first[1] + (part & 2 ? half : 0),
                            first[2] + (part & 1 ? half : 0)};
      if (p[0] < grid.cells[0] && p[1] < grid.cells[1] && p[2] < grid.cells[2]) {
        cube(shorter, level + 1, p, skip, block);
      }
    }
  }

  Graph graphs_[kLevels];
};

/** Runs f(thread) on @p count threads. */
template <typename F> void on_threads(int count, F f)
{
  std::vector<std::thread> threads;
  for (int i = 0; i < count; i++) {
    threads.emplace_back(f, i);
  }
  for (std::thread &t : threads) {
    t.join();
  }
}

/* ---- the evaluations of a mesher ---- */

enum Part { kDividing, kCorners, kSlopes, kRoots, kParts };
constexpr const char *kPartNames[kParts] = {"bounds and shortening", "corners", "slopes and free vertices",
                                            "root search"};

/** Points collected from the cells of a block, evaluated 512 at a time. */
class PointBatch {
public:
  PointBatch(Evaluator &evaluator, const Graph &graph, Checksum &sum)
      : evaluator_(evaluator), graph_(graph), sum_(sum)
  {
  }

  void add(double x, double y, double z)
  {
    x_[count_] = x;
    y_[count_] = y;
    z_[count_] = z;
    if (++count_ == Evaluator::kBatch) {
      flush();
    }
  }
  void flush()
  {
    evaluator_.values(graph_, x_, y_, z_, count_, v_);
    sum_.add(v_, count_);
    done_ += count_;
    count_ = 0;
  }
  int64_t done() const
  {
    return done_;
  }

private:
  Evaluator &evaluator_;
  const Graph &graph_;
  Checksum &sum_;
  int count_ = 0;
  int64_t done_ = 0;
  double x_[Evaluator::kBatch], y_[Evaluator::kBatch], z_[Evaluator::kBatch], v_[Evaluator::kBatch];
};

/** Points spread evenly in a cell, in parts of its size: multiples of three irrational numbers, without whole turns. */
struct RootPoints {
  double at[kRootValues][3];

  RootPoints()
  {
    for (int i = 0; i < kRootValues; i++) {
      const double step[3] = {0.8191725133961645, 0.6710436067037893, 0.5497004779019703};
      for (int j = 0; j < 3; j++) {
        const double a = (i + 1) * step[j];
        at[i][j] = a - std::floor(a);
      }
    }
  }
};
const RootPoints kRootPoints;

/** The cells of a block that need more values. */
struct Cells {
  int meshed_count = 0, crossed_count = 0;
  int16_t meshed[kMostBlock * kMostBlock * kMostBlock][3], crossed[kMostBlock * kMostBlock * kMostBlock][3];
};

/** @p v: the values at the block's corners. Cells beyond the grid are left out. */
void choose_cells(const double *v, const int32_t (&first)[3], int block, const SampleGrid &grid, Cells &cells)
{
  const int n = block + 1;
  int most[3];
  for (int i = 0; i < 3; i++) {
    most[i] = std::min(block, grid.cells[i] - first[i]);
  }
  for (int i = 0; i < most[0]; i++) {
    for (int j = 0; j < most[1]; j++) {
      for (int k = 0; k < most[2]; k++) {
        const double *a = v + (i * n + j) * n + k;
        double lo = a[0], hi = a[0], nearest = std::fabs(a[0]);
        for (const int o : {1, n, n + 1, n * n, n * n + 1, n * n + n, n * n + n + 1}) {
          lo = std::min(lo, a[o]);
          hi = std::max(hi, a[o]);
          nearest = std::min(nearest, std::fabs(a[o]));
        }
        const bool sign = lo < 0 && hi >= 0;
        const int16_t cell[3] = {int16_t(i), int16_t(j), int16_t(k)};
        if (sign) {
          std::copy(cell, cell + 3, cells.crossed[cells.crossed_count++]);
        }
        if (sign || nearest <= kNear * (hi - lo)) {
          std::copy(cell, cell + 3, cells.meshed[cells.meshed_count++]);
        }
      }
    }
  }
}

/** All evaluations in a block. @p part gets the time of each part. */
void sample_block(Divider &divider, const int32_t (&first)[3], const Graph &graph, double (&part)[kParts])
{
  const double begin = seconds();
  const Work &work = divider.work;
  const int block = work.block, n = block + 1, corner_count = n * n * n;
  const double h = work.grid.cell;
  Counts &counts = divider.counts;
  Checksum sum = checksum_of_cube(first, kLevels - 1);

  double at[3][kMostBlock + 1];
  for (int axis = 0; axis < 3; axis++) {
    for (int i = 0; i < n; i++) {
      at[axis][i] = work.coordinate(axis, first[axis] + i);
    }
  }
  constexpr int most = (kMostBlock + 1) * (kMostBlock + 1) * (kMostBlock + 1);
  double x[most], y[most], z[most], v[most];
  int count = 0;
  for (int i = 0; i < n; i++) {
    for (int j = 0; j < n; j++) {
      for (int k = 0; k < n; k++) {
        x[count] = at[0][i];
        y[count] = at[1][j];
        z[count++] = at[2][k];
      }
    }
  }
  divider.evaluator.values(graph, x, y, z, corner_count, v);
  sum.add(v, corner_count);
  counts.corners += corner_count;
  const double corners_done = seconds();
  part[kCorners] += corners_done - begin;

  Cells cells;
  choose_cells(v, first, block, work.grid, cells);
  counts.near_cells += cells.meshed_count;
  counts.sign_cells += cells.crossed_count;
  PointBatch points(divider.evaluator, graph, sum);
  if (cells.meshed_count) {
    const double d = kStep * h;
    for (int c = 0; c < cells.meshed_count; c++) {
      const auto &cell = cells.meshed[c];
      const double px = at[0][cell[0]], py = at[1][cell[1]], pz = at[2][cell[2]];
      points.add(px + d, py, pz);
      points.add(px - d, py, pz);
      points.add(px, py + d, pz);
      points.add(px, py - d, pz);
      points.add(px, py, pz + d);
      points.add(px, py, pz - d);
    }
    /* A mesher places the free vertices with the slopes, so their values come later, in batches of their own. */
    points.flush();
    const double u = 0.41 * h, v = 0.57 * h, w = 0.63 * h;
    for (int c = 0; c < cells.meshed_count; c++) {
      const auto &cell = cells.meshed[c];
      const double px = at[0][cell[0]], py = at[1][cell[1]], pz = at[2][cell[2]];
      for (int free = 1; free < 8; free++) { /* the axes on which the vertex is free */
        points.add(px + (free & 1 ? u : 0), py + (free & 2 ? v : 0), pz + (free & 4 ? w : 0));
      }
    }
    points.flush();
    counts.slope_values += points.done();
  }
  const double slopes_done = seconds();
  part[kSlopes] += slopes_done - corners_done;

  if (cells.crossed_count) {
    const int64_t before = points.done();
    for (int c = 0; c < cells.crossed_count; c++) {
      const auto &cell = cells.crossed[c];
      const double px = at[0][cell[0]], py = at[1][cell[1]], pz = at[2][cell[2]];
      for (const auto &root : kRootPoints.at) {
        points.add(px + root[0] * h, py + root[1] * h, pz + root[2] * h);
      }
    }
    points.flush();
    counts.root_values += points.done() - before;
    part[kRoots] += seconds() - slopes_done;
  }
  divider.checksum += mixed(sum.state);
}

struct Run {
  double wall = 0, processor = 0;
  double others = 0; /* processors that other programs kept busy meanwhile */
  double part[kParts] = {};
  Counts counts;
  uint64_t checksum = 0;

  bool same_results(const Run &r) const
  {
    return counts == r.counts && checksum == r.checksum;
  }
};

Run time_once(const Work &work, int threads)
{
  Run run;
  std::vector<Run> of_thread;
  of_thread.resize(size_t(threads));
  std::atomic<int> next = 0;
  const int tasks = work.tasks();
  const double wall = seconds(), processor = processor_seconds(), machine = machine_seconds();
  on_threads(threads, [&](int thread) {
    const double begin = seconds();
    Divider divider(work);
    double part[kParts] = {};
    for (int i = next++; i < tasks; i = next++) {
      divider.task(
          i, [](const int32_t(&)[3], int32_t, const Interval &) {},
          [&](const int32_t(&first)[3], const Graph &graph) { sample_block(divider, first, graph, part); });
    }
    /* A bound takes a microsecond or a few, too short to be timed alone. So this is what the blocks leave. */
    part[kDividing] = seconds() - begin - part[kCorners] - part[kSlopes] - part[kRoots];
    Run &r = of_thread[size_t(thread)];
    std::copy(part, part + kParts, r.part);
    r.counts = divider.counts;
    r.checksum = divider.checksum;
  });
  run.wall = seconds() - wall;
  run.processor = processor_seconds() - processor;
  run.others = std::max(0.0, machine_seconds() - machine - run.processor) / run.wall;
  for (const Run &r : of_thread) {
    run.counts.add(r.counts);
    run.checksum += r.checksum;
    for (int i = 0; i < kParts; i++) {
      run.part[i] += r.part[i];
    }
  }
  return run;
}

/** Thread time for the corners of the full grid with the whole graph, from up to 1024 blocks of 8 x 8 x 8 corners. */
double full_grid_seconds(const Work &work, int threads)
{
  constexpr int edge = 8;
  static_assert(edge * edge * edge == Evaluator::kBatch);
  const SampleGrid &grid = work.grid;
  int64_t blocks[3], all_blocks = 1;
  double corners = 1;
  for (int i = 0; i < 3; i++) {
    blocks[i] = (grid.cells[i] + 1) / edge;
    all_blocks *= blocks[i];
    corners *= grid.cells[i] + 1;
  }
  const int count = int(std::min<int64_t>(1024, all_blocks));
  std::atomic<int> next = 0;
  std::vector<double> time(size_t(threads), 0.0);
  std::atomic<uint64_t> used = 0;
  on_threads(threads, [&](int thread) {
    Evaluator evaluator(work.model);
    double x[Evaluator::kBatch], y[Evaluator::kBatch], z[Evaluator::kBatch], v[Evaluator::kBatch];
    Checksum sum;
    const double begin = seconds();
    for (int i = next++; i < count; i = next++) {
      const double turn = (i + 0.5) * 0.6180339887498949; /* spreads the blocks evenly */
      const int64_t b = std::min(int64_t((turn - std::floor(turn)) * double(all_blocks)), all_blocks - 1);
      const int64_t first[3] = {b / (blocks[1] * blocks[2]) * edge, b / blocks[2] % blocks[1] * edge,
                                b % blocks[2] * edge};
      for (int p = 0; p < Evaluator::kBatch; p++) {
        x[p] = work.coordinate(0, double(first[0] + p / (edge * edge)));
        y[p] = work.coordinate(1, double(first[1] + p / edge % edge));
        z[p] = work.coordinate(2, double(first[2] + p % edge));
      }
      evaluator.values(work.model.graph(), x, y, z, Evaluator::kBatch, v);
      sum.add(v, Evaluator::kBatch);
    }
    time[size_t(thread)] = seconds() - begin;
    used += sum.state;
  });
  double sum = 0;
  for (const double t : time) {
    sum += t;
  }
  if (used == 1) {
    printf(" "); /* so that the values are needed */
  }
  return sum / (double(count) * Evaluator::kBatch) * corners;
}

/* ---- check 6 ---- */

/** False if a skipped cube has a value of the wrong sign or outside its interval. */
bool check_skipped(const Work &work, const char *name, int threads)
{
  struct Found {
    int64_t cubes = 0, points = 0, wrong_sign = 0, outside = 0;
  };
  std::vector<Found> of_thread;
  of_thread.resize(size_t(threads));
  std::atomic<int> next = 0;
  const int tasks = work.tasks();
  const double begin = seconds();
  on_threads(threads, [&](int thread) {
    Divider divider(work);
    Found found;
    double x[Evaluator::kBatch], y[Evaluator::kBatch], z[Evaluator::kBatch], v[Evaluator::kBatch];
    int count = 0;
    const auto skip = [&](const int32_t(&first)[3], int32_t cells, const Interval &interval) {
      const auto flush = [&] {
        divider.evaluator.values(work.model.graph(), x, y, z, count, v);
        for (int i = 0; i < count; i++) {
          const bool sign = interval.lo > 0 ? v[i] >= 0 : v[i] < 0; /* 0 counts as outside */
          const bool inside = v[i] >= interval.lo && v[i] <= interval.hi;
          if ((!sign || !inside) && found.wrong_sign + found.outside < 3) {
            printf("%s: %a at %a %a %a isn't in [%a, %a]\n", name, v[i], x[i], y[i], z[i], interval.lo, interval.hi);
          }
          found.wrong_sign += !sign;
          found.outside += !inside;
        }
        found.points += count;
        count = 0;
      };
      found.cubes++;
      for (int i = 0; i <= 2 * cells; i++) {
        for (int j = 0; j <= 2 * cells; j++) {
          for (int k = 0; k <= 2 * cells; k++) {
            x[count] = work.coordinate(0, first[0] + i * 0.5);
            y[count] = work.coordinate(1, first[1] + j * 0.5);
            z[count] = work.coordinate(2, first[2] + k * 0.5);
            if (++count == Evaluator::kBatch) {
              flush();
            }
          }
        }
      }
      flush();
    };
    for (int i = next++; i < tasks; i = next++) {
      divider.task(i, skip, [](const int32_t(&)[3], const Graph &) {});
    }
    of_thread[size_t(thread)] = found;
  });
  Found all;
  for (const Found &f : of_thread) {
    all.cubes += f.cubes;
    all.points += f.points;
    all.wrong_sign += f.wrong_sign;
    all.outside += f.outside;
  }
  printf("%s: %lld skipped cubes, %lld points, %lld with the wrong sign, %lld outside the interval, %.0f s\n", name,
         (long long)all.cubes, (long long)all.points, (long long)all.wrong_sign, (long long)all.outside,
         seconds() - begin);
  return all.wrong_sign == 0 && all.outside == 0;
}

/* ---- options and output ---- */

struct Options {
  std::vector<std::string> models{std::begin(kModelNames), std::end(kModelNames)};
  std::string data = UT_IMPLICIT_DATA_DIR;
  int divide = 1, block = 4, threads = 4, repeats = 5;
  bool full_grid = false, compare_threads = false, check_skipped = false;
};

bool read_options(int argc, char **argv, Options &options)
{
  for (int i = 1; i < argc; i++) {
    const std::string_view name = argv[i];
    const auto flag = [&](std::string_view expected, bool &to) { return name == expected && (to = true); };
    if (flag("--full-grid", options.full_grid) || flag("--compare-threads", options.compare_threads) ||
        flag("--check-skipped", options.check_skipped)) {
      continue;
    }
    if (++i == argc) {
      return false;
    }
    const char *value = argv[i];
    if (name == "--models") {
      options.models.clear();
      for (std::string_view rest = value; !rest.empty();) {
        const size_t end = std::min(rest.find(','), rest.size());
        options.models.emplace_back(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
      }
    }
    else if (name == "--data") {
      options.data = value;
    }
    else {
      int *to = name == "--divide"    ? &options.divide
                : name == "--block"   ? &options.block
                : name == "--threads" ? &options.threads
                : name == "--repeats" ? &options.repeats
                                      : nullptr;
      if (!to || (*to = atoi(value)) < 1) {
        return false;
      }
    }
  }
  return options.block == 4 || options.block == 8;
}

/** The run with the median wall time. With an even number, the slower of the two in the middle. */
const Run &median_run(std::vector<Run> &sorted)
{
  std::sort(sorted.begin(), sorted.end(), [](const Run &a, const Run &b) { return a.wall < b.wall; });
  return sorted[sorted.size() / 2];
}

void print_counts(const Counts &c)
{
  printf("  cubes: kept / bounded");
  for (int i = 0; i < kLevels && c.cubes[i]; i++) {
    printf(", %d: %lld / %lld", kTaskCells >> i, (long long)c.kept[i], (long long)c.cubes[i]);
  }
  printf("\n  values: %lld at corners, %lld for %lld cells near the surface, %lld for %lld cells with both signs\n",
         (long long)c.corners, (long long)c.slope_values, (long long)c.near_cells, (long long)c.root_values,
         (long long)c.sign_cells);
}

/** Times one model and prints it. False if runs give different results. The median is added to @p total. */
bool time_model(const Work &work, const char *name, const Options &options, double &total)
{
  Run first, median;
  bool same = true;
  double best = 0;
  for (int set = 0; set < 3; set++) {
    std::vector<Run> runs;
    printf("%s set %d, runs:", name, set + 1);
    for (int i = 0; i < options.repeats; i++) {
      runs.push_back(time_once(work, options.threads));
      printf(" %.3f", runs.back().wall);
      if (set == 0 && i == 0) {
        first = runs.back();
      }
      same &= runs.back().same_results(first);
    }
    median = median_run(runs);
    best = runs.front().wall;
    printf(" s; other programs used");
    double others = 0;
    for (const Run &r : runs) {
      others += r.others / double(runs.size());
    }
    printf(" %.1f processors\n", others);
    if (median.wall <= kMostSpread * best) {
      break;
    }
  }
  total += median.wall;
  printf("  median %.3f s, best %.3f s, processor time of the median run %.3f s, checksum %016llx%s\n", median.wall,
         best, median.processor, (unsigned long long)median.checksum, same ? "" : ", RUNS DIFFER");
  print_counts(median.counts);
  double all = 0;
  for (const double t : median.part) {
    all += t;
  }
  printf("  thread time %.3f s:", all);
  for (int i = 0; i < kParts; i++) {
    printf("%s %s %.3f s (%.0f %%)", i ? "," : "", kPartNames[i], median.part[i], 100 * median.part[i] / all);
  }
  const Counts &c = median.counts;
  printf("\n  each: bound with shortening %.2f us, corner %.0f ns, slope value %.0f ns, root value %.0f ns\n",
         median.part[kDividing] / double(c.all_cubes()) * 1e6, median.part[kCorners] / double(c.corners) * 1e9,
         median.part[kSlopes] / double(c.slope_values) * 1e9, median.part[kRoots] / double(c.root_values) * 1e9);
  if (options.full_grid) {
    const double full = full_grid_seconds(work, options.threads);
    const double corners =
        double(work.grid.cells[0] + 1) * double(work.grid.cells[1] + 1) * double(work.grid.cells[2] + 1);
    printf("  full grid with the whole graph, estimate: %.1f M corners, %.0f ns each, %.1f s thread time, %.1f s on %d "
           "threads\n",
           corners * 1e-6, full / corners * 1e9, full, full / options.threads, options.threads);
  }
  return same;
}

bool compare_threads(const Work &work, const char *name, int threads)
{
  const Run one = time_once(work, 1), many = time_once(work, threads);
  const bool same = one.same_results(many);
  printf("%s: 1 thread %.3f s, %016llx; %d threads %.3f s, %016llx; %lld values, %lld cubes: %s\n", name, one.wall,
         (unsigned long long)one.checksum, threads, many.wall, (unsigned long long)many.checksum,
         (long long)one.counts.values(), (long long)one.counts.all_cubes(), same ? "same" : "DIFFERENT");
  return same;
}

} // namespace

int main(int argc, char **argv)
{
  Options options;
  if (!read_options(argc, argv, options)) {
    fprintf(stderr, "wrong options, see the top of bench_implicit.cc\n");
    return 2;
  }
  setvbuf(stdout, nullptr, _IONBF, 0);
  printf("cells h / %d, blocks of %d cells, %d threads\n", options.divide, options.block, options.threads);
  bool ok = true;
  double total = 0;
  for (const std::string &name : options.models) {
    ModelFile file;
    Model model;
    if (!read_model(options.data.c_str(), name.c_str(), file) || model.build(file.formula)) {
      fprintf(stderr, "%s: can't be read from %s\n", name.c_str(), options.data.c_str());
      return 2;
    }
    const Work work{model, sample_grid(file, options.divide), options.block};
    if (options.check_skipped) {
      ok &= check_skipped(work, name.c_str(), options.threads);
    }
    else if (options.compare_threads) {
      ok &= compare_threads(work, name.c_str(), options.threads);
    }
    else {
      ok &= time_model(work, name.c_str(), options, total);
    }
  }
  if (!options.check_skipped && !options.compare_threads) {
    printf("sum of the medians: %.3f s\n", total);
  }
  return ok ? 0 : 1;
}
