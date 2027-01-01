#include "ubertopo/implicit/mesh/contour.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <utility>

#include "ubertopo/implicit/eval/owner.h"
#include "ubertopo/implicit/mesh/cycles.h"

namespace ubertopo::implicit {

static constexpr double kSlopeStep = 1e-4;     /* in cells */
static constexpr double kTiny = 1e-13;         /* in cells. It stands for 0, so that 0 counts as outside */
static constexpr double kRootTolerance = 2e-7; /* of the smaller of the two values at the ends */
static constexpr double kRootLength = 1e-9;    /* of the edge */
static constexpr double kTouch = 1e-6;         /* in cells. A surface this close to the space's border isn't cut off */
static constexpr double kCutoff = 0.05;
static constexpr double kMargin = 0.02; /* vertices stay this far inside their cell */
/* Stands for a value that isn't a number, with MeshInput::missing_is_outside. No formula gives it by chance, and a
 * search between it and a value inside ends right beside the place without a number. */
static constexpr double kMissing = std::numeric_limits<double>::max();

/* ---- steps 1 and 2 ---- */

namespace {

constexpr int kSide = kBlockCells + 1;
constexpr int kMostEdges = 3 * kCellsInBlock;

/** Points and their values. */
template <int most> struct Points {
  int count = 0;
  double x[most], y[most], z[most], value[most];

  void add(const double (&p)[3])
  {
    x[count] = p[0];
    y[count] = p[1];
    z[count++] = p[2];
  }
};

/** A grid edge with a change of sign. */
struct CrossedEdge {
  int axis;
  double end[2][3];
  double t; /* the last place that was tried */
  bool cut_off; /* the space and not the model decides there */
  bool beside_missing;
};

/** The edges of one block. */
struct CrossedEdges {
  int count = 0;
  CrossedEdge edge[kMostEdges];
  double value[kMostEdges][2]; /* at both ends */

  /** On edge @p i, @p shift beside its crossing point along @p axis. */
  void point(int i, int axis, double shift, double (&p)[3]) const
  {
    const CrossedEdge &e = edge[i];
    for (int a = 0; a < 3; a++) {
      p[a] = e.end[0][a];
    }
    p[e.axis] += e.t * (e.end[1][e.axis] - p[e.axis]);
    p[axis] += shift;
  }
};

/** What a cube has given. The cubes are taken from a counter, so their results have to be put in order afterwards. */
struct CubeResult {
  int64_t cube;
  int thread;
  int32_t first_block = 0, block_count = 0; /* in the thread's blocks */
  int32_t sampled = 0;                      /* blocks, also those without surface */
  bool bad_corner = false, bad_root = false; /* a value isn't a number. The first in the cube */
  double at[3] = {};
};

/** What the threads share. */
struct SearchState {
  explicit SearchState(const MeshInput &input, int64_t most_crossings) : input(input), most_crossings(most_crossings)
  {
  }

  const MeshInput &input;
  const int64_t most_crossings;
  std::atomic<int64_t> next_cube = 0, sampled = 0, crossings = 0;
  std::atomic<bool> stop = false; /* no more cubes. Those that were taken are finished, so none is left out before */
};

/** The results of one thread. */
struct Found {
  util::Vector<CubeResult> cubes;
  util::Vector<Block> blocks; /* their first crossing is counted in this thread's */
  util::Vector<Crossing> crossings;
  bool cut_off_at_box = false;
};

/** Finds the crossing points of the blocks. Each thread has one. */
class CrossingFinder {
public:
  CrossingFinder(SearchState &state, int thread, Found &found)
      : state_(state), grid_(state.input.grid), divider_(state.input.model, state.input.space, state.input.grid),
        thread_(thread), found_(found)
  {
  }

