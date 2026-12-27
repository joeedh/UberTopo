/* proc/nodes: frames, and the ops on them (docs/plans/2026-12-24-placement-record/frames.md; tests.md, P2 and "Frames").
 *
 *   test_proc_frames            the tests
 *   test_proc_frames --hashes   prints the hashes, for kHashes below */

#include "support/proc_collections.h"

#include "ubertopo/proc/run/state.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

/** Where a quarter turn puts x and z, and its quaternion w, x, y, z. */
struct QuarterTurn {
  int x[3], z[3], turn[4];
};
const QuarterTurn kTurns[] = {
    {{1, 0, 0}, {0, 0, 1}, {1, 0, 0, 0}},
    {{1, 0, 0}, {0, 0, -1}, {0, 1, 0, 0}},
    {{-1, 0, 0}, {0, 0, -1}, {0, 0, 1, 0}},
    {{-1, 0, 0}, {0, 0, 1}, {0, 0, 0, 1}},
    {{1, 0, 0}, {0, -1, 0}, {1, 1, 0, 0}},
    {{1, 0, 0}, {0, 1, 0}, {1, -1, 0, 0}},
    {{0, 0, -1}, {1, 0, 0}, {1, 0, 1, 0}},
    {{0, 0, 1}, {-1, 0, 0}, {1, 0, -1, 0}},
    {{0, 1, 0}, {0, 0, 1}, {1, 0, 0, 1}},
    {{0, -1, 0}, {0, 0, 1}, {1, 0, 0, -1}},
    {{0, 1, 0}, {0, 0, -1}, {0, 1, 1, 0}},
    {{0, -1, 0}, {0, 0, -1}, {0, 1, -1, 0}},
    {{0, 0, 1}, {1, 0, 0}, {0, 1, 0, 1}},
    {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0, -1}},
    {{-1, 0, 0}, {0, 1, 0}, {0, 0, 1, 1}},
    {{-1, 0, 0}, {0, -1, 0}, {0, 0, 1, -1}},
    {{0, 1, 0}, {1, 0, 0}, {1, 1, 1, 1}},
    {{0, 0, -1}, {0, -1, 0}, {1, 1, 1, -1}},
    {{0, 0, 1}, {0, -1, 0}, {1, 1, -1, 1}},
    {{0, -1, 0}, {-1, 0, 0}, {1, 1, -1, -1}},
    {{0, 0, -1}, {0, 1, 0}, {1, -1, 1, 1}},
    {{0, -1, 0}, {1, 0, 0}, {1, -1, 1, -1}},
    {{0, 1, 0}, {-1, 0, 0}, {1, -1, -1, 1}},
    {{0, 0, 1}, {0, 1, 0}, {1, -1, -1, -1}},
};
constexpr int kTurnCount = 24;
static_assert(std::size(kTurns) == kTurnCount);

/** The lengths that a direction can have, from the smallest double to almost the largest. */
const double kLengths[] = {5e-324, 1e-310, 3e-162, 1e-20, 1e-3, 0.3, 1, 3, 1e6, 1e155, 1e300, 1.7e308};

/** Also tells 0 from -0. */
bool same_bits(const double *a, const double *b, int count)
{
  return !memcmp(a, b, size_t(count) * sizeof(double));
}
bool same(const Frame &a, const Frame &b)
{
  return same_bits(a.at, b.at, 3) && same_bits(a.turn, b.turn, 4);
}

Frame from(const QuarterTurn &t)
{
  Frame f;
  for (int i = 0; i < 4; i++) {
    f.turn[i] = t.turn[i];
  }
  return f;
}
/** Its place in the table, or -1. */
int find_turn(const Frame &f)
{
  for (int i = 0; i < kTurnCount; i++) {
    if (same_bits(f.turn, from(kTurns[i]).turn, 4)) {
      return i;
    }
  }
  return -1;
}

Frame moved(Frame f, double x, double y, double z)
{
  f.at[0] = x;
  f.at[1] = y;
  f.at[2] = z;
  return f;
}

/** The largest difference between two lists of numbers. */
double apart(const double *a, const double *b, int count)
{
  double out = 0;
  for (int i = 0; i < count; i++) {
    out = std::fmax(out, std::fabs(a[i] - b[i]));
  }
  return out;
}

/** How far the matrix is from right angles and from the length 1. */
double skew(const Frame &f)
{
  const FrameMatrix a = matrix_of(f);
  double out = 0;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      const double dot = a.m[0][i] * a.m[0][j] + a.m[1][i] * a.m[1][j] + a.m[2][i] * a.m[2][j];
      out = std::fmax(out, std::fabs(dot - (i == j)));
    }
  }
  return out;
}

