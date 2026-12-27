/* The type `terrain`: its checks and the TypeFns. */

#include "ubertopo/gen/terrain/terrain.h"

#include "ubertopo/proc/value/bytes.h"

#include <cmath>

namespace ubertopo::terrain {

using namespace proc;

/* ---- The checks ---- */

/* The places of samples are multiples of half a spacing. With this unit and the largest sizes they have at most 46
 * bits, so all of them are exact, in metres and in steps. */
static double round_spacing(double metres)
{
  return std::floor(metres * 0x1p30 + 0.5) * 0x1p-30;
}

static bool check_sizes(int64_t rows, int64_t columns, double spacing, int64_t margin, string &why)
{
  if (rows == 0 && columns == 0) {
    why = "there are no heights";
    return false;
  }
  if (rows < kLeastSamples || columns < kLeastSamples) {
    why = "the heights are ";
    append_int(why, rows);
    append(why, " x ");
    append_int(why, columns);
    append(why, " samples, and a terrain needs at least 4 x 4");
    return false;
  }
  if (!(round_spacing(spacing) >= round_spacing(kLeastSpacing))) {
    why = "the samples are ";
    append_float(why, spacing);
    append(why, " m apart, and at least 0.1 m is needed");
    return false;
  }
  if (margin < 0) {
    why = "the margin is below 0";
    return false;
  }
  const int64_t cells[2] = {columns - 1, rows - 1};
  for (int c = 0; c < 2; c++) {
    if (margin >= cells[c] || 2 * margin >= cells[c]) {
      why = "a margin of ";
      append_int(why, margin);
      append(why, " samples on each side leaves no tile, as there are only ");
      append_int(why, cells[c] + 1);
      append(why, c == 0 ? " samples from west to east" : " samples from south to north");
      return false;
    }
    const double size = double(cells[c] - 2 * margin) * spacing;
    if (!(size <= 2 * kMostMetres)) {
      why = "the tile is ";
      append_float(why, size);
      append(why, c == 0 ? " m wide from west to east" : " m long from south to north");
      append(why, ", and at most 16384 m are possible");
      return false;
    }
  }
  if (!(double(margin) * spacing <= kMostMetres)) {
    why = "the margin is wider than 8192 m";
    return false;
  }
  return true;
}

/* @p heights are in steps, and the sizes are checked. */
static ObjectPtr make_checked(int rows, int columns, litestl::util::Vector<double> heights, double spacing, int margin,
                              string &why)
{
  for (int i = 0; i < int(heights.size()); i++) {
    if (!(std::fabs(heights[i]) <= kMostMetres * kSteps)) {
      why = "the height in row ";
      append_int(why, i / columns);
      append(why, ", column ");
      append_int(why, i % columns);
      append(why, " (they count from 0) is ");
      append_float(why, heights[i] / kSteps);
      append(why, " m, and only -8192 to 8192 m are possible");
      return ObjectPtr();
    }
  }
  const double h = spacing * kSteps;
  curves::Heightfield field;
  if (const char *error = curves::Heightfield::make(-0.5 * (columns - 1) * h, -0.5 * (rows - 1) * h, h,
                                                    uint32_t(columns), uint32_t(rows), std::move(heights), field))
  {
    why = error;
    return ObjectPtr();
  }
  return make_object(Terrain(std::move(field), margin));
}

ObjectPtr make_terrain(int rows, int columns, const double *heights, double spacing, int64_t margin, string &why)
{
  /* first with the number that was given, which the errors tell */
  if (!check_sizes(rows, columns, spacing, margin, why)) {
    return ObjectPtr();
  }
  spacing = round_spacing(spacing);
  litestl::util::Vector<double> steps;
  steps.reserve_exact(size_t(rows) * size_t(columns));
  steps.resize(size_t(rows) * size_t(columns));
  for (int i = 0; i < int(steps.size()); i++) {
    steps[i] = heights[i] * kSteps;
  }
  return make_checked(rows, columns, std::move(steps), spacing, int(margin), why);
}

/* ---- The functions ---- */

static const Terrain &as_terrain(const Object &v)
{
  return static_cast<const Terrain &>(v);
}

constexpr size_t kHeadBytes = 3 * sizeof(int32_t) + sizeof(double);

/* The number of rows, of columns and of the margin, the spacing in metres, and the heights in steps. */
static ObjectPtr read_terrain(const ReadContext &, std::string_view bytes, string &why)
{
  litestl::io::ByteReader r(bytes.data(), bytes.size());
  int32_t head[3] = {0, 0, 0};
  double spacing = 0;
  r.get(head, sizeof(head));
  r.get(&spacing, sizeof(spacing));
  const int rows = head[0], columns = head[1], margin = head[2];
  if (r.failed() || rows < 0 || columns < 0) {
    why = "a terrain without its sizes";
    return ObjectPtr();
  }
  /* before anything is allocated for them */
  if ((bytes.size() - kHeadBytes) / sizeof(double) != uint64_t(rows) * uint64_t(columns) ||
      (bytes.size() - kHeadBytes) % sizeof(double) != 0)
  {
    why = "a terrain has another number of heights than rows times columns";
    return ObjectPtr();
  }
  if (!std::isfinite(spacing) || round_spacing(spacing) != spacing) {
    why = "the spacing of a terrain isn't in its one form";
    return ObjectPtr();
  }
  if (!check_sizes(rows, columns, spacing, margin, why)) {
    return ObjectPtr();
  }
  litestl::util::Vector<double> heights;
  heights.reserve_exact(size_t(rows) * size_t(columns));
  heights.resize(size_t(rows) * size_t(columns));
  memcpy(heights.data(), bytes.data() + kHeadBytes, heights.size() * sizeof(double));
  for (const double v : heights) {
    if (v == 0 && std::signbit(v)) {
      why = "a height isn't in its one form";
      return ObjectPtr();
    }
  }
  return make_checked(rows, columns, std::move(heights), spacing, margin, why);
}

TypeFns terrain_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    const Terrain &t = as_terrain(v);
    h.i32(t.rows()).i32(t.columns()).i32(t.margin()).f64_bits(t.spacing());
    /* as one block: number by number takes four times as long */
    h.raw_bytes(t.field().z.data(), t.field().z.size() * sizeof(double));
  };
  f.ids = [](const Object &, IdList &) {};
  f.rename = [](const Object &v, const IdMap &, string &) { return make_object(Terrain(as_terrain(v))); };
  f.write = [](const Object &v, string &out) {
    const Terrain &t = as_terrain(v);
    litestl::io::ByteWriter w;
    const int32_t head[3] = {t.rows(), t.columns(), t.margin()};
    const double spacing = t.spacing();
    w.put(head, sizeof(head));
    w.put(&spacing, sizeof(spacing));
    w.put(t.field().z.data(), t.field().z.size() * sizeof(double));
    append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
  };
  f.read = read_terrain;
  f.bytes = [](const Object &v) {
    return kBlockBytes + int64_t(sizeof(Terrain)) + exact_bytes(as_terrain(v).field().z);
  };
  return f;
}

} // namespace ubertopo::terrain