  void run()
  {
    const int64_t count = grid_.cubes();
    while (!state_.stop) {
      const int64_t cube = state_.next_cube++;
      if (cube >= count) {
        break;
      }
      result_ = {cube, thread_, int32_t(found_.blocks.size())};
      divider_.cube(cube, [&](const int32_t(&first)[3], const Graph &graph, bool needs_space) {
        return sample(first, graph, needs_space);
      });
      if (result_.sampled) {
        result_.block_count = int32_t(found_.blocks.size()) - result_.first_block;
        found_.cubes.append(result_);
        if (result_.bad_corner || (state_.sampled += result_.sampled) > state_.input.most_blocks) {
          state_.stop = true;
        }
      }
    }
  }

private:
  bool sample(const int32_t (&first)[3], const Graph &graph, bool needs_space);
  bool search(const Graph &graph, bool needs_space);
  void add_normals(const Graph &graph, bool needs_space);
  void check_box(const Graph &graph);
  /** As ClosedModel::values(). */
  template <int most> int values(const Graph &graph, bool needs_space, Points<most> &p)
  {
    const int bad = divider_.closed.values(graph, needs_space, p.x, p.y, p.z, p.count, p.value);
    if (bad < 0 || !state_.input.missing_is_outside) {
      return bad;
    }
    for (int i = bad; i < p.count; i++) {
      p.value[i] = p.value[i] != p.value[i] ? kMissing : p.value[i];
    }
    return -1;
  }
  void set_place(double x, double y, double z)
  {
    result_.at[0] = x;
    result_.at[1] = y;
    result_.at[2] = z;
  }