double some_number(Random &rng, double size)
{
  return (double(rng.next() >> 11) * 0x1p-52 - 1) * size;
}
void some_vector(Random &rng, double size, double out[3])
{
  for (int c = 0; c < 3; c++) {
    out[c] = some_number(rng, size);
  }
}
/** A turn in any direction, and a position of up to @p size metres on each axis. */
Frame some_frame(Random &rng, double size)
{
  Frame out;
  double at[3], x[3], z[3];
  do {
    some_vector(rng, size, at);
    some_vector(rng, 1, x);
    some_vector(rng, 1, z);
  } while (frame_from_directions(at, x, z, out) != DirectionFault::None);
  return out;
}

Hash128 hash_of(const Frame &f)
{
  Hasher128 h(ident::tag::TestOnly);
  frame_fns().hash(FrameValue(f), h);
  return h.finish();
}

/* ---- P2: quarter turns ---- */

/* The matrix has only 0, 1 and -1, without a -0, and its columns are those of the table. */
void check_matrix(const Frame &f, const QuarterTurn &t)
{
  const FrameMatrix a = matrix_of(f);
  for (int r = 0; r < 3; r++) {
    const int s = (r + 1) % 3, q = (r + 2) % 3;
    const double row[] = {double(t.x[r]), double(t.z[s] * t.x[q] - t.z[q] * t.x[s]), double(t.z[r])};
    UT_CHECK(same_bits(a.m[r], row, 3));
  }
}

void test_quarter_turns()
{
  const double origin[3] = {0, 0, 0};
  for (int i = 0; i < kTurnCount; i++) {
    const Frame f = from(kTurns[i]);
    UT_CHECK(find_turn(f) == i && has_one_form(f));
    check_matrix(f, kTurns[i]);

    /* made from directions of any length */
    for (const double long_x : kLengths) {
      for (const double long_z : kLengths) {
        double x[3], z[3];
        for (int c = 0; c < 3; c++) {
          x[c] = kTurns[i].x[c] * long_x;
          z[c] = kTurns[i].z[c] * long_z;
        }
        Frame made;
        UT_CHECK(frame_from_directions(origin, x, z, made) == DirectionFault::None && same(made, f));
      }
    }

    /* the mirror image swaps y before and after */
    const Frame image = mirror_image(f);
    UT_CHECK(find_turn(image) >= 0);
    const FrameMatrix a = matrix_of(f), b = matrix_of(image);
    for (int r = 0; r < 3; r++) {
      for (int c = 0; c < 3; c++) {
        UT_CHECK(b.m[r][c] == ((r == 1) != (c == 1) ? -a.m[r][c] : a.m[r][c]));
      }
    }
    UT_CHECK(find_turn(inverse(f)) >= 0 && same(compose(f, inverse(f)), Frame()) && same(compose(inverse(f), f), Frame()));

    for (const QuarterTurn &t : kTurns) {
      const Frame g = from(t), product = compose(f, g);
      const int at = find_turn(product);
      UT_CHECK(at >= 0);
      if (at < 0) {
        continue;
      }
      /* first g, then f */
      double x[3], z[3];
      const double gx[] = {double(t.x[0]), double(t.x[1]), double(t.x[2])}, gz[] = {double(t.z[0]), double(t.z[1]), double(t.z[2])};
      a.point(gx, x);
      a.point(gz, z);
      for (int c = 0; c < 3; c++) {
        UT_CHECK(x[c] == kTurns[at].x[c] && z[c] == kTurns[at].z[c]);
      }
      UT_CHECK(same(mirror_image(product), compose(mirror_image(f), mirror_image(g))));
    }
  }
}

/* With shifts by whole steps of a body's grid, and with the mirror: there and back again to the same bits. */
void test_steps()
{
  Random rng(3);
  const auto step = [&] { return double(rng.below(1 << 24) - (1 << 23)) * 0x1p-13; };
  const auto on_grid = [](double v) { return std::floor(v * 0x1p13) == v * 0x1p13; };
  for (int i = 0; i < 2000; i++) {
    const Frame f = moved(from(kTurns[rng.below(24)]), step(), step(), step());
    const Frame g = moved(from(kTurns[rng.below(24)]), step(), step(), step());
    const Frame there = compose(f, g), other = compose(mirror_image(f), g);
    UT_CHECK(on_grid(there.at[0]) && on_grid(there.at[1]) && on_grid(there.at[2]));
    UT_CHECK(same(compose(inverse(f), there), g) && same(compose(there, inverse(g)), f));
    UT_CHECK(same(mirror_image(compose(inverse(mirror_image(f)), other)), mirror_image(g)));
    UT_CHECK(same(mirror_image(mirror_image(f)), f) && same(inverse(inverse(f)), f));
  }
}

