/* water.lake */

#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/terrain/level_places.h"
#include "ubertopo/gen/water/fill.h"
#include "ubertopo/gen/water/shore.h"
#include "ubertopo/gen/water/water_ops.h"
#include "ubertopo/proc/nodes/place/placement.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using namespace proc;
using terrain::append_metres;
using terrain::kMostMetres;
using terrain::kSteps;
using terrain::Terrain;

/* ---- Messages ---- */

/* A lake with what a message calls it: `"north"`, or for one without a key `in row 3 (id …)`. */
struct NamedLake {
  WaterSource source;
  string name;
};

/* In whole millimetres. */
static void append_height(string &out, double metres)
{
  append_float(out, std::floor(metres * 1000 + 0.5) / 1000);
  append(out, " m");
}

/* ` near x 12.5 m and y -3 m` */
static void append_near(string &out, const Filling &filling, int node)
{
  const PlaceInSteps place = filling.place(node);
  append(out, " near x ");
  append_metres(out, place.x / kSteps);
  append(out, " and y ");
  append_metres(out, place.y / kSteps);
}

/* ---- The rows ---- */

/* A row of `places`. */
struct Lake {
  int row = 0;
  /* in metres */
  double x = 0, y = 0;
  WaterSource source;
  string name;
};

/* The rows in the order of their ids, so that neither the water nor a message depends on the order of the table. */
static bool read_lakes(OpCall &call, const Terrain &terrain, Vector<Lake> &out)
{
  constexpr int kPlaces = 2, kLevels = 3;
  const Placements places = read_placements(call, kPlaces, PlacementRows::FramesOnly);
  RowMap map;
  if (!places || !needs_numbers(call, kLevels) ||
      !match_column(call, *places.items->ids(), kPlaces, kLevels, false, map))
  {
    return false;
  }
  if (places.size() > kMostSources) {
    call.fail(op_says(call) + "there are more than 65000 lakes", kPlaces);
    return false;
  }
  const Cells *keys = terrain::keys_of(*places.items);
  const Cells &levels = call.object<ColumnValues>(kLevels).cells();
  for (int row = 0; row < places.size(); row++) {
    const Frame frame = places.frame(row);
    Lake lake{row, frame.at[0], frame.at[1], WaterSource(), string()};
    lake.source.id = places.id(row);
    lake.source.key = keys ? make_string(keys->text(row)) : string();
    lake.source.level = levels.as_float(map[row]) + 0.0; /* no -0 */
    if (keys) {
      append_excerpt(lake.name, keys->text(row));
    }
    else {
      append(lake.name, "in ");
      append_row(lake.name, *places.items->ids(), row);
    }
    out.append(std::move(lake));
  }
  std::sort(out.begin(), out.end(), [](const Lake &a, const Lake &b) { return a.source.id < b.source.id; });
  for (Lake &lake : out) {
    lake.source.id = call.make_id("lake", lake.source.id);
    const string name = string("the lake ") + lake.name;
    if (!check_on_samples(call, kPlaces, terrain, lake.x, lake.y, name)) {
      return false;
    }
    if (!(std::fabs(lake.source.level) <= kMostMetres)) {
      string message = op_says(call) + name + " has a level of ";
      append_float(message, lake.source.level);
      call.fail(message + " m, and only -8192 to 8192 m are possible", kLevels);
      return false;
    }
  }
  return true;
}

/* ---- One lake ---- */

static void fail_open(OpCall &call, const Filling &filling, const Lake &lake)
{
  string message = op_says(call) + "the lake " + lake.name + ", with a level of ";
  append_height(message, lake.source.level);
  Filling::Rim rim;
  if (filling.find_rim({lake.x * kSteps, lake.y * kSteps}, lake.source.level * kSteps, rim)) {
    append(message, ", runs out over the edge of the tile. It stays inside up to a level of ");
    append_metres(message, rim.level);
    append(message, ", as the lowest way out goes over the ground");
    append_near(message, filling, rim.node);
  }
  else {
    append(message, ", runs out over the edge of the tile, and so it would with every other level: x ");
    append_metres(message, lake.x);
    append(message, " and y ");
    append_metres(message, lake.y);
    append(message, " isn't in a hollow of the tile");
  }
  append(message, ". Set closed to false for a lake that may end at the edge");
  call.fail(std::move(message));
}