  SearchState &state_;
  const Grid &grid_;
  Divider divider_;
  const int thread_;
  Found &found_;
  CubeResult result_;
  CrossedEdges edges_;
  Points<kSide * kSide * kSide> corners_;
  Points<6 * kMostEdges> points_;
};

/** One block. False if a corner has no value, which ends the search. */
bool CrossingFinder::sample(const int32_t (&first)[3], const Graph &graph, bool needs_space)
{
  result_.sampled++;
  double at[3][kSide];
  for (int axis = 0; axis < 3; axis++) {
    for (int i = 0; i < kSide; i++) {
      at[axis][i] = grid_.coordinate(axis, first[axis] + i);
    }
  }
  corners_.count = 0;
  for (int i = 0; i < kSide; i++) {
    for (int j = 0; j < kSide; j++) {
      for (int k = 0; k < kSide; k++) {
        corners_.add({at[0][i], at[1][j], at[2][k]});
      }
    }
  }
  double *value = corners_.value;
  const int bad = values(graph, needs_space, corners_);
  if (bad >= 0) {
    result_.bad_corner = true;
    set_place(corners_.x[bad], corners_.y[bad], corners_.z[bad]);
    return false;
  }

  constexpr int step[3] = {kSide * kSide, kSide, 1};
  Block block;
  std::copy(first, first + 3, block.first);
  bool changes = false;
  for (int i = 0; i < kBlockCells; i++) {
    for (int j = 0; j < kBlockCells; j++) {
      for (int k = 0; k < kBlockCells; k++) {
        const double *v = value + i * step[0] + j * step[1] + k;
        int signs = 0;
        for (int c = 0; c < 8; c++) {
          signs |= int(v[(c & 1) * step[0] + (c >> 1 & 1) * step[1] + (c >> 2)] < 0) << c;
        }
        block.signs[Block::cell(i, j, k)] = uint8_t(signs);
        changes |= signs != 0 && signs != 255;
      }
    }
  }
  if (!changes) {
    return true;
  }

  edges_.count = 0;
  for (int axis = 0; axis < 3; axis++) {
    block.crossed[axis] = 0;
    for (int cell = 0; cell < kCellsInBlock; cell++) {
      const int signs = block.signs[cell];
      if ((signs & 1) == (signs >> (1 << axis) & 1)) {
        continue;
      }
      block.crossed[axis] |= uint64_t(1) << cell;
      const int c[3] = {cell / 16, cell / 4 % 4, cell % 4};
      const int corner = c[0] * step[0] + c[1] * step[1] + c[2];
      CrossedEdge &edge = edges_.edge[edges_.count];
      edge.axis = axis;
      edge.cut_off = edge.beside_missing = false;
      for (int a = 0; a < 3; a++) {
        edge.end[0][a] = at[a][c[a]];
        edge.end[1][a] = at[a][c[a] + (a == axis)];
      }
      for (int end = 0; end < 2; end++) {
        const double v = value[corner + end * step[axis]];
        edges_.value[edges_.count][end] = v == 0 ? kTiny * grid_.cell : v;
      }
      edges_.count++;
    }
  }
  if ((state_.crossings += edges_.count) > state_.most_crossings) {
    return true; /* there will be no mesh, so only their number is needed */
  }
  block.first_crossing = int32_t(found_.crossings.size());
  found_.blocks.append(block);
  if (!search(graph, needs_space)) {
    return true;
  }
  if (needs_space) {
    check_box(graph);
  }
  add_normals(graph, needs_space);
  return true;
}

/** How close to 0 a value has to be, or -1 if an end is infinite or too large.
 *
 * The smaller end counts. A part of the larger one could be more than the whole value at the other end, and then a point
 * right beside that end would do. */
double root_tolerance(double a, double b)
{
  a = std::fabs(a);
  b = std::fabs(b);
  return a + b < std::numeric_limits<double>::infinity() ? kRootTolerance * std::min(a, b) : -1;
}

/** Finds all crossing points of the block. False if a value isn't a number.
 *
 * Regula falsi and bisection take turns, so the interval gets shorter by half at least every second time. */
bool CrossingFinder::search(const Graph &graph, bool needs_space)
{
  double lo[kMostEdges], hi[kMostEdges], value_lo[kMostEdges], value_hi[kMostEdges], tolerance[kMostEdges];
  int active[kMostEdges], active_count = edges_.count;
  for (int i = 0; i < edges_.count; i++) {
    lo[i] = 0;
    hi[i] = 1;
    value_lo[i] = edges_.value[i][0];
    value_hi[i] = edges_.value[i][1];
    tolerance[i] = root_tolerance(value_lo[i], value_hi[i]);
    edges_.edge[i].t = tolerance[i] < 0 ? 0.5 : value_lo[i] / (value_lo[i] - value_hi[i]);
    active[i] = i;
  }
  for (bool halve = true; active_count; halve = !halve) {
    points_.count = 0;
    for (int k = 0; k < active_count; k++) {
      double p[3];
      edges_.point(active[k], 0, 0, p);
      points_.add(p);
    }
    const int bad = values(graph, needs_space, points_);
    if (bad >= 0) {
      if (!result_.bad_root) {
        result_.bad_root = true;
        set_place(points_.x[bad], points_.y[bad], points_.z[bad]);
      }
      return false;
    }
    int kept = 0;
    for (int k = 0; k < active_count; k++) {
      const int i = active[k];
      const double value = points_.value[k];
      double &t = edges_.edge[i].t;
      if (std::fabs(value) <= tolerance[i]) {
        continue;
      }
      const bool lower = (value < 0) == (value_lo[i] < 0);
      (lower ? lo : hi)[i] = t;
      (lower ? value_lo : value_hi)[i] = value;
      if (hi[i] - lo[i] <= kRootLength) {
        edges_.edge[i].beside_missing = value_lo[i] == kMissing || value_hi[i] == kMissing;
        continue;
      }
      if (tolerance[i] < 0) {
        tolerance[i] = root_tolerance(value_lo[i], value_hi[i]);
      }
      t = halve || tolerance[i] < 0 ? (lo[i] + hi[i]) / 2 :
                                      lo[i] + (hi[i] - lo[i]) * value_lo[i] / (value_lo[i] - value_hi[i]);
      active[kept++] = i;
    }
    active_count = kept;
  }
  return true;
}

/** Whether the space and not the model decides at a crossing point. */
void CrossingFinder::check_box(const Graph &graph)
{
  const double touch = kTouch * grid_.cell;
  for (int i = 0; i < edges_.count; i++) {
    double p[3], model, distance;
    edges_.point(i, 0, 0, p);
    if (state_.input.space.distance(p[0], p[1], p[2]) > -touch) {
      divider_.closed.parts(graph, p[0], p[1], p[2], model, distance);
      /* Also true if the model has no value outside the space */
      edges_.edge[i].cut_off = !(model >= -touch);
      found_.cut_off_at_box |= edges_.edge[i].cut_off;
    }
  }
}

void CrossingFinder::add_normals(const Graph &graph, bool needs_space)
{
  const double step = kSlopeStep * grid_.cell;
  points_.count = 0;
  for (int i = 0; i < edges_.count; i++) {
    for (int axis = 0; axis < 3; axis++) {
      for (const double shift : {step, -step}) {
        double p[3];
        edges_.point(i, axis, shift, p);
        points_.add(p);
      }
    }
  }
  divider_.closed.values(graph, needs_space, points_.x, points_.y, points_.z, points_.count, points_.value);
  for (int i = 0; i < edges_.count; i++) {
    const double *v = points_.value + 6 * i;
    double g[3] = {v[0] - v[1], v[2] - v[3], v[4] - v[5]};
    const double sum = std::fabs(g[0]) + std::fabs(g[1]) + std::fabs(g[2]);
    if (sum > 0 && sum < std::numeric_limits<double>::infinity()) {
      /* First by the sum, so that the squares are neither 0 nor infinite. */
      const double a = g[0] / sum, b = g[1] / sum, c = g[2] / sum;
      const double length = std::sqrt(a * a + b * b + c * c);
      g[0] = a / length;
      g[1] = b / length;
      g[2] = c / length;
    }
    else {
      g[0] = g[1] = g[2] = 0;
    }
    found_.crossings.append({edges_.edge[i].t, {g[0], g[1], g[2]}, edges_.edge[i].cut_off,
                             edges_.edge[i].beside_missing});
  }
}

} // namespace

/** Joins what the threads found, in the order of the cubes. */
static void gather(const util::Vector<CubeResult> &cubes, const util::Vector<Found> &found, Crossings &crossings)
{
  size_t blocks = 0, count = 0;
  for (const Found &f : found) {
    blocks += f.blocks.size();
    count += f.crossings.size();
    crossings.cut_off_at_box |= f.cut_off_at_box;
  }
  crossings.blocks.reserve_exact(blocks);
  crossings.all.reserve_exact(count);
  for (const CubeResult &r : cubes) {
    const Found &f = found[r.thread];
    for (int32_t i = 0; i < r.block_count; i++) {
      Block block = f.blocks[r.first_block + i];
      const int32_t first = block.first_crossing;
      block.first_crossing = int32_t(crossings.all.size());
      for (int32_t j = 0; j < block.crossing_count(); j++) {
        crossings.all.append(f.crossings[first + j]);
      }
      crossings.blocks.append(block);
    }
  }
}

bool find_crossings(const MeshInput &input, int64_t most_triangles, Crossings &crossings, MeshFault &fault)
{
  SearchState state(input, most_triangles / 2);
  util::Vector<Found> found;
  found.resize(size_t(input.threads));
  on_threads(input.threads, [&](int thread) { CrossingFinder(state, thread, found[thread]).run(); });

  util::Vector<CubeResult> cubes;
  for (const Found &f : found) {
    for (const CubeResult &r : f.cubes) {
      cubes.append(r);
    }
  }
  cubes.sort([](const CubeResult &a, const CubeResult &b) { return a.cube < b.cube ? -1 : 1; });

  /* The first fault in the order of the cubes, whatever else the threads have found. */
  int64_t sampled = 0;
  for (const CubeResult &r : cubes) {
    sampled += r.sampled;
    if (r.bad_corner || sampled > input.most_blocks) {
      fault.kind = r.bad_corner ? MeshFault::Kind::not_a_number : MeshFault::Kind::too_many_blocks;
      for (int i = 0; i < 3; i++) {
        fault.at[i] = r.at[i];
      }
      break;
    }
  }
  if (!fault && state.crossings > state.most_crossings) {
    fault.kind = MeshFault::Kind::too_many_triangles;
    /* The number grows with the square of the cells' number on an edge. 2 % more, because that is only roughly so. */
    fault.cell = 1.02 * input.grid.cell * std::sqrt(double(state.crossings) / double(state.most_crossings));
  }
  if (!fault && state.crossings == 0) {
    fault.kind = MeshFault::Kind::nothing_there;
  }
  for (const CubeResult &r : cubes) {
    if (!fault && r.bad_root) {
      fault.kind = MeshFault::Kind::not_a_number;
      for (int i = 0; i < 3; i++) {
        fault.at[i] = r.at[i];
      }
    }
  }
  if (!fault) {
    gather(cubes, found, crossings);
  }
  if (!fault || fault.kind == MeshFault::Kind::nothing_there) {
    for (const CubeResult &r : cubes) {
      crossings.kept_cubes.append(r.cube);
    }
  }
  return !fault;
}

/** Hands out the numbers of all blocks to threads. */
class BlockCounter {
public:
  explicit BlockCounter(const Crossings &crossings) : count_(int32_t(crossings.blocks.size())) {}