/* The same turn in two ways, and no -0. */
void test_one_form()
{
  const Frame quarter = from({{0, 1, 0}, {0, 0, 1}, {1, 0, 0, 1}}); /* about z */
  const Frame half = compose(quarter, quarter), back = inverse(quarter);
  UT_CHECK(find_turn(half) == 3);
  UT_CHECK(hash_of(compose(half, quarter)) == hash_of(back) && hash_of(compose(back, back)) == hash_of(half));
  UT_CHECK(hash_of(half) != hash_of(quarter) && hash_of(moved(half, 1, 0, 0)) != hash_of(half));

  const double minus[3] = {-0.0, 1, -0.0}, x[3] = {-0.0, 2, -0.0}, z[3] = {-0.0, -0.0, 1};
  Frame f;
  UT_CHECK(frame_from_directions(minus, x, z, f) == DirectionFault::None && same(f, moved(quarter, 0, 1, 0)));
  UT_CHECK(same(mirror_image(Frame()), Frame()) && same(inverse(Frame()), Frame()));
  /* 1 - 1 in one place and -1 + 1 in another */
  UT_CHECK(same(compose(moved(half, 1, 1, 0), moved(Frame(), 1, 1, 0)), half));

  /* what isn't in the form */
  UT_CHECK(has_one_form(quarter) && has_one_form(moved(half, -1e300, 5e-324, 0)));
  const double wrong[][4] = {{0, 0, 0, 0}, {2, 0, 0, 0}, {0.5, 0.5, 0.5, 0.5}, {-1, 0, 0, 0}, {0, -1, 1, 0},
                             {1, -0.0, 0, 0}, {1, 0, 0, NAN}, {1, HUGE_VAL, 0, 0}};
  for (const auto &turn : wrong) {
    Frame w;
    std::copy(turn, turn + 4, w.turn);
    UT_CHECK(!has_one_form(w));
  }
  UT_CHECK(!has_one_form(moved(half, 0, -0.0, 0)) && !has_one_form(moved(half, 0, 0, HUGE_VAL)));
}

/* ---- Directions ---- */

void test_directions()
{
  /* the squares of these are denormal, so without scaling first the direction comes out wrong */
  const double tiny[3] = {3 * 3e-162, 4 * 3e-162, 0}, up[3] = {0, 0, 1}, want[3] = {0.6, 0.8, 0}, origin[3] = {0, 0, 0};
  Frame f;
  UT_CHECK(frame_from_directions(origin, tiny, up, f) == DirectionFault::None);
  FrameMatrix a = matrix_of(f);
  const double x_made[3] = {a.m[0][0], a.m[1][0], a.m[2][0]};
  UT_CHECK(apart(x_made, want, 3) < 1e-15);
  UT_CHECK(frame_from_directions(origin, up, tiny, f) == DirectionFault::None);
  a = matrix_of(f);
  const double z_made[3] = {a.m[0][2], a.m[1][2], a.m[2][2]};
  UT_CHECK(apart(z_made, want, 3) < 1e-15);

  /* any directions: z is kept, and x as far as it is at a right angle to z */
  Random rng(11);
  int formulas[4] = {};
  double worst = 0;
  for (int i = 0; i < 20000; i++) {
    double x[3], z[3], at[3];
    some_vector(rng, 1, x);
    some_vector(rng, 1, z);
    some_vector(rng, 100, at);
    const double xx = x[0] * x[0] + x[1] * x[1] + x[2] * x[2], zz = z[0] * z[0] + z[1] * z[1] + z[2] * z[2];
    const double xz = x[0] * z[0] + x[1] * z[1] + x[2] * z[2];
    if (xx < 1e-4 || zz < 1e-4 || xz * xz > 0.99 * xx * zz) {
      continue;
    }
    double flat[3], unit_z[3], long_x[3], long_z[3];
    const int power_x = rng.below(1900) - 950, power_z = rng.below(1900) - 950;
    for (int c = 0; c < 3; c++) {
      flat[c] = x[c] - xz / zz * z[c];
      unit_z[c] = z[c] / std::sqrt(zz);
      long_x[c] = std::ldexp(x[c], power_x);
      long_z[c] = std::ldexp(z[c], power_z);
    }
    const double length = std::sqrt(flat[0] * flat[0] + flat[1] * flat[1] + flat[2] * flat[2]);
    for (double &v : flat) {
      v /= length;
    }
    UT_CHECK(frame_from_directions(at, long_x, long_z, f) == DirectionFault::None && has_one_form(f));
    a = matrix_of(f);
    for (int r = 0; r < 3; r++) {
      const int s = (r + 1) % 3, q = (r + 2) % 3;
      const double row[4] = {flat[r], unit_z[s] * flat[q] - unit_z[q] * flat[s], unit_z[r], at[r]};
      worst = std::fmax(worst, apart(a.m[r], row, 4));
    }
    /* the largest number of the quaternion says which formula was used */
    int used = 0;
    for (int n = 1; n < 4; n++) {
      used = std::fabs(f.turn[n]) > std::fabs(f.turn[used]) ? n : used;
    }
    formulas[used]++;
  }
  UT_CHECK(worst < 1e-14);
  for (const int count : formulas) {
    UT_CHECK(count > 1000);
  }

  /* what gives no frame, and leaves the result alone */
  const double z[3] = {0, 0.5, 2}, near[3] = {0, 0.5, 2 + 1e-7}, away[3] = {0, 0.5, 2 + 1e-4}, against[3] = {0, -50, -200};
  const double zero[3] = {0, -0.0, 0}, nan[3] = {0, 1, NAN}, inf[3] = {1, -HUGE_VAL, 0};
  const struct {
    const double *x, *z;
    DirectionFault fault;
  } cases[] = {
      {z, z, DirectionFault::Parallel}, {against, z, DirectionFault::Parallel}, {near, z, DirectionFault::Parallel},
      {away, z, DirectionFault::None},  {zero, z, DirectionFault::X},           {z, zero, DirectionFault::Z},
      {nan, z, DirectionFault::X},      {z, nan, DirectionFault::Z},            {inf, z, DirectionFault::X},
      {z, inf, DirectionFault::Z},      {zero, zero, DirectionFault::X},
  };
  for (const auto &c : cases) {
    Frame out = moved(Frame(), 7, 0, 0);
    UT_CHECK(frame_from_directions(origin, c.x, c.z, out) == c.fault);
    UT_CHECK((out.at[0] == 7) == (c.fault != DirectionFault::None));
  }
}