static void fail_same(OpCall &call, const NamedLake &a, const NamedLake &b)
{
  /* the smaller name first, as the numbers of the lakes come from ids */
  const bool swap = view(b.name) < view(a.name);
  string message = op_says(call) + "the lakes ";
  append(message, view(swap ? b.name : a.name));
  append(message, " and ");
  append(message, view(swap ? a.name : b.name));
  append(message, " are the same one: both have the level ");
  append_height(message, a.source.level);
  append(message, ", and water gets from one place to the other. One of the two is enough");
  call.fail(std::move(message));
}

static void append_levels(string &message, const NamedLake &low, const NamedLake &high)
{
  append(message, "the lakes ");
  append(message, view(low.name));
  append(message, " (level ");
  append_height(message, low.source.level);
  append(message, ") and ");
  append(message, view(high.name));
  append(message, " (level ");
  append_height(message, high.source.level);
  append(message, ")");
}

/* Fills @p lake, which is the last one of @p all. */
static bool fill_lake(OpCall &call, Filling &filling, const Terrain &terrain, const Lake &lake,
                      const Vector<NamedLake> &all, bool closed)
{
  const PlaceInSteps place{lake.x * kSteps, lake.y * kSteps};
  const double level = lake.source.level * kSteps;
  const double ground = curves::HeightfieldView(&terrain.field()).height(place.x, place.y);
  if (!(ground < level - kWetBelow)) {
    string message = op_says(call) + "the lake " + lake.name + " begins on dry ground: at x ";
    append_metres(message, lake.x);
    append(message, " and y ");
    append_metres(message, lake.y);
    append(message, " the ground is ");
    append_height(message, ground / kSteps);
    append(message, " high, and the lake's level is ");
    append_height(message, lake.source.level);
    call.fail(std::move(message));
    return false;
  }
  const int start = filling.start(place, level);
  if (start < 0) {
    string message = op_says(call) + "the lake " + lake.name + " is too small for the samples: the water at x ";
    append_metres(message, lake.x);
    append(message, " and y ");
    append_metres(message, lake.y);
    append(message, " is narrower than ");
    append_metres(message, terrain.spacing() / kFine);
    append(message, ", a quarter of the distance between two samples");
    call.fail(std::move(message));
    return false;
  }
  const Filling::Filled filled = filling.fill(start, level, int(all.size()));
  if (filled.met > 0) {
    const NamedLake &other = all[filled.met - 1], &own = all[int(all.size()) - 1];
    if (other.source.level == own.source.level) {
      fail_same(call, other, own);
      return false;
    }
    const bool lower = own.source.level < other.source.level;
    string message = op_says(call);
    append_levels(message, lower ? own : other, lower ? other : own);
    append(message, " cover the same ground");
    append_near(message, filling, filled.met_at);
    append(message, ". Water can't have two levels at one place");
    call.fail(std::move(message));
    return false;
  }
  if (closed && filled.leaves) {
    fail_open(call, filling, lake);
    return false;
  }
  return true;
}

/* Two lakes with different levels need land between them. */
static bool check_gaps(OpCall &call, const Filling &filling, const Terrain &terrain,
                       const Vector<NamedLake> &all, const Vector<double> &levels)
{
  CloseLakes close;
  if (!find_close_lakes(filling.marks(), (terrain.columns() - 1) * kFine + 1, levels, close)) {
    return true;
  }
  const double gap = terrain.spacing() / kFine;
  string message = op_says(call);
  append_levels(message, all[close.low - 1], all[close.high - 1]);
  append(message, " are only about ");
  append_metres(message, close.gaps * gap);
  append(message, " apart");
  append_near(message, filling, close.node);
  append(message, ". Lakes with different levels need about ");
  append_metres(message, kLeastGap * gap);
  append(message, " of land between them, 7 quarters of the distance between two samples");
  call.fail(std::move(message));
  return false;
}

/* ---- The op ---- */