  /** Calls work(number) for the blocks that this thread gets. */
  template <typename Work> void run(Work work)
  {
    for (int32_t first = next_.fetch_add(kAtOnce); first < count_; first = next_.fetch_add(kAtOnce)) {
      for (int32_t i = first; i < std::min(first + kAtOnce, count_); i++) {
        work(i);
      }
    }
  }

private:
  static constexpr int32_t kAtOnce = 64;
  const int32_t count_;
  std::atomic<int32_t> next_ = 0;
};

/* ---- step 3 ---- */

void solve_planes(const double (&m)[3][3], const double (&r)[3], double (&y)[3])
{
  /* Jacobi: turns two axes at a time until all numbers beside the diagonal are 0. The columns of `axis` are the
   * eigenvectors. */
  double a[3][3], axis[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      a[i][j] = m[i][j];
    }
  }
  const double size = a[0][0] + a[1][1] + a[2][2]; /* the turns don't change it */
  for (int round = 0; round < 20; round++) {
    if (std::fabs(a[0][1]) + std::fabs(a[0][2]) + std::fabs(a[1][2]) <= 1e-17 * size) {
      break;
    }
    for (const auto &[p, q] : {std::pair{0, 1}, std::pair{0, 2}, std::pair{1, 2}}) {
      if (a[p][q] == 0) {
        continue;
      }
      const double theta = (a[q][q] - a[p][p]) / (2 * a[p][q]);
      const double t = (theta < 0 ? -1 : 1) / (std::fabs(theta) + std::sqrt(theta * theta + 1));
      const double c = 1 / std::sqrt(t * t + 1), s = t * c;
      const double off = a[p][q];
      const int o = 3 - p - q;
      a[p][p] -= t * off;
      a[q][q] += t * off;
      a[p][q] = a[q][p] = 0;
      const double ap = a[o][p], aq = a[o][q];
      a[o][p] = a[p][o] = c * ap - s * aq;
      a[o][q] = a[q][o] = s * ap + c * aq;
      for (auto &row : axis) {
        const double u = row[p], v = row[q];
        row[p] = c * u - s * v;
        row[q] = s * u + c * v;
      }
    }
  }
  const double least = kCutoff * larger(larger(a[0][0], a[1][1]), a[2][2]);
  y[0] = y[1] = y[2] = 0;
  for (int i = 0; i < 3; i++) {
    if (a[i][i] > least) {
      const double along = (axis[0][i] * r[0] + axis[1][i] * r[1] + axis[2][i] * r[2]) / a[i][i];
      for (int j = 0; j < 3; j++) {
        y[j] += axis[j][i] * along;
      }
    }
  }
}