/* ---- Any turn ---- */

void test_products()
{
  Random rng(5);
  for (int i = 0; i < 2000; i++) {
    const Frame f = some_frame(rng, 100), g = some_frame(rng, 100);
    double v[3], inner[3], outer[3], both[3];
    some_vector(rng, 10, v);
    matrix_of(g).point(v, inner);
    matrix_of(f).point(inner, outer);
    matrix_of(compose(f, g)).point(v, both);
    UT_CHECK(apart(outer, both, 3) < 1e-12);
    matrix_of(inverse(f)).point(outer, both);
    UT_CHECK(apart(inner, both, 3) < 1e-12);
    /* the mirror image of the point goes to the mirror image of where the point goes */
    const double image[3] = {v[0], -v[1], v[2]}, want[3] = {inner[0], -inner[1], inner[2]};
    matrix_of(mirror_image(g)).point(image, both);
    UT_CHECK(apart(want, both, 3) < 1e-12);
    UT_CHECK(has_one_form(compose(f, g)) && has_one_form(inverse(f)) && has_one_form(mirror_image(f)));
  }

  /* a long chain, and its way back */
  constexpr int kLong = 100000;
  std::vector<Frame> steps;
  Frame all;
  for (int i = 0; i < kLong; i++) {
    steps.push_back(some_frame(rng, 5));
    all = compose(all, steps.back());
  }
  UT_CHECK(has_one_form(all) && skew(all) < 1e-15);
  for (int i = kLong - 1; i >= 0; i--) {
    all = compose(all, inverse(steps[i]));
  }
  /* the quaternion can have another length than at the start, so the matrices are compared */
  const FrameMatrix start = matrix_of(Frame()), end = matrix_of(all);
  double off = 0;
  for (int r = 0; r < 3; r++) {
    off = std::fmax(off, apart(start.m[r], end.m[r], 4));
  }
  UT_CHECK(skew(all) < 1e-15 && off < 1e-9);

  /* a position that overflows is found, also where infinity - infinity gives NaN */
  const Frame far = moved(Frame(), 1.7e308, 0, 0), farther = compose(far, far);
  UT_CHECK(is_finite(far) && !is_finite(farther) && !has_one_form(farther));
  UT_CHECK(!is_finite(compose(inverse(farther), farther)));
  CellsBuilder cells(CellType::Frame, 2);
  add_frame(cells, far);
  add_frame(cells, farther);
  string why;
  UT_CHECK(!cells.finish(why) && view(why) == "a number in a column isn't finite");
}

/* ---- The ops ---- */

