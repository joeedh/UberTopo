/* field.noise: gradient noise, as Perlin's, with a hash of whole numbers in place of a table.
 *
 * Exact: the hash works on integers, and the rest is + - * and one division, in an order that is part of the result. */

#include "ubertopo/proc/nodes/scatter/scatter_ops.h"

#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/placement.h"

#include "litestl/util/rng.h"

#include <cmath>

namespace ubertopo::proc {

/* Cells are counted in int64_t, and beyond this a double has less than two bits for the place in a cell. */
constexpr double kMaxCell = 0x1p51;

namespace {

struct Direction {
  double x, y;
};

struct Directions {
  Direction of[32];
};

/* An octave's own numbers. */
struct Octave {
  uint64_t key = 0;
  /* Without a shift every octave would be 0 at the corners of the first one's cells. */
  double shift[2] = {0, 0};
};

} // namespace

/* 32 directions of length 1, spread evenly, none of them along an axis or a diagonal. */
static constexpr Directions make_directions()
{
  /* cos and sin of 1, 3, 5 and 7 times 5.625 degrees */
  constexpr double kParts[4][2] = {{0.99518472667219693, 0.098017140329560604},
                                   {0.95694033573220882, 0.29028467725446233},
                                   {0.88192126434835505, 0.47139673682599764},
                                   {0.77301045336273699, 0.63439328416364549}};
  Directions out{};
  for (int i = 0; i < 32; i++) {
    const double *part = kParts[i & 3];
    const double x = part[i >> 2 & 1], y = part[1 - (i >> 2 & 1)];
    out.of[i] = {i & 8 ? -x : x, i & 16 ? -y : y};
  }
  return out;
}
static constexpr Directions kDirections = make_directions();

/* What the corner (x, y) of the cells gives at a point that is (dx, dy) from it. */
static inline double corner_part(uint64_t key, int64_t x, int64_t y, double dx, double dy)
{
  uint64_t h = key + uint64_t(x) * 0x9e3779b97f4a7c15ULL + uint64_t(y) * 0xc2b2ae3d27d4eb4fULL;
  h = (h ^ (h >> 32)) * 0xd6e8feb86659fd93ULL;
  h = (h ^ (h >> 32)) * 0xd6e8feb86659fd93ULL;
  const Direction &d = kDirections.of[h >> 59];
  return d.x * dx + d.y * dy;
}

static inline int64_t whole_below(double v)
{
  const int64_t cut = int64_t(v);
  return cut - (double(cut) > v);
}

/* From 0 to 1, with the first and the second derivative 0 at both ends. */
static inline double ease(double t)
{
  return t * t * t * (t * (t * 6 - 15) + 10);
}

static double noise_at(uint64_t key, double x, double y)
{
  const int64_t cx = whole_below(x), cy = whole_below(y);
  const double dx = x - double(cx), dy = y - double(cy);
  const double a = corner_part(key, cx, cy, dx, dy), b = corner_part(key, cx + 1, cy, dx - 1, dy);
  const double c = corner_part(key, cx, cy + 1, dx, dy - 1), d = corner_part(key, cx + 1, cy + 1, dx - 1, dy - 1);
  const double across = ease(dx), up = ease(dy);
  const double low = a + across * (b - a), high = c + across * (d - c);
  return low + up * (high - low);
}

static void field_noise(OpCall &call)
{
  constexpr int kPoints = 0, kSeed = 1, kSize = 2, kOctaves = 3;
  const double size = call.number(kSize);
  if (!(size >= kLeastNoiseSize && std::isfinite(size))) {
    static_assert(kLeastNoiseSize == 0.01);
    return call.fail(op_says(call) + "size has to be at least 0.01 m", kSize);
  }
  const int64_t count = call.input(kOctaves).value().i;
  if (count < 1 || count > kMaxOctaves) {
    static_assert(kMaxOctaves == 16);
    return call.fail(op_says(call) + "octaves has to be from 1 to 16", kOctaves);
  }
  const Cells *frames = typed_column(call, kPoints, kFrameColumn, CellType::Frame);
  if (!frames) {
    return;
  }
  Octave octaves[kMaxOctaves];
  for (int k = 0; k < count; k++) {
    const Hash128 key = ident::derive(ident::tag::ProcDraw, "noise", call.input(kSeed).value().i, k);
    octaves[k].key = key.lo;
    const litestl::rng::Stream stream(key);
    octaves[k].shift[0] = stream.uniform(0);
    octaves[k].shift[1] = stream.uniform(1);
  }
  const IdArrayPtr &rows = call.object<Collection>(kPoints).ids();
  const double farthest = kMaxCell / double(int64_t(1) << (count - 1));
  CellsBuilder values(CellType::Float, frames->size());
  for (int row = 0; row < frames->size(); row++) {
    const double x = frames->number(row, 0) / size, y = frames->number(row, 1) / size;
    if (!(std::fabs(x) < farthest && std::fabs(y) < farthest)) {
      return fail_row(call, *rows, row, "is too far from the origin for noise of this size", kPoints);
    }
    double sum = 0, cells = 1, height = 1;
    for (int k = 0; k < count; k++) {
      const Octave &o = octaves[k];
      sum += height * noise_at(o.key, x * cells + o.shift[0], y * cells + o.shift[1]);
      cells *= 2;
      height *= 0.5;
    }
    values.add_float(sum + 0.0); /* no -0 */
  }
  string why;
  give_column(call, 0, rows, values.finish(why));
}

bool add_field_noise(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  if (coll == kNoType || column == kNoType) {
    why = "field.noise needs the types coll and column in the table first";
    return false;
  }
  Value one;
  one.type = kInt;
  one.i = 1;
  OpDef op;
  op.name = "field.noise";
  op.inputs = Vector<InputDef>{InputDef{"points", coll, false, Value()}, InputDef{"seed", kInt, false, Value()},
                               InputDef{"size", kFloat, false, Value()}, InputDef{"octaves", kInt, false, one}};
  op.outputs.append(OutputDef{"values", column});
  op.fn = field_noise;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