namespace {

/** The crossing points of one cycle, in the coordinates of its cell. */
struct CyclePoints {
  int count = 0;
  double point[12][3];
  const double *normal[12];

  /** The point nearest to the planes through the points, counted from their mean. @p inside: the same, kept in the cell.
   *
   * At a sharp edge the point can lie outside the cell, if the edge only cuts a corner of the cell's surface. There it
   * is still the right one. Further away than a cell it says nothing, because the planes are nearly parallel. */
  void place(double (&vertex)[3], double (&inside)[3]) const
  {
    double mean[3] = {}, m[3][3] = {}, r[3] = {}, y[3];
    for (int i = 0; i < count; i++) {
      for (int a = 0; a < 3; a++) {
        mean[a] += point[i][a];
      }
    }
    for (double &a : mean) {
      a /= count;
    }
    for (int i = 0; i < count; i++) {
      const double *n = normal[i];
      const double d =
          (point[i][0] - mean[0]) * n[0] + (point[i][1] - mean[1]) * n[1] + (point[i][2] - mean[2]) * n[2];
      for (int a = 0; a < 3; a++) {
        r[a] += n[a] * d;
        for (int b = 0; b < 3; b++) {
          m[a][b] += n[a] * n[b];
        }
      }
    }
    solve_planes(m, r, y);
    for (int a = 0; a < 3; a++) {
      vertex[a] = smaller(larger(mean[a] + y[a], -1.0), 2.0);
      inside[a] = smaller(larger(vertex[a], kMargin), 1 - kMargin);
    }
  }
};

} // namespace