Value vec3(double x, double y, double z)
{
  Value v;
  v.type = kVec3;
  v.f[0] = x;
  v.f[1] = y;
  v.f[2] = z;
  return v;
}

std::string text_of(const Value &v)
{
  string out;
  for (int c = 0; c < 3; c++) {
    append(out, c > 0 ? "," : "");
    append_float(out, v.f[c]);
  }
  return out.c_str();
}

const char *const kOne = R"(def d1 root
  out 901 frame "frame"
  out 902 vec3 "at"
  out 903 vec3 "x"
  out 904 vec3 "z"
  node 1 frame.make
    at = value
    x = value
    z = value
  node 2 frame.split
    frame = 1 frame
  result 901 = 1 frame
  result 902 = 2 at
  result 903 = 2 x
  result 904 = 2 z
)";

void test_one()
{
  CollBench b(kOne);
  b.options.tier = RunTier::Strict;
  const auto give = [&](const Value &at, const Value &x, const Value &z) {
    b.set("d1", 1, at, Kind::Input, 0);
    b.set("d1", 1, x, Kind::Input, 1);
    b.set("d1", 1, z, Kind::Input, 2);
  };
  give(vec3(1, -0.0, 3), vec3(1, 5, 0), vec3(0, 2, 0));
  b.run_ok();
  /* x goes to x, and z to y */
  Frame want = moved(from(kTurns[5]), 1, 0, 3);
  UT_CHECK(same(static_cast<const FrameValue &>(*b.r.outputs[0].object()).frame, want));
  UT_CHECK(is_text(text_of(b.r.outputs[1].value()), "1,0,3") && is_text(text_of(b.r.outputs[2].value()), "1,0,0"));
  UT_CHECK(is_text(text_of(b.r.outputs[3].value()), "0,1,0"));

  /* the same turn from other directions is the same value, so the op after it doesn't run */
  give(vec3(1, 0, 3), vec3(1e-200, 0, 0), vec3(0, 1e200, 0));
  b.run_ok();
  UT_CHECK(b.runs("frame.make") == 1 && b.runs("frame.split") == 0);

  give(vec3(0, 0, 0), vec3(0, 0, 0), vec3(0, 0, 1));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "frame.make: the direction x is 0 or isn't finite; input x isn't linked"));
  give(vec3(0, 0, 0), vec3(1, 0, 0), vec3(0, 0, 0));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "frame.make: the direction z is 0 or isn't finite; input z isn't linked"));
  give(vec3(0, 0, 0), vec3(1, 2, 3), vec3(-2, -4, -6));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "frame.make: the directions x and z are parallel; input x isn't linked"));

  /* what a new node has */
  const OpTable &t = *b.table;
  const OpDef &make = *t.op(t.find_op("frame.make")), &column = *t.op(t.find_op("column.frame"));
  UT_CHECK(is_text(text_of(make.inputs[1].default_value), "1,0,0") && is_text(text_of(make.inputs[2].default_value), "0,0,1"));
  UT_CHECK(is_text(text_of(column.inputs[3].default_value), "1,0,0") && is_text(text_of(column.inputs[4].default_value), "0,0,1"));

  OpTable bare;
  string why;
  UT_CHECK(!add_frame_ops(bare, why) && view(why) == "column.frame needs the type column in the table first");
}

/* The rows are `at` = v3, x = (i, j, f) and z = (j, f, i). The columns of the directions come in reverse. */
const char *const kColumns = R"(def d1 root
  out 901 column "frames"
  out 902 column "at"
  out 903 column "x"
  out 904 column "z"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "v3"
    items = 1 items
  node 3 attr.get
    param name "i"
    items = 1 items
  node 4 attr.get
    param name "j"
    items = 1 items
  node 5 attr.get
    param name "f"
    items = 1 items
  node 6 column.vec3
    x = 3 values
    y = 4 values
    z = 5 values
  node 7 column.vec3
    x = 4 values
    y = 5 values
    z = 3 values
  node 8 x.turn
    items = 6 values
  node 9 x.turn
    items = 7 values
  node 10 column.frame
    at = 2 values
    x = 8 items
    z = 9 items
    x_axis = value
    z_axis = value
  node 11 column.split_frame
    values = 10 values
  node 12 attr.get
    param name "b"
    items = 1 items
  node 13 filter
    items = 1 items
    flags = 12 values
  node 14 attr.get
    param name "v3"
    items = 13 match
  result 901 = 10 values
  result 902 = 11 at
  result 903 = 11 x
  result 904 = 11 z
)";