static bool give_sizes(OpCall &call, const Vector<Lake> &lakes, const Vector<LakeSize> &sizes, int earlier)
{
  constexpr int kPlaces = 2;
  Vector<LakeSize> by_row;
  by_row.resize(lakes.size());
  for (int i = 0; i < int(lakes.size()); i++) {
    by_row[lakes[i].row] = sizes[earlier + i];
  }
  CellsBuilder areas(CellType::Float, int(lakes.size())), volumes(CellType::Float, int(lakes.size())),
      deepest(CellType::Float, int(lakes.size()));
  for (const LakeSize &size : by_row) {
    areas.add_float(size.area);
    volumes.add_float(size.volume);
    deepest.add_float(size.deepest);
  }
  const IdArrayPtr &rows = call.object<Collection>(kPlaces).ids();
  int output = 1;
  for (CellsBuilder *cells : {&areas, &volumes, &deepest}) {
    string why;
    CellsPtr made = cells->finish(why);
    if (!made) {
      call.fail(op_says(call) + why, kPlaces);
      return false;
    }
    give_column(call, output++, rows, std::move(made));
  }
  return true;
}

void water_lake(OpCall &call)
{
  constexpr int kTerrain = 0, kBefore = 1, kClosed = 4;
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  if (int64_t(terrain.rows()) * terrain.columns() > kMostSamples) {
    string message = op_says(call) + "the terrain has ";
    append_int(message, int64_t(terrain.rows()) * terrain.columns());
    append(message, " samples, and one with water can have at most ");
    append_int(message, kMostSamples);
    return call.fail(std::move(message), kTerrain);
  }
  const Water *before = call.given(kBefore) ? &call.object<Water>(kBefore) : nullptr;
  Vector<Lake> lakes;
  if ((before && !check_ground(call, kBefore, terrain)) || !read_lakes(call, terrain, lakes)) {
    return;
  }
  Vector<NamedLake> all;
  if (before) {
    for (const WaterSource &source : before->sources()) {
      NamedLake lake{source, string()};
      if (source.key.size() > 0) {
        append_excerpt(lake.name, view(source.key));
      }
      else {
        append(lake.name, "of the water before (id ");
        append_hash(lake.name, source.id);
        append(lake.name, ")");
      }
      all.append(std::move(lake));
    }
  }
  const int earlier = int(all.size());
  if (earlier + int64_t(lakes.size()) > kMostSources) {
    return call.fail(op_says(call) + "there are more than 65000 lakes with those from before", kBefore);
  }
  const bool closed = call.input(kClosed).value().b;
  Filling filling(terrain, FineGround(terrain.field()), before ? before->marks() : Vector<uint16_t>());
  for (const Lake &lake : lakes) {
    all.append(NamedLake{lake.source, lake.name});
    if (!fill_lake(call, filling, terrain, lake, all, closed)) {
      return;
    }
  }
  Vector<WaterSource> sources;
  Vector<double> levels;
  for (const NamedLake &lake : all) {
    sources.append(lake.source);
    levels.append(lake.source.level * kSteps);
  }
  if (!check_gaps(call, filling, terrain, all, levels)) {
    return;
  }
  const curves::Heightfield &field = terrain.field();
  curves::Heightfield surface;
  Vector<double> heights = sample_levels(filling.marks(), (terrain.rows() - 1) * kFine + 1,
                                         (terrain.columns() - 1) * kFine + 1, levels);
  if (const char *error = curves::Heightfield::make(field.x0, field.y0, field.h, field.nx, field.ny,
                                                    std::move(heights), surface))
  {
    return call.fail(op_says(call) + error);
  }
  Water water(std::move(surface), terrain.margin(), ground_hash(terrain), std::move(sources), filling.take_marks());
  const Shore shore(terrain, water);
  if (shore.is_too_long()) {
    return call.fail(op_says(call) + "the shores are too long to measure the lakes: over a large part of the terrain "
                                     "the ground is about as high as the water",
                     kTerrain);
  }
  if (give_sizes(call, lakes, shore.sizes(), earlier)) {
    call.give(0, make_object(std::move(water)));
  }
}

} // namespace ubertopo::water