void place_vertices(const MeshInput &input, const Crossings &crossings, const BlockMap &map, ContourMesh &mesh,
                    ContourMesh &safe)
{
  const auto place_block = [&](int32_t number) {
    const Block &block = crossings.blocks[number];
    Surroundings around(map, block.first);
    for (int c = 0; c < kCellsInBlock; c++) {
      const CellCycles &cycles = cell_cycles(block.signs[c], block.joined[c]);
      const int cell[3] = {c / 16, c / 4 % 4, c % 4};
      CyclePoints points[kMostCycles];
      for (int side = 0; side < 12; side++) {
        if (cycles.cycle[side] < 0) {
          continue;
        }
        const auto [axis, corner] = kCellSides[side];
        const int low[3] = {corner & 1, corner >> 1 & 1, corner >> 2};
        const CellPlace owner = around.cell(cell[0] + low[0], cell[1] + low[1], cell[2] + low[2]);
        const Crossing &crossing = crossings.all[crossings.blocks[owner.block].crossing(axis, owner.cell)];
        CyclePoints &p = points[cycles.cycle[side]];
        for (int a = 0; a < 3; a++) {
          p.point[p.count][a] = low[a] + (a == axis ? crossing.t : 0);
        }
        p.normal[p.count++] = crossing.normal;
      }
      const int32_t first = block.first_vertex + block.vertex[c];
      const int32_t x = block.first[0] + cell[0], y = block.first[1] + cell[1], z = block.first[2] + cell[2];
      for (int i = 0; i < cycles.count; i++) {
        double at[3], inside[3];
        points[i].place(at, inside);
        mesh.vertices[first + i] = {{x + at[0], y + at[1], z + at[2]}};
        safe.vertices[first + i] = {{x + inside[0], y + inside[1], z + inside[2]}};
        mesh.vertex_keys[first + i] = cell_key(x, y, z) << 2 | uint64_t(i);
      }
    }
  };
  BlockCounter counter(crossings);
  on_threads(input.threads, [&](int) { counter.run(place_block); });
}

/* ---- step 4 ---- */

namespace {

/** Quads whose diagonal isn't chosen yet. Each thread has one for each of the two meshes. */
class QuadSplitter {
public:
  /** @p other: the other mesh, for quads that are the same in both. @p keys: of the vertices, which are the same too. */
  QuadSplitter(const MeshInput &input, const util::Vector<uint64_t> &keys, ContourMesh &mesh, ContourMesh &other)
      : input_(input), closed_(input.model, input.space), keys_(keys), mesh_(mesh), other_(other)
  {
  }

  /** @p corner: the vertices, counterclockwise seen from outside. The triangles get the number @p first and the next.
   * @p in_both: the other mesh gets them too. */
  void add(const int32_t (&corner)[4], int32_t first, bool in_both)
  {
    Quad &q = quads_[count_];
    for (int i = 0; i < 4; i++) {
      q.corner[i] = uint32_t(corner[i]);
    }
    q.first = first;
    q.in_both = in_both;
    const bool fold_ac = folds(q, 0), fold_bd = folds(q, 1);
    if (fold_ac != fold_bd) {
      split(q, fold_ac);
      return;
    }
    add_middle(q, 0);
    add_middle(q, 1);
    if (++count_ == kMost) {
      flush();
    }
  }

  /** Splits the quads that both diagonals suit. */
  void flush()
  {
    /* A middle whose value isn't a number is never closer. */
    closed_.values(input_.model.graph(), true, middles_.x, middles_.y, middles_.z, middles_.count, middles_.value);
    for (int i = 0; i < count_; i++) {
      split(quads_[i], bd_is_better(quads_[i], std::fabs(middles_.value[2 * i]), std::fabs(middles_.value[2 * i + 1])));
    }
    count_ = middles_.count = 0;
  }

private:
  static constexpr int kMost = Evaluator::kBatch / 2;
  static constexpr double kEquallyClose = 0.01; /* in cells */

  struct Quad {
    uint32_t corner[4];
    int32_t first;
    bool in_both;
  };

  const double *point(const Quad &q, int i) const
  {
    return mesh_.vertices[int(q.corner[i % 4])].at;
  }

  /** Whether the triangles on both sides of the diagonal from corner @p i face away from each other, or one of them has
   * no area. Without the second, only noise would say where the one without an area faces. */
  bool folds(const Quad &q, int i) const
  {
    double n[2][3];
    for (int side = 0; side < 2; side++) {
      const double *a = point(q, i), *b = point(q, i + 1 + side), *c = point(q, i + 2 + side);
      const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
      n[side][0] = u[1] * v[2] - u[2] * v[1];
      n[side][1] = u[2] * v[0] - u[0] * v[2];
      n[side][2] = u[0] * v[1] - u[1] * v[0];
    }
    return n[0][0] * n[1][0] + n[0][1] * n[1][1] + n[0][2] * n[1][2] < 1e-9;
  }

