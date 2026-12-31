/* The type `water`: the TypeFns. */

#include "ubertopo/gen/water/water.h"

#include "ubertopo/proc/value/bytes.h"

#include "litestl/io/bytes.h"

#include <cmath>

namespace ubertopo::water {

using namespace proc;
using terrain::kMostMetres;
using terrain::kSteps;

int Water::cell(int row, int column) const
{
  for (int i = 0; i < 4; i++) {
    if (const int found = node(row + i / 2, column + i % 2)) {
      return found;
    }
  }
  return 0;
}

Hash128 ground_hash(const terrain::Terrain &terrain)
{
  Hasher128 h(ident::tag::ProcValue);
  h.str(terrain::kTerrainType);
  terrain::terrain_fns().hash(terrain, h);
  return h.finish();
}

static const Water &as_water(const Object &v)
{
  return static_cast<const Water &>(v);
}

/* ---- The saved form ----
 *
 * Rows, columns, margin and the number of sources; the spacing; the hash of the ground; the sources; the heights in
 * steps; and the marks of the nodes as runs of equal ones, each as long as it can be. */

constexpr size_t kHeadBytes = 4 * sizeof(int32_t) + sizeof(double) + sizeof(Hash128);
/* a run: its length and its mark */
constexpr size_t kRunBytes = 2 * sizeof(uint32_t);

static void write_water(const Object &v, string &out)
{
  const Water &water = as_water(v);
  litestl::io::ByteWriter w;
  const int32_t head[4] = {water.rows(), water.columns(), water.margin(), int32_t(water.sources().size())};
  w.put(head, sizeof(head));
  w.put(&water.surface().h, sizeof(double));
  const Hash128 ground = water.ground();
  w.put(&ground, sizeof(ground));
  for (const WaterSource &source : water.sources()) {
    w.put(&source.id, sizeof(source.id));
    w.u8(uint8_t(source.kind));
    w.put(&source.level, sizeof(double));
    w.str(view(source.key));
  }
  w.put(water.surface().z.data(), water.surface().z.size() * sizeof(double));
  const Vector<uint16_t> &marks = water.marks();
  const int count = int(marks.size());
  for (int from = 0; from < count;) {
    int to = from + 1;
    while (to < count && marks[to] == marks[from]) {
      to++;
    }
    w.u32(uint32_t(to - from));
    w.u32(marks[from]);
    from = to;
  }
  append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
}

/* A height of water in steps: within the limits, and not -0. */
static bool is_height(double steps)
{
  return std::fabs(steps) <= kMostMetres * kSteps && !(steps == 0 && std::signbit(steps));
}

static bool read_sources(litestl::io::ByteReader &r, int count, Vector<WaterSource> &out, string &why)
{
  for (int i = 0; i < count; i++) {
    WaterSource source;
    r.get(&source.id, sizeof(source.id));
    const uint8_t kind = r.u8();
    r.get(&source.level, sizeof(double));
    source.key = make_string(r.str());
    if (r.failed()) {
      why = "a water without all of its lakes";
      return false;
    }
    if (kind > uint8_t(WaterKind::River) || !is_height(source.level * kSteps)) {
      why = "a lake of a water has another kind or level than is possible";
      return false;
    }
    source.kind = WaterKind(kind);
    if (source.kind == WaterKind::River && (source.level != 0 || source.key.size() > 0)) {
      why = "a river of a water has a level or a key";
      return false;
    }
    out.append(std::move(source));
  }
  return true;
}

static bool read_marks(litestl::io::ByteReader &r, int nodes, int sources, Vector<uint16_t> &out, string &why)
{
  out.reserve_exact(size_t(nodes));
  out.resize(size_t(nodes));
  Vector<uint8_t> found;
  found.resize(size_t(sources) + 1);
  std::fill(found.begin(), found.end(), uint8_t(0));
  int at = 0;
  for (int64_t last = -1; at < nodes;) {
    const uint32_t length = r.u32(), mark = r.u32();
    if (r.failed() || length == 0 || length > uint32_t(nodes - at) || mark > uint32_t(sources) ||
        int64_t(mark) == last)
    {
      why = "the wet places of a water aren't in their one form";
      return false;
    }
    std::fill(out.data() + at, out.data() + at + length, uint16_t(mark));
    found[int(mark)] = 1;
    at += int(length);
    last = mark;
  }
  for (int i = 1; i <= sources; i++) {
    if (!found[i]) {
      why = "a lake of a water has no wet place";
      return false;
    }
  }
  if (!r.at_end()) {
    why = "there are bytes after a water";
    return false;
  }
  return true;
}

static ObjectPtr read_water(const ReadContext &, std::string_view bytes, string &why)
{
  litestl::io::ByteReader r(bytes.data(), bytes.size());
  int32_t head[4] = {0, 0, 0, 0};
  double h = 0;
  Hash128 ground;
  r.get(head, sizeof(head));
  r.get(&h, sizeof(h));
  r.get(&ground, sizeof(ground));
  const int rows = head[0], columns = head[1], margin = head[2], count = head[3];
  if (r.failed() || rows < terrain::kLeastSamples || columns < terrain::kLeastSamples ||
      int64_t(rows) * columns > kMostSamples || margin < 0 || int64_t(margin) * 2 >= std::min(rows, columns) - 1 ||
      count < 0 || count > kMostSources)
  {
    why = "a water without its sizes, or with sizes that aren't possible";
    return ObjectPtr();
  }
  Vector<WaterSource> sources;
  if (!read_sources(r, count, sources, why)) {
    return ObjectPtr();
  }
  const size_t samples = size_t(rows) * size_t(columns);
  /* before anything is allocated for them */
  if (r.remaining() < samples * sizeof(double) + kRunBytes) {
    why = "a water has fewer heights than rows times columns";
    return ObjectPtr();
  }
  Vector<double> heights;
  heights.reserve_exact(samples);
  heights.resize(samples);
  r.get(heights.data(), samples * sizeof(double));
  for (const double v : heights) {
    if (!is_height(v)) {
      why = "a height of a water isn't possible or isn't in its one form";
      return ObjectPtr();
    }
  }
  const int nodes = ((rows - 1) * kFine + 1) * ((columns - 1) * kFine + 1);
  Vector<uint16_t> marks;
  if (!read_marks(r, nodes, count, marks, why)) {
    return ObjectPtr();
  }
  if (!(h >= terrain::kLeastSpacing * kSteps * (1 - 0x1p-20) && h <= 2 * kMostMetres * kSteps)) {
    why = "the spacing of a water isn't possible";
    return ObjectPtr();
  }
  curves::Heightfield surface;
  if (const char *error = curves::Heightfield::make(-0.5 * (columns - 1) * h, -0.5 * (rows - 1) * h, h,
                                                    uint32_t(columns), uint32_t(rows), std::move(heights), surface))
  {
    why = error;
    return ObjectPtr();
  }
  return make_object(Water(std::move(surface), margin, ground, std::move(sources), std::move(marks)));
}

/* ---- The functions ---- */

static ObjectPtr rename_water(const Object &v, const IdMap &map, string &)
{
  const Water &water = as_water(v);
  Vector<WaterSource> sources = water.sources();
  for (WaterSource &source : sources) {
    source.id = map(source.id);
  }
  return make_object(Water(water.surface(), water.margin(), water.ground(), std::move(sources), water.marks()));
}

TypeFns water_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    const Water &water = as_water(v);
    h.i32(water.rows()).i32(water.columns()).i32(water.margin()).f64_bits(water.surface().h).h128(water.ground());
    h.i32(int32_t(water.sources().size()));
    for (const WaterSource &source : water.sources()) {
      h.h128(source.id).i32(int32_t(source.kind)).f64_bits(source.level).str(view(source.key));
    }
    h.raw_bytes(water.surface().z.data(), water.surface().z.size() * sizeof(double));
    h.raw_bytes(water.marks().data(), water.marks().size() * sizeof(uint16_t));
  };
  f.ids = [](const Object &v, IdList &out) {
    for (const WaterSource &source : as_water(v).sources()) {
      out.element(source.id);
    }
  };
  f.rename = rename_water;
  f.write = write_water;
  f.read = read_water;
  f.bytes = [](const Object &v) {
    const Water &water = as_water(v);
    int64_t sum = kBlockBytes + int64_t(sizeof(Water)) + exact_bytes(water.surface().z) + exact_bytes(water.marks()) +
                  heap_bytes(water.sources());
    for (const WaterSource &source : water.sources()) {
      sum += heap_bytes(source.key);
    }
    return sum;
  };
  return f;
}

} // namespace ubertopo::water