void test_columns()
{
  const std::vector<Cell> cells = {{1, 1, 0, 0, 5}, {2, 0, 1, 0, 6, "", true}, {3, 2, -1, 0.5, -7}, {4, -3, 1, 9, 0, "", true}};
  const Value forward = vec3(0, 3, 4), up = vec3(-2, 0.25, 0);
  const auto fill = [&](CollBench &b, const std::vector<Cell> &rows) {
    b.set("d1", 1, cell_list(rows));
    b.set("d1", 10, forward, Kind::Input, 3);
    b.set("d1", 10, up, Kind::Input, 4);
    b.options.tier = RunTier::Strict;
  };
  for (const bool with_x : {false, true}) {
    for (const bool with_z : {false, true}) {
      std::string graph = with_x ? kColumns : replaced(kColumns, "    x = 8 items", "    x = none");
      graph = with_z ? graph : replaced(graph, "    z = 9 items", "    z = none");
      CollBench b(graph);
      fill(b, cells);
      b.run_ok();
      const ColumnValues &frames = b.column(0);
      UT_CHECK(frames.cells().type() == CellType::Frame && frames.cells().size() == 4);
      for (int row = 0; row < 4; row++) {
        const Cell &c = cells[row];
        const double at[3] = {c.g, c.g - 1, c.g - 2}, x[3] = {double(c.i), double(c.j), c.f}, z[3] = {double(c.j), c.f, double(c.i)};
        Frame want;
        UT_CHECK(frame_from_directions(at, with_x ? x : forward.f, with_z ? z : up.f, want) == DirectionFault::None);
        UT_CHECK(same(frame_in(frames.cells(), row), want));
        const FrameMatrix a = matrix_of(want);
        for (int r = 0; r < 3; r++) {
          UT_CHECK(b.column(1).cells().number(row, r) == at[r] && b.column(2).cells().number(row, r) == a.m[r][0] &&
                   b.column(3).cells().number(row, r) == a.m[r][2]);
        }
      }
      for (int i = 1; i < 4; i++) {
        UT_CHECK(b.column(i).rows()->hash() == frames.rows()->hash() && b.column(i).cells().type() == CellType::Vec3);
      }
      fill(b, {});
      b.run_ok();
      UT_CHECK(is_text(cells_text(b.column(0).cells()), "frame") && is_text(cells_text(b.column(2).cells()), "vec3"));
    }
  }

  const std::string no_columns = replaced(replaced(kColumns, "x = 8 items", "x = none"), "z = 9 items", "z = none");
  const std::vector<Cell> no_x = {{1, 1, 0, 0}, {2}}, parallel = {{1, 1, 0, 0}, {2, 0, 1, 0}, {3, 1, 1, 1}};
  const struct {
    std::string graph;
    std::vector<Cell> cells;
    const char *says;
  } wrong[] = {
      {kColumns, no_x, "column.frame: row 1 (id "},
      {kColumns, no_x, "): the direction x is 0 or isn't finite; input x is from d1/8"},
      {replaced(kColumns, "x = 8 items", "x = none"), no_x, "): the direction z is 0 or isn't finite; input z is from d1/9"},
      {kColumns, parallel, "column.frame: row 2 (id "},
      {kColumns, parallel, "): the directions x and z are parallel; input x is from d1/8"},
      {replaced(kColumns, "x = 8 items", "x = 14 values"), cells, "column.frame: row 0 (id "},
      {replaced(kColumns, "x = 8 items", "x = 14 values"), cells, ") of at has no value in x; input x is from d1/14"},
      {replaced(kColumns, "z = 9 items", "z = 14 values"), cells, ") of at has no value in z; input z is from d1/14"},
      {replaced(kColumns, "at = 2 values", "at = 14 values"), cells, ") of x isn't in at; input x is from d1/8"},
      {replaced(kColumns, "at = 2 values", "at = 3 values"), cells,
       "column.frame: at is a column of int, not of vec3; input at is from d1/3"},
      {replaced(kColumns, "x = 8 items", "x = 5 values"), cells, "column.frame: x is a column of float, not of vec3; input x is"},
      {replaced(kColumns, "z = 9 items", "z = 12 values"), cells, "column.frame: z is a column of bool, not of vec3; input z is"},
      {replaced(kColumns, "    values = 10 values", "    values = 2 values"), cells,
       "column.split_frame: values is a column of vec3, not of frame; input values is from d1/2"},
  };
  for (const auto &w : wrong) {
    CollBench b(w.graph);
    fill(b, w.cells);
    UT_CHECK(b.fails(ErrorCode::OpFailed, w.says));
  }
  CollBench b(no_columns);
  fill(b, cells);
  b.set("d1", 10, vec3(-20, 2.5, 0), Kind::Input, 3);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "): the directions x and z are parallel; input x_axis isn't linked"));
  b.set("d1", 10, vec3(0, 0, 0), Kind::Input, 4);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "): the direction z is 0 or isn't finite; input z_axis isn't linked"));
}