  /** @p ac, @p bd: the distances of the diagonals' middles from the surface. The closer one is better. On flat faces
   * both are equally close. Then a diagonal is worse if it makes a much flatter triangle, because the rounding can turn
   * that one over. Such triangles are common along sharp edges, where three corners lie almost on a line. */
  bool bd_is_better(const Quad &q, double ac, double bd) const
  {
    const double difference = std::fabs(ac - bd) / input_.grid.cell;
    if (difference < kEquallyClose) {
      const double height_ac = least_height(q, 0), height_bd = least_height(q, 1);
      if (smaller(height_ac, height_bd) < larger(height_ac, height_bd) / 2) {
        return height_ac < height_bd;
      }
    }
    return difference < 1e-6 ? shorter_bd(q) : bd < ac;
  }

  /** The smaller height of the two triangles along the diagonal from corner @p i, each above its longest side. */
  double least_height(const Quad &q, int i) const
  {
    double least = std::numeric_limits<double>::infinity();
    for (int side = 0; side < 2; side++) {
      const double *corner[3] = {point(q, i), point(q, i + 1 + side), point(q, i + 2 + side)};
      double e[3][3], longest2 = 0;
      for (int k = 0; k < 3; k++) {
        double sum = 0;
        for (int a = 0; a < 3; a++) {
          e[k][a] = corner[(k + 1) % 3][a] - corner[k][a];
          sum += e[k][a] * e[k][a];
        }
        longest2 = larger(longest2, sum);
      }
      const double x = e[0][1] * e[1][2] - e[0][2] * e[1][1], y = e[0][2] * e[1][0] - e[0][0] * e[1][2],
                   z = e[0][0] * e[1][1] - e[0][1] * e[1][0];
      least = smaller(least, longest2 > 0 ? std::sqrt((x * x + y * y + z * z) / longest2) : 0);
    }
    return least;
  }

  double length(const Quad &q, int i) const
  {
    const double *a = point(q, i), *b = point(q, i + 2);
    const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
  }

  /** The order of keys decides if both are equally long, so the choice doesn't depend on the rest of the mesh. */
  bool shorter_bd(const Quad &q) const
  {
    const double ac = length(q, 0), bd = length(q, 1);
    if (std::fabs(ac - bd) >= 1e-6) {
      return bd < ac;
    }
    const auto key = [&](int i) { return keys_[int(q.corner[i])]; };
    return std::min(key(1), key(3)) < std::min(key(0), key(2));
  }

  void add_middle(const Quad &q, int i)
  {
    const double *a = point(q, i), *b = point(q, i + 2);
    const Grid &grid = input_.grid;
    middles_.add({grid.origin[0] + (a[0] + b[0]) / 2 * grid.cell, grid.origin[1] + (a[1] + b[1]) / 2 * grid.cell,
                  grid.origin[2] + (a[2] + b[2]) / 2 * grid.cell});
  }

  void split(const Quad &q, bool along_bd)
  {
    constexpr int kCorners[2][6] = {{0, 1, 2, 0, 2, 3}, {1, 2, 3, 1, 3, 0}};
    for (int i = 0; i < 6; i++) {
      mesh_.corners[3 * q.first + i] = q.corner[kCorners[along_bd][i]];
    }
    if (q.in_both) {
      std::copy_n(&mesh_.corners[3 * q.first], 6, &other_.corners[3 * q.first]);
    }
  }

  const MeshInput &input_;
  ClosedModel closed_;
  const util::Vector<uint64_t> &keys_;
  ContourMesh &mesh_, &other_;
  int count_ = 0;
  Quad quads_[kMost];
  Points<2 * kMost> middles_;
};

} // namespace

void make_triangles(const MeshInput &input, const Crossings &crossings, const BlockMap &map, ContourMesh &mesh,
                    ContourMesh &safe)
{
  const auto same_place = [&](int32_t v) {
    return std::equal(mesh.vertices[v].at, mesh.vertices[v].at + 3, safe.vertices[v].at);
  };
  const auto block_quads = [&](QuadSplitter &splitter, QuadSplitter &safe_splitter, int32_t number) {
    const Block &block = crossings.blocks[number];
    Surroundings around(map, block.first);
    int32_t crossing = block.first_crossing;
    for (int axis = 0; axis < 3; axis++) {
      for (uint64_t rest = block.crossed[axis]; rest; rest &= rest - 1, crossing++) {
        const int c = std::countr_zero(rest);
        const int cell[3] = {c / 16, c / 4 % 4, c % 4};
        /* The cells around the edge, counterclockwise seen against its axis */
        int32_t corner[4];
        for (int i = 0; i < 4; i++) {
          const int u = i == 1 || i == 2 ? 0 : 1, v = i < 2 ? 1 : 0; /* the edge's place in the cell */
          int at[3] = {cell[0], cell[1], cell[2]};
          at[(axis + 1) % 3] -= u;
          at[(axis + 2) % 3] -= v;
          const CellPlace p = around.cell(at[0], at[1], at[2]);
          const Block &its = crossings.blocks[p.block];
          const CellCycles &cycles = cell_cycles(its.signs[p.cell], its.joined[p.cell]);
          const bool turn = !(block.signs[c] & 1); /* the lower end is outside */
          corner[turn ? 3 - i : i] = its.first_vertex + its.vertex[p.cell] + cycles.cycle[cell_side(axis, u, v)];
        }
        const bool same = std::all_of(corner, corner + 4, same_place);
        splitter.add(corner, 2 * crossing, same);
        if (!same) {
          safe_splitter.add(corner, 2 * crossing, false);
        }
        const uint64_t key =
            cell_key(block.first[0] + cell[0], block.first[1] + cell[1], block.first[2] + cell[2]) << 3 |
            uint64_t(axis) << 1;
        mesh.face_keys[2 * crossing] = key;
        mesh.face_keys[2 * crossing + 1] = key | 1;
      }
    }
  };
  BlockCounter counter(crossings);
  on_threads(input.threads, [&](int) {
    QuadSplitter splitter(input, mesh.vertex_keys, mesh, safe), safe_splitter(input, mesh.vertex_keys, safe, mesh);
    counter.run([&](int32_t number) { block_quads(splitter, safe_splitter, number); });
    splitter.flush();
    safe_splitter.flush();
  });
}

/* ---- step 8 ---- */

bool find_triangle_owners(const MeshInput &input, const Crossings &crossings, util::Vector<int32_t> &owner,
                          double (&at)[3])
{
  const util::Vector<GraphNode> &nodes = input.model.graph().nodes;
  if (std::none_of(nodes.begin(), nodes.end(), [](const GraphNode &node) { return node.op == Op::mark; })) {
    std::fill_n(owner.data(), owner.size(), -1);
    return true;
  }
  const int count = int(crossings.all.size());
  util::Vector<double> place[3];
  util::Vector<uint8_t> cut_off;
  for (util::Vector<double> &p : place) {
    p.resize<false>(size_t(count));
  }
  cut_off.resize<false>(size_t(count));
  int crossing = 0;
  for (const Block &block : crossings.blocks) {
    for (int axis = 0; axis < 3; axis++) {
      for (uint64_t rest = block.crossed[axis]; rest; rest &= rest - 1, crossing++) {
        const int c = std::countr_zero(rest);
        const int32_t cell[3] = {block.first[0] + c / 16, block.first[1] + c / 4 % 4, block.first[2] + c % 4};
        for (int a = 0; a < 3; a++) {
          place[a][crossing] = input.grid.coordinate(a, cell[a]);
        }
        double &along = place[axis][crossing];
        along += crossings.all[crossing].t * (input.grid.coordinate(axis, cell[axis] + 1) - along);
        cut_off[crossing] = crossings.all[crossing].cut_off;
      }
    }
  }
  util::Vector<int32_t> part;
  part.resize<false>(size_t(count));
  util::Vector<int> guess; /* the first of each thread, or -1 */
  guess.resize(size_t(input.threads));
  on_threads(input.threads, [&](int thread) {
    const int first = int(int64_t(count) * thread / input.threads);
    const int end = int(int64_t(count) * (thread + 1) / input.threads);
    const int found = find_owners(input.model, place[0].data() + first, place[1].data() + first,
                                  place[2].data() + first, end - first, part.data() + first, cut_off.data() + first);
    guess[thread] = found < 0 ? -1 : first + found;
  });
  for (int i = 0; i < count; i++) {
    owner[2 * i] = owner[2 * i + 1] = part[i];
  }
  for (const int found : guess) {
    if (found >= 0) {
      for (int a = 0; a < 3; a++) {
        at[a] = place[a][found];
      }
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::implicit