/* Frames through the ops on collections, a group's border, and a state. */
const char *const kEverywhere = R"(def d1 group
  out 901 coll "with frames"
  out 902 coll "joined and filtered"
  out 903 coll "old rows"
  out 904 column "old frames"
  out 905 frame "old frame"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "v3"
    items = 1 items
  node 3 column.frame
    at = 2 values
    x = none
    z = none
    x_axis = value
    z_axis = value
  node 4 attr.set
    param name "frame"
    items = 1 items
    values = 3 values
  node 5 attr.get
    param name "i"
    items = 4 items
  node 6 series.each
    parents = 4 items
    first = value
    counts = 5 values
  node 7 attr.join
    param by "parent"
    param prefix ""
    items = 6 items
    from = 4 items
  node 8 attr.get
    param name "b"
    items = 7 items
  node 9 filter
    items = 7 items
    flags = 8 values
  node 10 feedback.read.coll
    initial = 9 match
  node 11 feedback.write.coll
    pair = 10 pair
    value = 9 match
  node 12 feedback.read.column
    initial = 3 values
  node 13 feedback.write.column
    pair = 12 pair
    value = 3 values
  node 14 frame.make
    at = value
    x = value
    z = value
  node 15 feedback.read.frame
    initial = 14 frame
  node 16 feedback.write.frame
    pair = 15 pair
    value = 14 frame
  result 901 = 4 items
  result 902 = 9 match
  result 903 = 10 value
  result 904 = 12 value
  result 905 = 15 value
def d2 root
  out 901 coll "with frames"
  out 902 coll "joined and filtered"
  out 903 coll "old rows"
  out 904 column "old frames"
  out 905 frame "old frame"
  out 906 column "one side"
  node 20 group d1
  node 21 attr.get
    param name "b"
    items = 20 901
  node 22 filter
    items = 20 901
    flags = 21 values
  node 23 attr.get
    param name "frame"
    items = 22 rest
  result 901 = 20 901
  result 902 = 20 902
  result 903 = 20 903
  result 904 = 20 904
  result 905 = 20 905
  result 906 = 23 values
)";

CollBench everywhere()
{
  CollBench b(kEverywhere);
  b.options.tier = RunTier::Strict;
  b.set("d1", 1, cell_list({{1, 2, 0, 0, 5, "", true}, {2, 1, 0, 0, 0.5}, {3, 1, 0, 0, -8, "", true}}));
  b.set("d1", 3, vec3(0, 3, 0), Kind::Input, 3);
  b.set("d1", 3, vec3(0, 0, 1), Kind::Input, 4);
  b.set("d1", 14, vec3(1, 2, 3), Kind::Input, 0);
  b.set("d1", 14, vec3(0.3, -0.7, 0.2), Kind::Input, 1);
  b.set("d1", 14, vec3(0.1, 0.9, 1.3), Kind::Input, 2);
  return b;
}

void test_everywhere()
{
  CollBench b = everywhere();
  b.run_ok();
  const Cells *all = b.coll(0).find("frame"), *some = b.coll(1).find("frame");
  UT_CHECK(all && is_text(cells_text(*all), "frame 5,4,3,1,0,0,1 0.5,-0.5,-1.5,1,0,0,1 -8,-9,-10,1,0,0,1"));
  UT_CHECK(some && is_text(cells_text(*some), "frame 5,4,3,1,0,0,1 5,4,3,1,0,0,1 -8,-9,-10,1,0,0,1"));
  UT_CHECK(is_text(cells_text(b.column(5).cells()), "frame 0.5,-0.5,-1.5,1,0,0,1"));

  /* saved and read again */
  const string saved = write_state(*b.table, b.state);
  State state;
  Error error;
  UT_CHECK(b.state.entries.size() == 3 && read_state(view(saved), *b.table, b.limits, state, error));
  UT_CHECK(hash_state(state) == hash_state(b.state) && write_state(*b.table, state) == saved);
  Vector<Hash128> before;
  for (int i : {2, 3, 4}) {
    before.append(b.r.outputs[i].hash());
  }
  b.set("d1", 1, cell_list({{1, 1, 0, 0, 9, "", true}}));
  b.set("d1", 14, vec3(4, 4, 4), Kind::Input, 0);
  b.state = state;
  b.cache.clear();
  b.run_ok();
  for (int i : {2, 3, 4}) {
    UT_CHECK(b.r.outputs[i].hash() == before[i - 2]);
  }
  UT_CHECK(b.r.dropped.size() == 0 && is_text(cells_text(*b.coll(0).find("frame")), "frame 9,8,7,1,0,0,1"));

  /* the bytes of one frame: other lengths, and other forms of the same turn */
  const TypeFns &fns = b.table->type(b.table->find_type(kFrameType))->fns;
  UT_CHECK(fns.complete());
  const ReadContext context{*b.table, Limits().max_depth};
  const Frame quarter = moved(from(kTurns[4]), 1, 2, 3);
  string bytes, why;
  fns.write(FrameValue(quarter), bytes);
  const std::string whole(bytes.c_str(), bytes.size());
  const ObjectPtr again = fns.read(context, whole, why);
  UT_CHECK(whole.size() == 56 && again && same(static_cast<const FrameValue &>(*again).frame, quarter));
  for (size_t size = 0; size < whole.size(); size++) {
    UT_CHECK(!fns.read(context, whole.substr(0, size), why));
  }
  UT_CHECK(!fns.read(context, whole + '\0', why) && view(why) == "a frame has 56 bytes");
  for (const double w : {-1.0, 0.0, 2.0, 1e300, HUGE_VAL, double(NAN)}) {
    std::string other = whole;
    memcpy(other.data() + 24, &w, 8);
    const ObjectPtr v = fns.read(context, other, why);
    UT_CHECK(w == 0 ? bool(v) : !v && view(why) == "a frame isn't in its one form");
  }
}

/* ---- Every compiler ---- */

/* The same on every machine and with every compiler: all products of quarter turns with their inverses and mirror
 * images; frames from directions; a chain of products; the outputs of kEverywhere, and its state. */
const char *const kHashes[] = {
    "2433c6b97f463ea6cf021eaef437b055",
    "6a68a05a429c7ce6adfee642ed0ad495",
    "763913216088b7f25885fb9999c197e7",
    "180d35d834a76cff49f7072056b9eab9",
    "a70fead11685f8e15f903c8f7c721ebc",
    "a70fead11685f8e15f903c8f7c721ebc",
    "d2cc50816edc92cf2d2c9d39938bd63f",
    "b38d63956fbf7c6cab35e5f4e2e4832d",
    "39527a3859953a2d6c37c29ff714106f",
    "fc9d6eba2da7a12cf773ee14859e04a7",
};

std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  const auto add = [&](Hash128 h) {
    string text;
    append_hash(text, h); /* not hex(): check_shared_symbols */
    out.push_back(text.c_str());
  };
  const auto put = [](Hasher128 &h, const Frame &f) {
    h.h128(hash_of(f));
    const FrameMatrix a = matrix_of(f);
    for (const auto &row : a.m) {
      for (const double v : row) {
        h.f64_bits(v);
      }
    }
  };
  Hasher128 turns(ident::tag::TestOnly), made(ident::tag::TestOnly), chain(ident::tag::TestOnly);
  for (const QuarterTurn &a : kTurns) {
    for (const QuarterTurn &b : kTurns) {
      const Frame f = compose(moved(from(a), 1, -2, 0.5), moved(from(b), 0.25, 3, -4));
      put(turns, f);
      put(turns, inverse(f));
      put(turns, mirror_image(f));
    }
  }
  add(turns.finish());
  Random rng(2026);
  Frame all;
  for (int i = 0; i < 5000; i++) {
    /* directions of every length, down to denormal numbers beside large ones */
    double at[3], x[3], z[3];
    some_vector(rng, 1000, at);
    some_vector(rng, 1, x);
    some_vector(rng, 1, z);
    for (int c = 0; c < 3; c++) {
      x[c] *= i % 3 ? 1 : std::ldexp(1.0, rng.below(2000) - 1000);
      z[c] *= i % 5 ? 1 : std::ldexp(1.0, rng.below(2000) - 1000);
    }
    Frame f;
    made.u64(uint64_t(frame_from_directions(at, x, z, f)));
    put(made, f);
    all = compose(all, i % 2 ? f : mirror_image(inverse(f)));
    put(chain, all);
  }
  add(made.finish());
  add(chain.finish());
  CollBench b = everywhere();
  b.run_ok();
  for (const Datum &v : b.r.outputs) {
    add(v.hash());
  }
  /* the bytes in which a state saves them */
  Hasher128 bytes(ident::tag::TestOnly);
  bytes.str(view(write_state(*b.table, b.state)));
  add(bytes.finish());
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
  test_quarter_turns();
  test_steps();
  test_one_form();
  test_directions();
  test_products();
  test_one();
  test_columns();
  test_everywhere();
  test_hashes();
  return ut_test_end();
}
